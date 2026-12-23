/**
 * @file WebSocketTelemetry.cpp
 * @brief WebSocket binary telemetry implementation
 * 
 * Protocol v1 Binary Format:
 * 
 * Frame structure: [type:uint8][payload:variable]
 * 
 * SYSTEM_STATUS (0x01) - Snapshot:
 *   [uptime_ms:uint32][free_heap:uint32][largest_free_block:uint32]
 *   Total: 12 bytes
 * 
 * SENSORS_SNAPSHOT (0x02) - Snapshot:
 *   [count:uint8][sensor1...sensorN][status1...statusN]
 *   Sensor entry (84 B): [name:64][type:uint8][mac:17][connected:uint8][battery:uint8]
 *   Status (1.6.0): 0=ok, 1=duplicate
 * 
 * FANS_SNAPSHOT (0x07) - Snapshot:
 *   [count:uint8][fan1...fanN]
 *   Fan entry (35 B): [slot:1][ip:4][label:27][connected:1][control_active:1][recovery:1]
 *   After all entries: [name:32] per fan (fan_names, null-padded)
 * 
 * SENSOR_CONN_STATE (0x03) - Delta:
 *   [name_len:uint8][name:bytes][connected:uint8]
 * 
 * HEART_RATE (0x06) - Delta:
 *   [value:uint16]
 * 
 * DISCOVERY_STATUS (0x04) - Delta:
 *   [active:uint8][type:uint8][error:uint8]   (error appended in 1.6.0: 0=none, 1=busy)
 * 
 * DISCOVERY_RESULTS (0x05) - Delta:
 *   [count:uint8][result1...resultN][generation:uint32]   (generation appended in 1.6.0)
 *   Result entry: [index:uint8][name_len:uint8][name:bytes]
 * 
 * FIRMWARE_VERSION (0x08) - Delta:
 *   [version_len:uint8][version:bytes][board_len:uint8][board:bytes]
 *   board_len/board optional (board revision, e.g. "V1.1")
 * 
 * FIRMWARE_PROGRESS (0x09) - Delta:
 *   [percent:uint8]
 * 
 * FIRMWARE_SEARCH_RESULT (0x0A) - Delta:
 *   [has_update:uint8][version_len:uint8][version:bytes][notes_len:uint16][notes:bytes]
 *   Note: version and notes only present if has_update=1
 * 
 * BIKE_METRICS (0x0D) - Delta (and once per client on connect):
 *   [power_w:int16][cadence_rpm:uint16][flags:uint8]   (hw::BikeMetrics, BikeMetrics.h)
 *   flags: bit0 power valid, bit1 cadence valid, bit2 cadence from power meter,
 *          bit3 power from the trainer (HW_ENABLE_TRAINER_MIRROR)
 *
 * FAN_CONTROL (0x0E) - Delta (and on connect), HW_ENABLE_FAN_POWER_MODE only:
 *   [mode][effective][reason][target_on][target_pct][dominant][power_state][ftp_w:uint16][cooldown:int8]
 *   (hw::FanControlStatus, FanControlFrame.h)
 *
 * TRAINER_STATUS (0x0F) - Delta (and once per client on connect), HW_ENABLE_TRAINER_MIRROR only:
 *   [state:uint8][flags:uint8][setup:uint8][name_len:uint8][name:bytes]
 *   state: BikeSensor::TrainerState; setup: TrainerCheck or BLERelayManager::kTrainerSetup*
 *   flags: bit0 app connected, bit1 mirror (this boot), bit2 enabled (next boot), bit3 set up
 *
 * APP_STATUS (0x10) - Delta (and on connect), HW_ENABLE_BLE only:
 *   [apps:uint8]   BLE centrals connected to Homewind (BikeSensor::centralCount()), mirror or relay
 *
 * RIDE_CONTROL (0x11) - Delta (and on connect), HW_ENABLE_RIDE_CONTROL only:
 *   [enabled][state][protocol][input][input_selectable][companion][restart_pending][app_len][app:bytes]
 *   [gyro] (gyro steering switch, 0|1; Basic: always 0) [dead_zone] (steer start, 0.1 degrees)
 *   and on the Touch [gyro_rotation] (0 normal, 1 180 degrees)
 *   state: 0 off (also when the switch is off), 1 nowifi, 2 waiting, 3 app, 4 lost
 *   protocol: 0 obc, 1 zwift; input: 0 touch, 1 karoo; app: as the state key rc_app, max 32
 */

#include "WebSocketTelemetry.h"
#include "../core/SystemState.h"
#include "../core/DebugLog.h"
#include "../core/HeapDiagnostics.h"
#include "../app/BuildInfo.h"

#if HW_ENABLE_BLE
#include "../core/BLERelayManager.h"
// Forward declaration - will be set by App
extern BLERelayManager* g_bleRelayManager;
#endif

#if HW_ENABLE_FANS
#include "../core/FanController.h"
#include "../core/FanBus.h"
extern FanController* g_fanController;
#endif

#if HW_ENABLE_OTA
#include "../core/FirmwareUpdateManager.h"
#include "../core/MaintenanceMode.h"
#endif

#if HW_ENABLE_NVS
#include "../core/HeartRateSettings.h"
#endif

#if HW_ENABLE_FAN_POWER_MODE
#include "../core/FanHRAdapter.h"
#include "../core/FanModeSettings.h"
extern FanHRAdapter* g_fanHrAdapter;
extern FanModeSettings* g_fanModeSettings;
#endif

#if HW_ENABLE_DISPLAY
#include "../core/DisplayManager.h"
#endif

#if HW_ENABLE_RIDE_CONTROL
#include "RideControlView.h"
#endif

#include <strings.h>  // strcasecmp

#if HOMEWIND_ENABLE_WEBSOCKET

#include <new>  // For placement-new

// Static instance pointer for event handler callback
static WebSocketTelemetry* g_telemetryInstance = nullptr;

// Static buffer for AsyncWebSocket (placement-new, no heap allocation)
alignas(AsyncWebSocket) static uint8_t s_wsBuffer[sizeof(AsyncWebSocket)];

WebSocketTelemetry::WebSocketTelemetry()
  : initialized(false)
  , wsSocket(nullptr)
  , dirtyFlags(0)
  , lastSnapshotTime(0)
  , lastHeavySnapshotTime(0)
  , heavyNextIsSensors(true)
  , stagedConnectPhase(0)
  , stagedConnectStartMs(0)
  , stagedConnectTargetClientId(0)
  , snapshotRequestMux(portMUX_INITIALIZER_UNLOCKED)
  , snapshotRequests{}
#if HW_ENABLE_TELEMETRY_DIAG && HW_ENABLE_DEBUG_LOGS
  , diagLastSummaryMs(0)
  , diagBuiltMask60s(0)
  , diagBuiltMaskLastFlush(0)
#endif
#if HW_ENABLE_BLE
  , lastAppCount(0xFF)
#endif
#if HW_ENABLE_RIDE_CONTROL
  , lastRcPayload{}
  , lastRcLen(0)
  , lastRcCheckMs(0)
#endif
{
}

WebSocketTelemetry::~WebSocketTelemetry() {
  if (wsSocket) {
    // Explicit destructor call for placement-new object
    wsSocket->~AsyncWebSocket();
    wsSocket = nullptr;
  }
  if (g_telemetryInstance == this) {
    g_telemetryInstance = nullptr;
  }
}

bool WebSocketTelemetry::begin(AsyncWebServer* webServer) {
  if (initialized) {
    return true;
  }
  
  if (!webServer) {
    HW_ERROR_PRINTLN("[WebSocketTelemetry] ERROR: AsyncWebServer is null");
    return false;
  }
  
  // Placement-new: construct in static buffer (no heap allocation)
  wsSocket = new (s_wsBuffer) AsyncWebSocket("/ws");
  
  // Max clients limit is enforced in WS_EVT_CONNECT event handler
  // (AsyncWebSocket doesn't have setMaxClients() method)
  
  // Set event handler (static callback)
  g_telemetryInstance = this;
  wsSocket->onEvent(onWebSocketEvent);
  
  // Register WebSocket with AsyncWebServer
  webServer->addHandler(wsSocket);
  
  initialized = true;
  lastSnapshotTime = millis();
  lastHeavySnapshotTime = lastSnapshotTime;
  
  HW_DEBUG_PRINTLN("[WebSocketTelemetry] Initialized on /ws (placement-new)");
  
  return true;
}

void WebSocketTelemetry::loopFlush() {
  if (!wsSocket || !initialized) {
    return;
  }
  
  // AsyncWebSocket doesn't need explicit loop() calls, but we can cleanup disconnected clients
  wsSocket->cleanupClients();
  
  const uint8_t clientCount = wsSocket->count();
  
  // OPTIMIZATION: If no clients connected, let heap rest - don't mark dirty, don't build frames, no staging
  if (clientCount == 0) {
    // Clear any pending dirty flags to prevent burst on next connect
    // (they will be re-marked by the connect handler anyway)
    dirtyFlags.store(0);
    stagedConnectPhase = 0;  // Reset staged connect
#if HW_ENABLE_RIDE_CONTROL
    lastRcLen = 0;  // the next client gets a fresh status, not a stale one
#endif
    lastSnapshotTime = millis();
    lastHeavySnapshotTime = lastSnapshotTime;
    return;
  }
  
  unsigned long now = millis();

#if HW_ENABLE_BLE
  // Apps on the relay or the mirror (any task, a short lock): a change sends APP_STATUS.
  // Not before the relay is ready: buildAppStatus() drops the frame until then.
  const uint8_t apps = BikeSensor::centralCount();
  if (g_bleRelayManager && g_bleRelayManager->ready() && apps != lastAppCount) {
    lastAppCount = apps;
    markDirty(TelemetryFrameType::APP_STATUS);
  }
#endif

#if HW_ENABLE_RIDE_CONTROL
  // No change callback in RideControl: poll its status and compare the frame payload.
  // The broadcast sends exactly lastRcPayload, so a state seen here is never lost.
  if (now - lastRcCheckMs >= 250) {
    lastRcCheckMs = now;
    uint8_t payload[RC_PAYLOAD_MAX];
    const size_t len = buildRideControl(payload, sizeof(payload));
    if (len != lastRcLen || memcmp(payload, lastRcPayload, len) != 0) {
      memcpy(lastRcPayload, payload, len);
      lastRcLen = len;
      markDirty(TelemetryFrameType::RIDE_CONTROL);
    }
  }
#endif
  
  // OPTIMIZATION: Process staged connect - spread heavy snapshots over time
  // Delay between stages: 150ms to let TCP buffers settle
  // IMPORTANT: Stop staging if clients disconnect during staged connect
  static const unsigned long STAGED_DELAY_MS = 150;
  if (stagedConnectPhase > 0 && stagedConnectPhase <= 3) {
    // Stop staging if target client is gone.
    // IMPORTANT: Don't keep/deref AsyncWebSocketClient* across calls (client list can change concurrently).
    if (!wsSocket->hasClient(stagedConnectTargetClientId)) {
      stagedConnectPhase = 0;
      return;
    }
    
    if (now - stagedConnectStartMs >= STAGED_DELAY_MS * stagedConnectPhase) {
      switch (stagedConnectPhase) {
        case 1:
          emitFrameToClient(stagedConnectTargetClientId, TelemetryFrameType::SENSORS_SNAPSHOT);
          emitFrameToClient(stagedConnectTargetClientId, TelemetryFrameType::BIKE_METRICS);
#if HW_ENABLE_TRAINER_MIRROR
          emitFrameToClient(stagedConnectTargetClientId, TelemetryFrameType::TRAINER_STATUS);
#endif
          HW_DEBUG_PRINTLN("[WebSocketTelemetry] Staged connect: SENSORS_SNAPSHOT, BIKE_METRICS");
          break;
        case 2:
          emitFrameToClient(stagedConnectTargetClientId, TelemetryFrameType::FANS_SNAPSHOT);
          HW_DEBUG_PRINTLN("[WebSocketTelemetry] Staged connect: FANS_SNAPSHOT");
          break;
        case 3:
          // Done with staged connect
          HW_DEBUG_PRINTLN("[WebSocketTelemetry] Staged connect complete");
          break;
      }
      stagedConnectPhase++;
    }
  }
  
  // Per-client snapshot requests (posted by HTTP handlers on the AsyncTCP task)
  uint32_t requested[SNAPSHOT_REQUEST_SLOTS];
  portENTER_CRITICAL(&snapshotRequestMux);
  memcpy(requested, snapshotRequests, sizeof(requested));
  memset(snapshotRequests, 0, sizeof(snapshotRequests));
  portEXIT_CRITICAL(&snapshotRequestMux);
  for (uint8_t i = 0; i < SNAPSHOT_REQUEST_SLOTS; i++) {
    if (requested[i] != 0) {
      emitFrameToClient(requested[i], TelemetryFrameType::SENSORS_SNAPSHOT);
      emitFrameToClient(requested[i], TelemetryFrameType::FANS_SNAPSHOT);
      emitFrameToClient(requested[i], TelemetryFrameType::BIKE_METRICS);
#if HW_ENABLE_TRAINER_MIRROR
      emitFrameToClient(requested[i], TelemetryFrameType::TRAINER_STATUS);
#endif
#if HW_ENABLE_BLE
      emitFrameToClient(requested[i], TelemetryFrameType::APP_STATUS);
#endif
#if HW_ENABLE_RIDE_CONTROL
      emitFrameToClient(requested[i], TelemetryFrameType::RIDE_CONTROL);
#endif
    }
  }

  // Check if periodic SYSTEM_STATUS snapshot is due (only when clients connected)
  if (now - lastSnapshotTime >= SNAPSHOT_INTERVAL_MS) {
    markDirty(TelemetryFrameType::SYSTEM_STATUS);
    lastSnapshotTime = now;
  }

  // Budgeted periodic heavy snapshots:
  // - With 1 client: refresh both heavy snapshots on the normal interval.
  // - With 2+ clients: refresh one heavy snapshot at a slower interval (alternate SENSORS/FANS).
  // IMPORTANT: Skip periodic heavy while staged connect is running (avoid burst overlap).
  // Skip fans during OTA/maintenance — FanBus is torn down and must not be touched.
  static const unsigned long MULTI_CLIENT_HEAVY_INTERVAL_MS = 120000; // 2 minutes
#if HW_ENABLE_OTA
  const bool maintenance = MaintenanceMode::admissionClosed();
#else
  const bool maintenance = false;
#endif
  if (!maintenance && (stagedConnectPhase == 0 || stagedConnectPhase > 3)) {
    const unsigned long heavyInterval = (clientCount <= 1) ? SNAPSHOT_INTERVAL_MS : MULTI_CLIENT_HEAVY_INTERVAL_MS;
    if (now - lastHeavySnapshotTime >= heavyInterval) {
      if (clientCount <= 1) {
        markDirty(TelemetryFrameType::SENSORS_SNAPSHOT);
        markDirty(TelemetryFrameType::FANS_SNAPSHOT);
      } else {
        markDirty(heavyNextIsSensors ? TelemetryFrameType::SENSORS_SNAPSHOT
                                     : TelemetryFrameType::FANS_SNAPSHOT);
        heavyNextIsSensors = !heavyNextIsSensors;
      }
      lastHeavySnapshotTime = now;
    }
  }

#if HW_ENABLE_TELEMETRY_DIAG && HW_ENABLE_DEBUG_LOGS
  // Periodic summary every HW_TELEMETRY_DIAG_SUMMARY_MS
  if (diagLastSummaryMs == 0) {
    diagLastSummaryMs = now;
  }
  if ((now - diagLastSummaryMs) >= HW_TELEMETRY_DIAG_SUMMARY_MS) {
    const uint32_t freeHeap = ESP.getFreeHeap();
    const uint32_t largestBlock = ESP.getMaxAllocHeap();
    const uint8_t clientCount = wsSocket->count();
    const uint32_t dirtyNow = dirtyFlags.load();
    const uint32_t builtMask = diagBuiltMask60s;
    
    HW_DEBUG_PRINTF("[TelDiag] 60s: dirty=0x%05X built=0x%05X clients=%u free=%u largest=%u\n",
                   static_cast<unsigned>(dirtyNow), static_cast<unsigned>(builtMask), clientCount, freeHeap, largestBlock);
    
#if HW_TELEMETRY_DIAG_PRINT_FRAME_LIST
    if (builtMask != 0) {
      static const char* kFrameNames[17] = {
        "SYSTEM_STATUS",
        "SENSORS_SNAPSHOT",
        "SENSOR_CONN_STATE",
        "DISCOVERY_STATUS",
        "DISCOVERY_RESULTS",
        "HEART_RATE",
        "FANS_SNAPSHOT",
        "FIRMWARE_VERSION",
        "FIRMWARE_PROGRESS",
        "FIRMWARE_SEARCH_RESULT",
        "HEART_RATE_SETTINGS",
        nullptr,  // 0x0C CLIENT_ID: control frame, never marked dirty
        "BIKE_METRICS",
        "FAN_CONTROL",
        "TRAINER_STATUS",
        "APP_STATUS",
        "RIDE_CONTROL",
      };
      
      HW_DEBUG_PRINT("[TelDiag] built: ");
      bool first = true;
      for (uint8_t i = 0; i < 17; i++) {
        if ((builtMask & (1U << i)) && kFrameNames[i]) {
          if (!first) HW_DEBUG_PRINT(",");
          HW_DEBUG_PRINT(kFrameNames[i]);
          first = false;
        }
      }
      HW_DEBUG_PRINTLN("");
    }
#endif
    
    diagBuiltMask60s = 0;
    diagLastSummaryMs = now;
  }
#endif
  
  // Send all dirty frames
  const uint32_t dirty = dirtyFlags.exchange(0);
  if (dirty != 0) {
#if HW_ENABLE_TELEMETRY_DIAG && HW_ENABLE_DEBUG_LOGS
    const uint32_t dirtyBefore = dirty;
    diagBuiltMaskLastFlush = 0;
    
    // Per-flush signal (only when we actually flush)
    HW_DEBUG_PRINTF("[TelDiag] flush: dirty=0x%05X clients=%u free=%u largest=%u\n",
                   static_cast<unsigned>(dirtyBefore), wsSocket->count(), ESP.getFreeHeap(), ESP.getMaxAllocHeap());
#endif
    // Iterate through frame types and send dirty ones
    for (uint8_t i = 0; i < 17; i++) {
      if (dirty & (1U << i)) {
        TelemetryFrameType frameType = static_cast<TelemetryFrameType>(i + 1);
        emitFrame(frameType);
#if HW_ENABLE_TELEMETRY_DIAG && HW_ENABLE_DEBUG_LOGS
        // Track which frames were actually built/sent
        diagBuiltMaskLastFlush |= (1U << i);
#endif
      }
    }

#if HW_ENABLE_TELEMETRY_DIAG && HW_ENABLE_DEBUG_LOGS
    diagBuiltMask60s |= diagBuiltMaskLastFlush;
#endif
  }
}

void WebSocketTelemetry::markDirty(TelemetryFrameType frameType) {
  // OPTIMIZATION: Don't mark dirty if no clients connected - reduces unnecessary state tracking
  // No exceptions: If no clients, don't track dirty state at all
  // This prevents buffer builds, AsyncWS message objects, and queue pressure
  if (wsSocket && wsSocket->count() == 0) {
    return;
  }
  
  uint8_t frameId = static_cast<uint8_t>(frameType);
  static_assert(static_cast<uint8_t>(TelemetryFrameType::RIDE_CONTROL) <= 32, "dirtyFlags is 32 bits");
  if (frameId >= 1 && frameId <= static_cast<uint8_t>(TelemetryFrameType::RIDE_CONTROL)) {
    dirtyFlags.fetch_or(static_cast<uint32_t>(1U << (frameId - 1))); // Frame IDs are 1-17, bitfield uses 0-16
  }
}

uint8_t WebSocketTelemetry::getClientCount() const {
  if (!wsSocket || !initialized) {
    return 0;
  }
  return wsSocket->count();
}

void WebSocketTelemetry::requestSnapshotsForClient(uint32_t clientId) {
  if (clientId == 0) {
    return;
  }
  portENTER_CRITICAL(&snapshotRequestMux);
  int8_t freeSlot = -1;
  bool present = false;
  for (uint8_t i = 0; i < SNAPSHOT_REQUEST_SLOTS; i++) {
    if (snapshotRequests[i] == clientId) {
      present = true;
      break;
    }
    if (snapshotRequests[i] == 0 && freeSlot < 0) {
      freeSlot = static_cast<int8_t>(i);
    }
  }
  if (!present && freeSlot >= 0) {
    snapshotRequests[freeSlot] = clientId;
  }
  portEXIT_CRITICAL(&snapshotRequestMux);
  // Full: dropped; the periodic heavy refresh still reaches the client
}

void WebSocketTelemetry::onWebSocketEvent(AsyncWebSocket* server, AsyncWebSocketClient* client, 
                                           AwsEventType type, void* arg, uint8_t* data, size_t len) {
  if (!g_telemetryInstance || !g_telemetryInstance->wsSocket) {
    return;
  }
  
  switch (type) {
    case WS_EVT_DISCONNECT:
      // Client disconnected - cleanup is handled by AsyncWebSocket library
      // No additional cleanup needed (static buffers, no per-client state)
      HW_DEBUG_PRINTF("[WebSocketTelemetry] Client #%u disconnected\n", client->id());
      break;
      
    case WS_EVT_CONNECT: {
      IPAddress ip = client->remoteIP();
      HW_DEBUG_PRINTF("[WebSocketTelemetry] Client #%u connected from %d.%d.%d.%d\n", 
                    client->id(), ip[0], ip[1], ip[2], ip[3]);

      // AsyncWebServer turns Nagle off for every connection: then each small frame takes its own
      // TCP segment (~2 KB internal RAM until acked); a snapshot burst to two clients cost ~40 KB.
      if (client->client()) {
        client->client()->setNoDelay(false);
      }

      // Send client id to the connecting client (unicast).
      // This allows the WebUI to request unicast heavy snapshots via /telemetry/refresh?client_id=...
      // without resorting to broadcast bursts (important for cold loads / multi-client).
      {
        static const uint8_t FRAME_CLIENT_ID = 0x0C; // WebUI-only control frame: [0x0C][clientId:uint32 LE]
        uint8_t buf[1 + 4];
        buf[0] = FRAME_CLIENT_ID;
        const uint32_t cid = client->id();
        buf[1] = (uint8_t)((cid >> 0) & 0xFF);
        buf[2] = (uint8_t)((cid >> 8) & 0xFF);
        buf[3] = (uint8_t)((cid >> 16) & 0xFF);
        buf[4] = (uint8_t)((cid >> 24) & 0xFF);
        // Use AsyncWebSocket API by id to avoid AsyncWebSocketClient* lifetime issues.
        if (g_telemetryInstance->wsSocket->hasClient(cid) && g_telemetryInstance->wsSocket->availableForWrite(cid)) {
          g_telemetryInstance->wsSocket->binary(cid, buf, sizeof(buf));
        }
      }
      
      // Reject if already at max clients
      // count() includes the current connecting client, so:
      // - If 2 clients connected and 3rd connects: count() = 3, reject (3 > 2)
      // - If 1 client connected and 2nd connects: count() = 2, accept (2 > 2 = false)
      uint8_t currentCount = g_telemetryInstance->wsSocket->count();
      if (currentCount > HW_WEBSOCKET_MAX_CLIENTS) {
        HW_DEBUG_PRINTF("[WebSocketTelemetry] Client #%u rejected (max=%u, current=%u)\n",
                        client->id(), HW_WEBSOCKET_MAX_CLIENTS, currentCount);
        // Close with code 1008 (Policy Violation) so client can show error message
        client->close(1008, "MAX_CLIENTS_REACHED");
        return;  // Return early to prevent any initialization
      }
      
#if HW_ENABLE_SERIAL_COMMANDS
      // Capture first WebSocket connect heap baseline
      HeapDiagnostics::hwHeapDiagCaptureFirstWs();
#endif
      
      // FIX 2: Staged connect - spread heavy snapshots over multiple flush cycles
      // This reduces heap fragmentation by not allocating all TCP buffers at once
      // Phase 0: Send only small frames immediately (SYSTEM_STATUS, FIRMWARE_VERSION, HEART_RATE_SETTINGS)
      // Phase 1-3: Send SENSORS, FANS one at a time with ~150ms delay between
      g_telemetryInstance->markDirty(TelemetryFrameType::SYSTEM_STATUS);
      g_telemetryInstance->markDirty(TelemetryFrameType::FIRMWARE_VERSION);
      g_telemetryInstance->markDirty(TelemetryFrameType::HEART_RATE_SETTINGS);
#if HW_ENABLE_FAN_POWER_MODE
      g_telemetryInstance->markDirty(TelemetryFrameType::FAN_CONTROL);
#endif
#if HW_ENABLE_BLE
      g_telemetryInstance->markDirty(TelemetryFrameType::APP_STATUS);
#endif
#if HW_ENABLE_RIDE_CONTROL
      g_telemetryInstance->markDirty(TelemetryFrameType::RIDE_CONTROL);
#endif

      // IMPORTANT (heap stability): only push heavy snapshots on the FIRST client connect.
      // Repeated connect/disconnect churn while WS already has another active client
      // can erode `largest_free_block` over time (seen in HomewindBootLog13).
      //
      // The second client will still receive heavy snapshots via:
      // - periodic refresh (budgeted) and/or
      // - state-change-driven updates.
      if (currentCount == 1) {
        g_telemetryInstance->stagedConnectTargetClientId = client->id();
        g_telemetryInstance->stagedConnectPhase = 1;
        g_telemetryInstance->stagedConnectStartMs = millis();
      } else {
        g_telemetryInstance->stagedConnectPhase = 0;
      }
      break;
    }
    
    case WS_EVT_DATA:
      // Observation only - ignore incoming messages
      break;
      
    default:
      break;
  }
}

void WebSocketTelemetry::sendFrame(TelemetryFrameType frameType, const uint8_t* payload, size_t payloadLen) {
  if (!wsSocket || !initialized || !payload || payloadLen == 0) {
    return;
  }
  
  // Check if any clients are connected
  if (wsSocket->count() == 0) {
    return; // No clients, skip sending
  }
  
  // Build frame: [type:uint8][payload:variable]
  if (payloadLen + 1 > MAX_FRAME_SIZE) {
    HW_ERROR_PRINTF("[WebSocketTelemetry] ERROR: Frame too large (%zu bytes)\n", payloadLen);
    return;
  }
  
  frameBuffer[0] = static_cast<uint8_t>(frameType);
  if (payloadLen > 0) {
    memcpy(frameBuffer + 1, payload, payloadLen);
  }
  
  // Send to all connected clients (binary broadcast)
  wsSocket->binaryAll(frameBuffer, payloadLen + 1);
}

void WebSocketTelemetry::emitFrameToClient(uint32_t clientId, TelemetryFrameType frameType) {
  if (!wsSocket || !initialized) {
    return;
  }
#if HW_ENABLE_OTA
  if (MaintenanceMode::admissionClosed() &&
      (frameType == TelemetryFrameType::FANS_SNAPSHOT ||
       frameType == TelemetryFrameType::FAN_CONTROL)) {
    return;
  }
#endif

  // IMPORTANT: Avoid wsSocket->client(id) pointer deref here.
  // The client list is owned by AsyncWebSocket and may change concurrently.
  if (!wsSocket->hasClient(clientId)) {
    return;
  }
  // If the client's queue is full, skip (prevents bursty allocations and disconnect storms).
  if (!wsSocket->availableForWrite(clientId)) {
    return;
  }

  size_t payloadLen = 0;
  switch (frameType) {
    case TelemetryFrameType::SYSTEM_STATUS:
      payloadLen = buildSystemStatus(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::SENSORS_SNAPSHOT:
      payloadLen = buildSensorsSnapshot(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::FANS_SNAPSHOT:
      payloadLen = buildFansSnapshot(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::SENSOR_CONN_STATE:
      payloadLen = buildSensorConnState(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::HEART_RATE:
      payloadLen = buildHeartRate(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::DISCOVERY_STATUS:
      payloadLen = buildDiscoveryStatus(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::DISCOVERY_RESULTS:
      payloadLen = buildDiscoveryResults(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::FIRMWARE_VERSION:
      payloadLen = buildFirmwareVersion(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::FIRMWARE_PROGRESS:
      payloadLen = buildFirmwareProgress(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::FIRMWARE_SEARCH_RESULT:
      payloadLen = buildFirmwareSearchResult(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::HEART_RATE_SETTINGS:
      payloadLen = buildHeartRateSettings(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::BIKE_METRICS:
      payloadLen = buildBikeMetrics(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::FAN_CONTROL:
      payloadLen = buildFanControl(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
#if HW_ENABLE_TRAINER_MIRROR
    case TelemetryFrameType::TRAINER_STATUS:
      payloadLen = buildTrainerStatus(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
#endif
#if HW_ENABLE_BLE
    case TelemetryFrameType::APP_STATUS:
      payloadLen = buildAppStatus(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
#endif
#if HW_ENABLE_RIDE_CONTROL
    case TelemetryFrameType::RIDE_CONTROL:
      payloadLen = buildRideControl(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      lastRcLen = 0;  // loop task only: the next poll rebroadcasts the state to all clients
      break;
#endif
    default:
      payloadLen = 0;
      break;
  }

  if (payloadLen == 0 || payloadLen + 1 > MAX_FRAME_SIZE) {
    return;
  }

  frameBuffer[0] = static_cast<uint8_t>(frameType);
  wsSocket->binary(clientId, frameBuffer, payloadLen + 1);
}

void WebSocketTelemetry::emitFrame(TelemetryFrameType frameType) {
  // OPTIMIZATION: Check client count BEFORE building frames
  // This prevents unnecessary buffer builds and CPU usage when no clients are connected
  if (!wsSocket || wsSocket->count() == 0) {
    return;
  }
#if HW_ENABLE_OTA
  // FanBus is stopped after OTA admission; building FANS_SNAPSHOT then LoadProhibited.
  if (MaintenanceMode::admissionClosed() &&
      (frameType == TelemetryFrameType::FANS_SNAPSHOT ||
       frameType == TelemetryFrameType::FAN_CONTROL)) {
    return;
  }
#endif
  
  size_t payloadLen = 0;
  
  switch (frameType) {
    case TelemetryFrameType::SYSTEM_STATUS:
      payloadLen = buildSystemStatus(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::SENSORS_SNAPSHOT:
      payloadLen = buildSensorsSnapshot(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::FANS_SNAPSHOT:
      payloadLen = buildFansSnapshot(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::SENSOR_CONN_STATE:
      payloadLen = buildSensorConnState(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::HEART_RATE:
      payloadLen = buildHeartRate(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::DISCOVERY_STATUS:
      payloadLen = buildDiscoveryStatus(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::DISCOVERY_RESULTS:
      payloadLen = buildDiscoveryResults(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::FIRMWARE_VERSION:
      payloadLen = buildFirmwareVersion(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::FIRMWARE_PROGRESS:
      payloadLen = buildFirmwareProgress(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::FIRMWARE_SEARCH_RESULT:
      payloadLen = buildFirmwareSearchResult(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::HEART_RATE_SETTINGS:
      payloadLen = buildHeartRateSettings(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::BIKE_METRICS:
      payloadLen = buildBikeMetrics(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
    case TelemetryFrameType::FAN_CONTROL:
      payloadLen = buildFanControl(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
#if HW_ENABLE_TRAINER_MIRROR
    case TelemetryFrameType::TRAINER_STATUS:
      payloadLen = buildTrainerStatus(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
#endif
#if HW_ENABLE_BLE
    case TelemetryFrameType::APP_STATUS:
      payloadLen = buildAppStatus(frameBuffer + 1, MAX_FRAME_SIZE - 1);
      break;
#endif
#if HW_ENABLE_RIDE_CONTROL
    case TelemetryFrameType::RIDE_CONTROL:
      // The payload the poll stored; a broadcast that reached no client is retried by the next poll
      if (lastRcLen == 0) return;
      frameBuffer[0] = static_cast<uint8_t>(frameType);
      memcpy(frameBuffer + 1, lastRcPayload, lastRcLen);
      if (wsSocket->binaryAll(frameBuffer, lastRcLen + 1) == AsyncWebSocket::DISCARDED) {
        lastRcLen = 0;
      }
      return;
#endif
    default:
      return; // Unknown frame type
  }
  
  if (payloadLen > 0) {
    sendFrame(frameType, frameBuffer + 1, payloadLen);
  }
}

size_t WebSocketTelemetry::buildSystemStatus(uint8_t* buffer, size_t bufferSize) {
  if (bufferSize < 14) {
    return 0;
  }
  
  size_t offset = 0;
  
  // Get system state
  uint32_t uptime = SystemState::getUptimeMs();
  uint32_t freeHeap = SystemState::getFreeHeap();
  uint32_t largestBlock = SystemState::getLargestFreeBlock();
  
  offset = writeUint32(buffer, offset, uptime);
  offset = writeUint32(buffer, offset, freeHeap);
  offset = writeUint32(buffer, offset, largestBlock);
  
  return offset;
}

size_t WebSocketTelemetry::buildSensorsSnapshot(uint8_t* buffer, size_t bufferSize) {
  // Format: [count:uint8][sensor1:84]...[sensorN:84][status1:uint8]...[statusN:uint8]
  // Sensor entry (84 bytes): [name:64][type:1][mac:17][connected:1][battery:1]
  // Fixed-size entries, but we only emit `count` entries (smaller payload).
  //
  // NOTE: In production, `count` is typically stable (configured sensors don't change),
  // so payload sizes remain stable without forcing max-padding that increases peak memory.
  
  const size_t SENSOR_ENTRY_SIZE = 84;  // Fixed size per sensor
  const size_t MIN_BUFFER_SIZE = 1 + SENSOR_ENTRY_SIZE;  // count + at least 1 sensor
  
  if (bufferSize < MIN_BUFFER_SIZE) {
    return 0;
  }
  
#if HW_ENABLE_BLE
  static_assert(1 + BLERelayManager::MAX_SENSORS * (84 + 1) <= MAX_FRAME_SIZE - 1,
                "every configured sensor must fit into one SENSORS_SNAPSHOT frame");
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    // Return empty snapshot if BLE not available
    return writeUint8(buffer, 0, 0);
  }
  
  // Get sensors from BLERelayManager
  HwSensorInfo sensors[BLERelayManager::MAX_SENSORS];
  uint8_t count = g_bleRelayManager->getConfiguredSensors(sensors, BLERelayManager::MAX_SENSORS);
  
  size_t offset = 0;
  offset = writeUint8(buffer, offset, count);
  uint8_t written = 0;
  
  // Write each sensor (fixed 84 bytes per sensor)
  for (uint8_t i = 0; i < count; i++) {
    const HwSensorInfo& s = sensors[i];
    
    // Check buffer space
    if (offset + SENSOR_ENTRY_SIZE > bufferSize) {
      break;
    }
    
    // Write name (fixed 64 bytes, null-padded)
    size_t nameLen = strlen(s.name);
    if (nameLen > 64) nameLen = 64;  // Truncate if too long
    memcpy(buffer + offset, s.name, nameLen);
    // Zero-pad remaining bytes
    if (nameLen < 64) {
      memset(buffer + offset + nameLen, 0, 64 - nameLen);
    }
    offset += 64;
    
    // Write type (1 byte: 0=HR, 1=CSC, 2=PWR)
    uint8_t typeByte = 0;
    if (strcmp(s.type, "HR") == 0) typeByte = 0;
    else if (strcmp(s.type, "CSC") == 0) typeByte = 1;
    else if (strcmp(s.type, "PWR") == 0) typeByte = 2;
    buffer[offset++] = typeByte;
    
    // Write MAC (fixed 17 bytes, null-terminated, null-padded)
    size_t macLen = strlen(s.mac);
    if (macLen > 17) macLen = 17;  // Truncate if too long
    memcpy(buffer + offset, s.mac, macLen);
    // Zero-pad remaining bytes
    if (macLen < 17) {
      memset(buffer + offset + macLen, 0, 17 - macLen);
    }
    offset += 17;
    
    // Write connected status (1 byte)
    buffer[offset++] = s.connected ? 1 : 0;
    
    // Write battery (1 byte: 0-100, or 255 for unknown)
    uint8_t batteryByte = (s.battery >= 0 && s.battery <= 100) ? static_cast<uint8_t>(s.battery) : 255;
    buffer[offset++] = batteryByte;
    written++;
  }
  writeUint8(buffer, 0, written);
  
  // Status block (appended in 1.6.0, after all records so older decoders stay
  // valid): one byte per record, 0=ok, 1=duplicate (MAC held by the other type)
  if (offset + written <= bufferSize) {
    for (uint8_t i = 0; i < written; i++) {
      buffer[offset++] = sensors[i].duplicate ? 1 : 0;
    }
  }
  
  return offset;
#else
  // BLE not enabled - return empty snapshot
  return writeUint8(buffer, 0, 0);
#endif
}

size_t WebSocketTelemetry::buildFansSnapshot(uint8_t* buffer, size_t bufferSize) {
  // Format: [count:uint8][fan1:35]...[fanN:35][name1:32]...[nameN:32]
  // Fan entry (35 bytes): [slot:1][ip:4][label:27][connected:1][control_active:1][recovery:1]
  // label: Xiaomi model or Dyson serial; the Xiaomi token never leaves the device
  // recovery: 0=normal, 1=recovering (auto), 2=exhausted (needs user action)
  // Fixed-size entries, but we only emit `count` entries (smaller payload).
  
  const size_t FAN_ENTRY_SIZE = 35;  // Fixed size per fan
  const size_t MIN_BUFFER_SIZE = 1 + FAN_ENTRY_SIZE;  // count + at least 1 fan
  
  if (bufferSize < MIN_BUFFER_SIZE) {
    return 0;
  }
  
#if HW_ENABLE_FANS
  if (!g_fanController || !g_fanController->ready()) {
    // Fan controller not available - return empty snapshot
    return writeUint8(buffer, 0, 0);
  }
  
  FanConfig configuredFans[FanController::MAX_FANS];
  uint8_t configuredCount = 0;
  uint8_t places[FanController::MAX_FANS];
  for (uint8_t i = 0; i < FanController::MAX_FANS; i++) {
    if (g_fanController->getFanConfig(i, configuredFans[configuredCount])) {
      places[configuredCount] = i;
      configuredCount++;
    }
  }

  size_t offset = 0;
  offset = writeUint8(buffer, offset, configuredCount);

  for (uint8_t n = 0; n < configuredCount; n++) {
    const FanConfig& cfg = configuredFans[n];
    const uint8_t i = places[n];
    char label[27] = {};  // null-padded on the wire
    strlcpy(label, g_fanController->fanType() == FanDriverType::Dyson ? cfg.token : cfg.model, sizeof(label));
    if (!label[0]) {
      FanSlotView v;
      if (FanBus::slot(i, v)) strlcpy(label, v.model, sizeof(label));
    }
    
    // Check buffer space
    if (offset + FAN_ENTRY_SIZE > bufferSize) {
      break;
    }
    
    // Find matching discovered fan
    bool connected = false;
    bool controlActive = false;
    uint8_t recovery = 0;
    
    // Only check discovered list if fan has a valid IP in NVS config.
    // If IP is 0.0.0.0, this is a freshly added fan - don't use stale discovered entries
    // (e.g., from before the fan was deleted and re-added).
    if (cfg.ip != IPAddress(0, 0, 0, 0)) {
      FanSlotView info;
      if (FanBus::slot(i, info)) {
        const FanParticipationState state = FanBus::participation(i);
        if (state == FanParticipationState::ERROR) {
          connected = false;
          controlActive = false;
        } else {
          connected = info.ready;
          controlActive = (state == FanParticipationState::ACTIVE);
        }
      }
    }

    // Recovery UI flag is based on configured fan index (i)
    recovery = g_fanController->getFanRecoveryUiState(i);
    
    // NOTE: Fans with IP 0.0.0.0 are freshly added - always show ERROR until discovery completes.
    // This prevents stale discovered entries from showing wrong status after delete + re-add.
    
    buffer[offset++] = i;
    for (uint8_t k = 0; k < 4; k++) buffer[offset++] = cfg.ip[k];
    memcpy(buffer + offset, label, sizeof(label));
    offset += sizeof(label);
    
    // Write connected status (1 byte)
    buffer[offset++] = connected ? 1 : 0;
    
    // Write control active status (1 byte)
    buffer[offset++] = controlActive ? 1 : 0;

    // Write recovery status (1 byte)
    buffer[offset++] = recovery;
  }

  // After all entries: [name:32] per fan (UTF-8, null-padded); decoders that stop after the entries ignore it
  if (offset + configuredCount * 32 <= bufferSize) {
    for (uint8_t n = 0; n < configuredCount; n++) {
      memset(buffer + offset, 0, 32);
      const char* name = g_fanController->fanName(places[n]);
      memcpy(buffer + offset, name, strnlen(name, 32));
      offset += 32;
    }
  }
  
  return offset;
#else
  // Fans not enabled - return empty snapshot
  return writeUint8(buffer, 0, 0);
#endif
}

size_t WebSocketTelemetry::buildSensorConnState(uint8_t* buffer, size_t bufferSize) {
  // Format: [name_len:uint8][name:bytes][connected:uint8]
  // Note: This is a delta frame, so we need to track which sensor changed
  // For now, we'll send the first sensor's state (this could be improved to track last changed sensor)
  
#if HW_ENABLE_BLE
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    return 0;
  }
  
  // Get first sensor (or we could track the last changed sensor)
  HwSensorInfo sensors[BLERelayManager::MAX_SENSORS];
  uint8_t count = g_bleRelayManager->getConfiguredSensors(sensors, BLERelayManager::MAX_SENSORS);
  
  if (count == 0) {
    return 0;  // No sensors to report
  }
  
  // Send first sensor's state (in a real implementation, we'd track which sensor changed)
  const HwSensorInfo& s = sensors[0];
  
  size_t nameLen = strlen(s.name);
  if (nameLen > 255) nameLen = 255;
  
  // Check buffer size: 1 (name_len) + name + 1 (connected)
  if (bufferSize < 1 + nameLen + 1) {
    return 0;
  }
  
  size_t offset = 0;
  offset = writeUint8(buffer, offset, static_cast<uint8_t>(nameLen));
  if (nameLen > 0) {
    memcpy(buffer + offset, s.name, nameLen);
    offset += nameLen;
  }
  offset = writeUint8(buffer, offset, s.connected ? 1 : 0);
  
  return offset;
#else
  return 0;
#endif
}

size_t WebSocketTelemetry::buildHeartRate(uint8_t* buffer, size_t bufferSize) {
  // Format: [value:uint16]
  
  if (bufferSize < 2) {
    return 0;
  }
  
#if HW_ENABLE_BLE
  // Latest value latched by BLERelayManager::loop() (same task)
  uint16_t heartRate = 0;
  if (g_bleRelayManager && g_bleRelayManager->lastHeartRate(heartRate)) {
    return writeUint16(buffer, 0, heartRate);
  }
#endif
  
  // No heart rate available
  return 0;
}

size_t WebSocketTelemetry::buildDiscoveryStatus(uint8_t* buffer, size_t bufferSize) {
  // Format: [active:uint8][type:uint8][error:uint8]
  // type: 0=HR, 1=CSC, 2=PWR, 255=all/unknown (Homewind always sends 255)
  // error (appended in 1.6.0): 0=none, 1=busy (start refused while a discovery was open)
  
  if (bufferSize < 3) {
    return 0;
  }
  
#if HW_ENABLE_BLE
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    return 0;
  }
  
  uint8_t active = g_bleRelayManager->isDiscoveryActive() ? 1 : 0;
  uint8_t type = 255;  // Unknown/all types
  
  // Could track discovery type if needed, but for now use 255 (all)
  
  size_t offset = 0;
  offset = writeUint8(buffer, offset, active);
  offset = writeUint8(buffer, offset, type);
  offset = writeUint8(buffer, offset, g_bleRelayManager->discoveryError());
  
  return offset;
#else
  return 0;
#endif
}

size_t WebSocketTelemetry::buildDiscoveryResults(uint8_t* buffer, size_t bufferSize) {
  // Format: [count:uint8][result1...resultN][generation:uint32 LE]
  // Result: [index:uint8][name_len:uint8][name:bytes]
  // Only index + name go to the UI; setSensor posts {generation, index} back and
  // the loop resolves type/MAC/addrType from the same discovery snapshot.
  // generation is appended so pre-1.6.0 decoders stay valid.
  
  if (bufferSize < 5) {
    return 0;
  }
  
#if HW_ENABLE_BLE
  static_assert(1 + BLE_DISCOVERY_MAX * (2 + sizeof(HwDiscoveredSensor::name) - 1) + 4 <= MAX_FRAME_SIZE - 1,
                "every discovery entry must fit into one DISCOVERY_RESULTS frame");
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    return 0;
  }
  
  uint32_t generation = 0;
  const uint8_t total = g_bleRelayManager->discoverySnapshot(generation);
  
  size_t offset = 1;
  uint8_t written = 0;
  
  for (uint8_t i = 0; i < total; i++) {
    HwDiscoveredSensor d;
    if (!g_bleRelayManager->discoveredSensor(i, d)) {
      break;
    }
    
    // Unnamed sensor: show the MAC, the same text setSensor stores as its name
    char macName[18];
    const char* name = d.name;
    if (name[0] == '\0') {
      snprintf(macName, sizeof(macName), "%02x:%02x:%02x:%02x:%02x:%02x",
               d.mac[0], d.mac[1], d.mac[2], d.mac[3], d.mac[4], d.mac[5]);
      name = macName;
    }
    const size_t nameLen = strnlen(name, sizeof(d.name));
    
    if (offset + 2 + nameLen + 4 > bufferSize) {
      break;  // Unreachable (static_assert above)
    }
    
    offset = writeUint8(buffer, offset, i);
    offset = writeUint8(buffer, offset, static_cast<uint8_t>(nameLen));
    memcpy(buffer + offset, name, nameLen);
    offset += nameLen;
    written++;
  }
  
  writeUint8(buffer, 0, written);
  return writeUint32(buffer, offset, generation);
#else
  // BLE not enabled - return empty results
  size_t offset = writeUint8(buffer, 0, 0);
  return writeUint32(buffer, offset, 0);
#endif
}

size_t WebSocketTelemetry::buildFirmwareVersion(uint8_t* buffer, size_t bufferSize) {
  // Format: [version_len:uint8][version:bytes][board_len:uint8][board:bytes]
  // board_len/board are optional (absent without display); older UIs ignore them.
  
  const char* version = BuildInfo::getVersion();
  size_t versionLen = strlen(version);
  
  // Limit version string length to 32 chars
  if (versionLen > 32) {
    versionLen = 32;
  }
  
  // Need at least 1 byte for length + version bytes
  if (bufferSize < 1 + versionLen) {
    return 0;
  }
  
  size_t offset = 0;
  offset = writeUint8(buffer, offset, static_cast<uint8_t>(versionLen));
  memcpy(buffer + offset, version, versionLen);
  offset += versionLen;

#if HW_ENABLE_DISPLAY
  const char* board = g_displayManager ? g_displayManager->boardRevision() : nullptr;
  if (board) {
    size_t boardLen = strnlen(board, 8);
    if (bufferSize >= offset + 1 + boardLen) {
      offset = writeUint8(buffer, offset, static_cast<uint8_t>(boardLen));
      memcpy(buffer + offset, board, boardLen);
      offset += boardLen;
    }
  }
#endif
  
  return offset;
}

size_t WebSocketTelemetry::buildFirmwareProgress(uint8_t* buffer, size_t bufferSize) {
  // Format: [percent:uint8]
  
  if (bufferSize < 1) {
    return 0;
  }
  
#if HW_ENABLE_OTA
  extern FirmwareUpdateManager* g_firmwareUpdateManager;
  
  uint8_t percent = 0;
  if (g_firmwareUpdateManager && g_firmwareUpdateManager->isReady()) {
    percent = static_cast<uint8_t>(g_firmwareUpdateManager->getProgress());
  }
  
  return writeUint8(buffer, 0, percent);
#else
  return writeUint8(buffer, 0, 0);
#endif
}

size_t WebSocketTelemetry::buildFirmwareSearchResult(uint8_t* buffer, size_t bufferSize) {
  // Format: [has_update:uint8][version_len:uint8][version:bytes][notes_len:uint16][notes:bytes]
  // Note: version and notes only present if has_update=1
  
#if HW_ENABLE_OTA
  extern FirmwareUpdateManager* g_firmwareUpdateManager;
  
  if (!g_firmwareUpdateManager || !g_firmwareUpdateManager->isReady()) {
    return 0;
  }
  
  // OPTIMIZATION: getStateString() now returns const char* (no String allocation)
  const char* state = g_firmwareUpdateManager->getStateString();
  
  // Only send result if search is complete (ready_to_update or idle with no error)
  if (strcmp(state, "ready_to_update") != 0 && strcmp(state, "idle") != 0) {
    return 0;
  }
  
  // FIX: hasUpdate should be based on state, not just remoteVersion presence
  // "ready_to_update" means a NEWER version is available
  // "idle" after search means no newer version (even if remoteVersion is set to older version)
  bool hasUpdate = (strcmp(state, "ready_to_update") == 0);
  
  if (bufferSize < 1) {
    return 0;
  }
  
  size_t offset = 0;
  
  // Write has_update flag
  offset = writeUint8(buffer, offset, hasUpdate ? 1 : 0);
  
  if (hasUpdate) {
    // Enforce hard limits: version max 32 bytes, notes max 160 bytes (UTF-8, strlen)
    const size_t MAX_VERSION_LEN = 32;
    const size_t MAX_NOTES_LEN = 160;
    
    // OPTIMIZATION: Direct const char* access - no heap allocation
    // FirmwareUpdateManager returns pointers to internal cached buffers
    const char* remoteVersion = g_firmwareUpdateManager->getRemoteVersion();
    const char* releaseNotes = g_firmwareUpdateManager->getReleaseNotes();
    
    size_t versionLen = strlen(remoteVersion);
    size_t notesLen = strlen(releaseNotes);
    
    // Truncate to limits
    if (versionLen > MAX_VERSION_LEN) {
      versionLen = MAX_VERSION_LEN;
    }
    if (notesLen > MAX_NOTES_LEN) {
      notesLen = MAX_NOTES_LEN;
    }
    
    // Calculate required size: 1 (has_update) + 1 (version_len) + version + 2 (notes_len) + notes
    size_t requiredSize = 1 + 1 + versionLen + 2 + notesLen;
    
    if (bufferSize < requiredSize) {
      HW_ERROR_PRINTF("[WebSocketTelemetry] FIRMWARE_SEARCH_RESULT frame too large (%zu bytes, max %zu)\n", 
                     requiredSize, bufferSize);
      return 0;
    }
    
    // Write version (length-prefixed string, max 32 chars)
    offset = writeUint8(buffer, offset, static_cast<uint8_t>(versionLen));
    if (versionLen > 0) {
      memcpy(buffer + offset, remoteVersion, versionLen);
      offset += versionLen;
    }
    
    // Write release notes (length-prefixed string, uint16 for length, max 160 bytes)
    offset = writeUint16(buffer, offset, static_cast<uint16_t>(notesLen));
    if (notesLen > 0) {
      memcpy(buffer + offset, releaseNotes, notesLen);
      offset += notesLen;
    }
    
    // No String objects created - direct const char* access eliminates heap allocations
  }
  
  return offset;
#else
  return 0;
#endif
}

size_t WebSocketTelemetry::buildHeartRateSettings(uint8_t* buffer, size_t bufferSize) {
  // Format: [min:uint16][max:uint16][flags:uint8]
  // flags bit0 = limit_min (plus blocked), bit1 = limit_max (minus blocked)
  // Total: 5 bytes (4-byte clients still work)
  
  if (bufferSize < 5) {
    return 0;
  }
  
#if HW_ENABLE_NVS
  extern HeartRateSettings* g_heartRateSettings;
  
  if (!g_heartRateSettings) {
    return 0;
  }
  
  uint16_t minHR = g_heartRateSettings->getMin();
  uint16_t maxHR = g_heartRateSettings->getMax();
  uint8_t flags = 0;
  if (g_heartRateSettings->plusAtLimit()) flags |= 0x01;
  if (g_heartRateSettings->minusAtLimit()) flags |= 0x02;
  
  size_t offset = 0;
  offset = writeUint16(buffer, offset, minHR);
  offset = writeUint16(buffer, offset, maxHR);
  buffer[offset++] = flags;
  
  return offset;
#else
  return 0;
#endif
}

size_t WebSocketTelemetry::buildBikeMetrics(uint8_t* buffer, size_t bufferSize) {
  // Format: [power_w:int16][cadence_rpm:uint16][flags:uint8], invalid values are 0
#if HW_ENABLE_BLE
  static_assert(1 + hw::kBikeMetricsPayloadLen <= MAX_FRAME_SIZE, "BIKE_METRICS must fit into one frame");
  // Latched by BLERelayManager::loop() (same task)
  if (g_bleRelayManager && g_bleRelayManager->ready()) {
    return hw::encodeBikeMetrics(g_bleRelayManager->bikeMetrics(), buffer, bufferSize);
  }
#else
  (void)buffer;
  (void)bufferSize;
#endif
  return 0;
}

size_t WebSocketTelemetry::buildFanControl(uint8_t* buffer, size_t bufferSize) {
#if HW_ENABLE_FAN_POWER_MODE
  static_assert(1 + hw::kFanControlPayloadLen <= MAX_FRAME_SIZE, "FAN_CONTROL must fit into one frame");
  // FanHRAdapter state, written on the loop task like this flush
  hw::FanControlStatus s;
  if (g_fanHrAdapter && g_fanHrAdapter->ready() && g_fanHrAdapter->fanControlStatus(s)) {
    return hw::encodeFanControl(s, buffer, bufferSize);
  }
  // Fan control not running yet (fans/BLE still coming up): stored settings only.
  if (g_fanModeSettings) {
    s = hw::FanControlStatus{};
    s.mode = g_fanModeSettings->mode();
    s.effective = s.mode;
    s.ftpW = g_fanModeSettings->ftpW();
    s.cooldown = g_fanModeSettings->cooldown();
    return hw::encodeFanControl(s, buffer, bufferSize);
  }
#else
  (void)buffer;
  (void)bufferSize;
#endif
  return 0;
}

#if HW_ENABLE_TRAINER_MIRROR
size_t WebSocketTelemetry::buildTrainerStatus(uint8_t* buffer, size_t bufferSize) {
  // Format: [state:uint8][flags:uint8][setup:uint8][name_len:uint8][name:bytes]
  BLERelayManager::TrainerStatus s;
  if (!g_bleRelayManager || !g_bleRelayManager->ready() || bufferSize < 4 + sizeof(s.name)) {
    return 0;
  }
  g_bleRelayManager->trainerStatus(s);
  const uint8_t flags = (s.appConnected ? 0x01 : 0) | (s.mirror ? 0x02 : 0) | (s.enabled ? 0x04 : 0) |
                        (s.mac[0] != '\0' ? 0x08 : 0);
  size_t offset = 0;
  offset = writeUint8(buffer, offset, s.state);
  offset = writeUint8(buffer, offset, flags);
  offset = writeUint8(buffer, offset, s.setup);
  return writeString(buffer, offset, s.name, sizeof(s.name) - 1);
}
#endif

#if HW_ENABLE_BLE
size_t WebSocketTelemetry::buildAppStatus(uint8_t* buffer, size_t bufferSize) {
  // Format: [apps:uint8]
  if (!g_bleRelayManager || !g_bleRelayManager->ready() || bufferSize < 1) {
    return 0;
  }
  return writeUint8(buffer, 0, BikeSensor::centralCount());
}
#endif

#if HW_ENABLE_RIDE_CONTROL
size_t WebSocketTelemetry::buildRideControl(uint8_t* buffer, size_t bufferSize) {
  // Format: [enabled][state][protocol][input][input_selectable][companion][restart_pending][app_len][app:bytes]
  // [gyro][dead_zone] and on the Touch [gyro_rotation], then [save_failed]
  if (bufferSize < RC_PAYLOAD_MAX) {
    return 0;
  }
  RideControl::Status rc;
  RideControl::status(rc);
  char app[RideControl::kAppNameMax + 1];
  const size_t appLen = hw::rideControlViewApp(rc, app);
  size_t offset = 0;
  offset = writeUint8(buffer, offset, rc.enabled ? 1 : 0);
  offset = writeUint8(buffer, offset, static_cast<uint8_t>(hw::rideControlViewState(rc)));
  offset = writeUint8(buffer, offset, static_cast<uint8_t>(rc.protocol));
  offset = writeUint8(buffer, offset, static_cast<uint8_t>(rc.input));
  offset = writeUint8(buffer, offset, HW_ENABLE_DISPLAY ? 1 : 0);
  offset = writeUint8(buffer, offset, rc.companion ? 1 : 0);
  offset = writeUint8(buffer, offset, rc.restartPending ? 1 : 0);
  offset = writeString(buffer, offset, app, appLen);
  offset = writeUint8(buffer, offset, rc.gyro ? 1 : 0);  // Basic: always 0
  offset = writeUint8(buffer, offset, rc.steerStart);
#if HW_ENABLE_DISPLAY
  offset = writeUint8(buffer, offset, rc.gyroRotated ? 1 : 0);
#endif
  offset = writeUint8(buffer, offset, rc.saveFailed ? 1 : 0);
  return offset;
}
#endif

void WebSocketTelemetry::sendFullSnapshot() {
  // Send all snapshot frames on client connect (reconnect safety)
  emitFrame(TelemetryFrameType::SYSTEM_STATUS);
  emitFrame(TelemetryFrameType::SENSORS_SNAPSHOT);
  emitFrame(TelemetryFrameType::FANS_SNAPSHOT);
}

// Helper functions

size_t WebSocketTelemetry::writeString(uint8_t* buffer, size_t offset, const char* str, size_t maxLen) {
  if (!str || !buffer) {
    return offset;
  }
  
  size_t strLen = strlen(str);
  if (strLen > maxLen) {
    strLen = maxLen;
  }
  
  if (strLen > 255) {
    strLen = 255; // Max length for uint8_t
  }
  
  buffer[offset++] = static_cast<uint8_t>(strLen);
  memcpy(buffer + offset, str, strLen);
  return offset + strLen;
}

size_t WebSocketTelemetry::writeUint8(uint8_t* buffer, size_t offset, uint8_t value) {
  if (buffer) {
    buffer[offset] = value;
  }
  return offset + 1;
}

size_t WebSocketTelemetry::writeUint16(uint8_t* buffer, size_t offset, uint16_t value) {
  if (buffer) {
    buffer[offset] = value & 0xFF;
    buffer[offset + 1] = (value >> 8) & 0xFF;
  }
  return offset + 2;
}

size_t WebSocketTelemetry::writeUint32(uint8_t* buffer, size_t offset, uint32_t value) {
  if (buffer) {
    buffer[offset] = value & 0xFF;
    buffer[offset + 1] = (value >> 8) & 0xFF;
    buffer[offset + 2] = (value >> 16) & 0xFF;
    buffer[offset + 3] = (value >> 24) & 0xFF;
  }
  return offset + 4;
}

#endif // HOMEWIND_ENABLE_WEBSOCKET

