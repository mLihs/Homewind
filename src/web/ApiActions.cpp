/**
 * @file ApiActions.cpp
 * @brief HTTP action API handlers implementation
 * 
 * All actions use POST with query params or form-urlencoded.
 * No JSON parsing - deterministic, fast execution.
 */

#include "ApiActions.h"

#if HOMEWIND_ENABLE_API_ACTIONS

#include <string.h>
#include <strings.h>
#include "../core/SystemState.h"
#include "../core/TextUtil.h"
#include "../core/DeviceIdentity.h"
#include "../app/BuildInfo.h"
#include "../core/DebugLog.h"
#include "../core/MaintenanceMode.h"
#include "../core/FanSetupMode.h"
#include "../core/FanSetupLock.h"
#include "../core/FanTypeDecision.h"
#include "WebHelpers.h"
#include "FanSetupServer.h"
#if HW_ENABLE_FAN_SETUP
#include "../fansetup/FsBuf.h"
#endif

#if HOMEWIND_ENABLE_WEBSOCKET
#include "../web/WebSocketTelemetry.h"
// Forward declaration - will be set by App
extern WebSocketTelemetry* g_webSocketTelemetry;
#endif

#if HW_ENABLE_BLE
#include "../core/BLERelayManager.h"
// Forward declaration - will be set by App
extern BLERelayManager* g_bleRelayManager;
#endif

#if HW_ENABLE_FANS
#include "../core/FanController.h"
// Forward declaration - will be set by App
extern FanController* g_fanController;
#endif

#include "../core/FanBlend.h"
#include "../core/BikeMetrics.h"
#if HW_ENABLE_RIDE_CONTROL
#include "../core/RideControl.h"
#include "RideControlView.h"
#endif
#if HW_ENABLE_FAN_POWER_MODE
#include "../core/FanControlFrame.h"
#include "../core/FanHRAdapter.h"
#include "../core/FanModeSettings.h"
extern FanHRAdapter* g_fanHrAdapter;
extern FanModeSettings* g_fanModeSettings;
#endif
#if HW_ENABLE_NVS
#include "../core/HeartRateSettings.h"
extern HeartRateSettings* g_heartRateSettings;
#endif

#if HW_ENABLE_DISPLAY
#include "../core/DisplayManager.h"
#endif

#if HW_ENABLE_OTA
#include "../core/FirmwareUpdateManager.h"
// Forward declaration - will be set by App
extern FirmwareUpdateManager* g_firmwareUpdateManager;
#endif

#if HW_ENABLE_WEB

ApiActions::ApiActions()
  : routesRegistered(false)
{
}

// Centralized maintenance mode gate (must be defined before registerRoutes)

// Heap-free whitelist check using strcmp() - no temporary String objects
static bool isWhitelistedDuringMaintenance(const char* path) {
  // Whitelist: firmware endpoints + maintenance endpoints only
  return
    strcmp(path, "/api/v1/action/firmware/status") == 0 ||
    strcmp(path, "/api/v1/action/firmware/abort") == 0 ||
    strcmp(path, "/api/v1/action/firmware/install") == 0 ||
    strcmp(path, "/api/v1/action/firmware/download") == 0 ||
    strcmp(path, "/api/v1/action/firmware/search") == 0 ||
    strcmp(path, "/api/v1/action/system/maintenance/begin") == 0 ||
    strcmp(path, "/api/v1/action/system/maintenance/end") == 0 ||
    strcmp(path, "/api/v1/action/system/maintenance/status") == 0 ||
    strcmp(path, "/api/v1/action/system/factory_reset") == 0 ||
#if HW_ENABLE_FANS && HW_ENABLE_FAN_DYSON
    strcmp(path, "/api/v1/action/fan/reset") == 0 ||
#endif
    strcmp(path, "/api/v1/action/system/restart") == 0;
}


// Centralized maintenance gate wrapper - single point of enforcement
static void maintenanceGateWrapper(AsyncWebServerRequest* request, void (*handler)(AsyncWebServerRequest*)) {
  if (!request || !handler) {
    return;
  }

  // CSRF: POSTs from other origins cannot set this header without a failing preflight
  if (!WebHelpers::requireHomewindHeader(request)) {
    return;
  }
#if HW_ENABLE_DISPLAY
  if (request->method() == HTTP_POST && g_displayManager) {
    g_displayManager->noteUserActivity();
  }
#endif

  // Get request path as C-string (heap-free)
  const char* path = request->url().c_str();
#if HW_ENABLE_FAN_SETUP
  if (hw::fanSetupLocked(path)) {
    request->send(409, "application/json", "{\"ok\":false,\"error\":\"fan_setup_required\"}");
    return;
  }
#endif

  // If maintenance not active, allow request
  if (!MaintenanceMode::isActive()) {
    handler(request);
    return;
  }
  
  // If whitelisted, allow request
  if (isWhitelistedDuringMaintenance(path)) {
    handler(request);
    return;
  }
  
  // Blocked: send 503
  WebHelpers::sendMaintenance503(request);
}

void ApiActions::registerRoutes(void* serverPtr) {
  if (routesRegistered || !serverPtr) {
    return;
  }
  
  AsyncWebServer* server = static_cast<AsyncWebServer*>(serverPtr);
  if (!server) {
    return;
  }
  
  // Sensor actions (gated via wrapper)
  server->on("/api/v1/action/sensor/connect", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleSensorConnect);
  });
  server->on("/api/v1/action/sensor/disconnect", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleSensorDisconnect);
  });
  server->on("/api/v1/action/sensor/delete", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleSensorDelete);
  });
  server->on("/api/v1/action/sensor/set", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleSensorSet);
  });
  server->on("/api/v1/action/sensor/reload", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleSensorReload);
  });
  server->on("/api/v1/action/sensor/server/pause", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleSensorServerPause);
  });
  server->on("/api/v1/action/sensor/server/resume", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleSensorServerResume);
  });
  
  // Discovery actions (gated via wrapper)
  server->on("/api/v1/action/discovery/start", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleDiscoveryStart);
  });
  server->on("/api/v1/action/discovery/stop", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleDiscoveryStop);
  });
  
  // Fan actions (gated via wrapper)
  server->on("/api/v1/action/fan/control", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleFanControl);
  });
  server->on("/api/v1/action/fan/add", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleFanAdd);
  });
  server->on("/api/v1/action/fan/update", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleFanUpdate);
  });
  server->on("/api/v1/action/fan/discovery/start", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleFanDiscoveryStart);
  });
  server->on("/api/v1/action/fan/discovery/stop", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleFanDiscoveryStop);
  });
  server->on("/api/v1/action/fan/remove", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleFanRemove);
  });
#if HW_ENABLE_FANS && HW_ENABLE_FAN_DYSON
  server->on("/api/v1/action/fan/type", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleFanType);
  });
  server->on("/api/v1/action/fan/reset", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleFanReset);
  });
#endif
#if HW_ENABLE_FAN_SETUP
  // Not gated: answers 409 maintenance_active itself
  server->on("/api/v1/action/fan/setup", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!WebHelpers::requireHomewindHeader(req)) return;
    // The mode accepts no other host, so refuse here before the restart instead of locking the user out
    if (!FanSetupServer::hostAllowed(req)) {
      req->send(403, "application/json", "{\"ok\":false,\"error\":\"host_not_allowed\"}");
      return;
    }
    handleFanSetup(req);
  });
#endif
  
  // Firmware actions (whitelisted for maintenance; still need X-Homewind on POST)
  server->on("/api/v1/action/firmware/search", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!WebHelpers::requireHomewindHeader(req)) return;
    handleFirmwareSearch(req);
  });
  server->on("/api/v1/action/firmware/download", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!WebHelpers::requireHomewindHeader(req)) return;
    handleFirmwareDownload(req);
  });
  server->on("/api/v1/action/firmware/install", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!WebHelpers::requireHomewindHeader(req)) return;
    handleFirmwareInstall(req);
  });
  server->on("/api/v1/action/firmware/abort", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!WebHelpers::requireHomewindHeader(req)) return;
    handleFirmwareAbort(req);
  });
  server->on("/api/v1/action/firmware/status", HTTP_GET, handleFirmwareStatus);
  
  // System info (gated via wrapper)
  server->on("/api/v1/system/info", HTTP_GET, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleSystemInfo);
  });

  // Status snapshot for Karoo / other HTTP clients (no WebSocket slot)
  server->on("/api/v1/state", HTTP_GET, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleState);
  });
  
  // Maintenance mode debug endpoints (whitelisted; POST still needs X-Homewind)
  server->on("/api/v1/action/system/maintenance/begin", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!WebHelpers::requireHomewindHeader(req)) return;
    handleMaintenanceBegin(req);
  });
  server->on("/api/v1/action/system/maintenance/end", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!WebHelpers::requireHomewindHeader(req)) return;
    handleMaintenanceEnd(req);
  });
  server->on("/api/v1/action/system/maintenance/status", HTTP_GET, handleMaintenanceStatus);
  
  // System actions
  server->on("/api/v1/action/system/factory_reset", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!WebHelpers::requireHomewindHeader(req)) return;
    handleFactoryReset(req);
  });
  server->on("/api/v1/action/system/wifi_reset", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleWifiReset);
  });
  server->on("/api/v1/action/system/restart", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleSystemRestart);
  });
  
  // Heart rate settings (gated via wrapper)
  // NOTE: GET endpoint removed - settings are now sent via WebSocket (HEART_RATE_SETTINGS frame)
  server->on("/api/v1/action/heartrate/setmin", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleHeartRateSetMin);
  });
  server->on("/api/v1/action/heartrate/setmax", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleHeartRateSetMax);
  });
  // Karoo / Touch-equivalent: shift HR range ±5 bpm (up = more wind = lower range)
  server->on("/api/v1/action/fan/step", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleFanStep);
  });
#if HW_ENABLE_FAN_POWER_MODE
  server->on("/api/v1/action/fanmode/set", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleFanModeSet);
  });
  server->on("/api/v1/action/fanmode/cycle", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleFanModeCycle);
  });
#endif
#if HW_ENABLE_TRAINER_MIRROR
  server->on("/api/v1/action/trainer/setup", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleTrainerSetup);
  });
  server->on("/api/v1/action/trainer/enable", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleTrainerEnable);
  });
  server->on("/api/v1/action/trainer/forget", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleTrainerForget);
  });
  server->on("/api/v1/action/trainer/status", HTTP_GET, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleTrainerStatus);
  });
#endif
  
#if HW_ENABLE_RIDE_CONTROL
  server->on("/api/v1/action/ridecontrol/settings", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleRideControlSettings);
  });
  // Not gated: answers 409 ERR:maintenance_active itself
  server->on("/api/v1/action/ridecontrol/session", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!WebHelpers::requireHomewindHeader(req)) return;
    handleRideControlSession(req);
  });
#if HW_DEBUG_RIDE_CONTROL_CMD
  server->on("/api/v1/action/ridecontrol/cmd", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleRideControlCmd);
  });
#endif
#endif

  // Telemetry refresh (gated via wrapper)
  server->on("/api/v1/action/telemetry/refresh", HTTP_POST, [](AsyncWebServerRequest* req) {
    maintenanceGateWrapper(req, handleTelemetryRefresh);
  });
  
  routesRegistered = true;
  HW_DEBUG_PRINTLN("[ApiActions] Routes registered");
}

#if HW_ENABLE_FAN_SETUP
void ApiActions::registerFanSetupModeRoutes(void* serverPtr) {
  AsyncWebServer* server = static_cast<AsyncWebServer*>(serverPtr);
  if (!server) return;
  server->on("/api/v1/system/info", HTTP_GET, handleSystemInfo);
}
#endif

// Helper methods

void ApiActions::sendResponse(AsyncWebServerRequest* request, int code, const char* message) {
  if (!request) return;
  if (message) {
    request->send(code, "text/plain", message);
  } else {
    request->send(code, "text/plain", "");
  }
}

void ApiActions::sendError(AsyncWebServerRequest* request, int code, const char* message) {
  sendResponse(request, code, message);
}

void ApiActions::sendSuccess(AsyncWebServerRequest* request, const char* message) {
  sendResponse(request, 200, message ? message : "OK");
}

void ApiActions::sendJSON(AsyncWebServerRequest* request, int code, const char* json) {
  if (!request) return;
  if (json) {
    request->send(code, "application/json", json);
  } else {
    request->send(code, "application/json", "{}");
  }
}

bool ApiActions::getStringParam(AsyncWebServerRequest* request, const char* name, String& out, bool required) {
  bool found = WebHelpers::getStringParam(request, name, out, required);
  if (!found && required) {
    sendError(request, 400, "Missing required parameter");
  }
  return found;
}

bool ApiActions::getBoolParam(AsyncWebServerRequest* request, const char* name, bool& out, bool required) {
  // OPTIMIZATION: Use fixed buffer instead of String (no heap allocation)
  char buffer[16];
  if (!WebHelpers::getParamToBuffer(request, name, buffer, sizeof(buffer), required)) {
    if (required) {
      sendError(request, 400, "Missing required parameter");
    }
    return false;
  }
  
  // In-place lowercase conversion (avoids heap reallocation)
  const char* v = buffer;
  size_t len = strlen(buffer);
  
  // Skip leading whitespace
  while (len > 0 && (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n')) {
    v++;
    len--;
  }
  
  // Skip trailing whitespace (calculate effective length)
  while (len > 0 && (v[len-1] == ' ' || v[len-1] == '\t' || v[len-1] == '\r' || v[len-1] == '\n')) {
    len--;
  }
  
  // Case-insensitive comparison using fixed char buffers
  // Check for common boolean values: "true", "1", "on", "yes"
  out = false;
  if (len == 4 && 
      (v[0] == 't' || v[0] == 'T') && 
      (v[1] == 'r' || v[1] == 'R') && 
      (v[2] == 'u' || v[2] == 'U') && 
      (v[3] == 'e' || v[3] == 'E')) {
    out = true;
  } else if (len == 1 && v[0] == '1') {
    out = true;
  } else if (len == 2 && 
             (v[0] == 'o' || v[0] == 'O') && 
             (v[1] == 'n' || v[1] == 'N')) {
    out = true;
  } else if (len == 3 && 
             (v[0] == 'y' || v[0] == 'Y') && 
             (v[1] == 'e' || v[1] == 'E') && 
             (v[2] == 's' || v[2] == 'S')) {
    out = true;
  }
  
  return true;
}

bool ApiActions::getIntParam(AsyncWebServerRequest* request, const char* name, int& out, bool required) {
  // OPTIMIZATION: Use fixed buffer instead of String (no heap allocation)
  char buffer[32];
  if (!WebHelpers::getParamToBuffer(request, name, buffer, sizeof(buffer), required)) {
    if (required) {
      sendError(request, 400, "Missing required parameter");
    }
    return false;
  }
  
  // In-place trimming using pointer arithmetic (no heap allocation)
  const char* v = buffer;
  size_t len = strlen(buffer);
  
  // Skip leading whitespace
  while (len > 0 && (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n')) {
    v++;
    len--;
  }
  
  // Skip trailing whitespace
  while (len > 0 && (v[len-1] == ' ' || v[len-1] == '\t' || v[len-1] == '\r' || v[len-1] == '\n')) {
    len--;
  }
  
  // Empty string check
  if (len == 0) {
    if (required) {
      sendError(request, 400, "Invalid integer parameter");
    }
    return false;
  }
  
  // Parse integer manually to avoid String allocations
  // Handle optional leading minus sign
  bool negative = false;
  size_t pos = 0;
  if (v[0] == '-') {
    negative = true;
    pos = 1;
    if (len == 1) {
      // Just a minus sign - invalid
      if (required) {
        sendError(request, 400, "Invalid integer parameter");
      }
      return false;
    }
  }
  
  // Parse digits
  long result = 0;
  for (; pos < len; pos++) {
    char c = v[pos];
    if (c < '0' || c > '9') {
      // Non-digit character - invalid
      if (required) {
        sendError(request, 400, "Invalid integer parameter");
      }
      return false;
    }
    result = result * 10 + (c - '0');
    
    // Overflow check (simplified - won't catch all edge cases)
    if (result > 2147483647L) {
      if (required) {
        sendError(request, 400, "Integer overflow");
      }
      return false;
    }
  }
  
  out = negative ? -(int)result : (int)result;
  return true;
}

bool ApiActions::getUint8Param(AsyncWebServerRequest* request, const char* name, uint8_t& out, bool required) {
  int value;
  if (!getIntParam(request, name, value, required)) {
    return false;
  }
  
  if (value < 0 || value > 255) {
    if (required) {
      sendError(request, 400, "Parameter out of range");
    }
    return false;
  }
  
  out = static_cast<uint8_t>(value);
  return true;
}

bool ApiActions::validateSensorId(const String& id) {
  if (id.length() == 0 || id.length() > 128) {
    return false;
  }
  return true;
}

bool ApiActions::validateFanToken(const String& token) {
  // Fan tokens must be exactly 32 hex characters
  if (token.length() != 32) {
    return false;
  }
  
  for (size_t i = 0; i < token.length(); i++) {
    char c = token.charAt(i);
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
      return false;
    }
  }
  
  return true;
}

bool ApiActions::validateSensorType(const String& type) {
  // Case-insensitive comparison without String allocation
  // Valid types: "HR", "CSC", "PWR" (case-insensitive)
  const char* t = type.c_str();
  return strcasecmp(t, "HR") == 0 || strcasecmp(t, "CSC") == 0 || strcasecmp(t, "PWR") == 0;
}

#if HW_ENABLE_FANS && HW_ENABLE_FAN_DYSON
static bool fanTypeIsDyson() {
  return g_fanController && g_fanController->fanType() == FanDriverType::Dyson;
}

// Dyson id = last 8 characters of the serial (concept 4.4).
static bool resolveDysonId(String& token) {
  if (!g_fanController || !g_fanController->ready()) return false;
  FanConfig config;
  for (uint8_t i = 0; i < FanController::MAX_FANS; i++) {
    if (!g_fanController->getFanConfig(i, config)) continue;
    const size_t len = strlen(config.token);
    if (strcasecmp(config.token, token.c_str()) == 0 ||
        (token.length() == 8 && len >= 8 && strcasecmp(config.token + len - 8, token.c_str()) == 0)) {
      token = config.token;
      return true;
    }
  }
  return false;
}
#endif

bool ApiActions::validateFanIdentity(const String& token) {
#if HW_ENABLE_FANS && HW_ENABLE_FAN_DYSON
  if (fanTypeIsDyson()) return token.length() > 0;  // resolveFanToken matched a stored serial
#endif
  return validateFanToken(token);
}

bool ApiActions::resolveFanToken(String& token) {
#if HW_ENABLE_FANS && HW_ENABLE_FAN_DYSON
  if (fanTypeIsDyson()) return resolveDysonId(token);
#endif
  // If id provided (8 chars), try to resolve to full token
  if (token.length() == 8) {
    // Try to find fan by first 8 chars (case-insensitive, no heap allocation)
#if HW_ENABLE_FANS
    if (!g_fanController || !g_fanController->ready()) {
      return false;
    }
    
    FanConfig config;
    bool found = false;
    const char* searchId = token.c_str();
    for (uint8_t i = 0; i < FanController::MAX_FANS; i++) {
      if (g_fanController->getFanConfig(i, config)) {
        // Compare first 8 chars without creating substring (avoids heap allocation)
        if (strlen(config.token) >= 8 && strncasecmp(config.token, searchId, 8) == 0) {
          token = config.token;
          found = true;
          break;
        }
      }
    }
    return found;
#else
    return false;
#endif
  }
  // Already a full token (32 chars) or invalid length
  return token.length() == 32;
}

bool ApiActions::checkSystemReady() {
  // Check if system is ready (WiFi connected, services initialized)
  return SystemState::isReady();
}

// Sensor action handlers

#if HW_ENABLE_BLE
// Commands are applied by BLERelayManager::loop(); 200 = accepted, WS confirms.
static void sendBleEnqueueResult(AsyncWebServerRequest* request, BleEnqueueResult result) {
  switch (result) {
    case BleEnqueueResult::ACCEPTED:
      request->send(200, "text/plain", "OK");
      break;
    case BleEnqueueResult::FULL:
      request->send(503, "text/plain", "BLE command queue full");
      break;
    case BleEnqueueResult::NOT_FOUND:
      request->send(404, "text/plain", "Sensor not found");
      break;
    case BleEnqueueResult::STALE:
      request->send(409, "text/plain", "Discovery result no longer valid");
      break;
    case BleEnqueueResult::CLOSED:
      request->send(409, "text/plain", "Maintenance active");
      break;
#if HW_ENABLE_TRAINER_MIRROR
    case BleEnqueueResult::TOO_MANY:
      request->send(409, "text/plain", "Besides the heart-rate strap, at most two devices");
      break;
    case BleEnqueueResult::TRAINER_MAC:
      request->send(409, "text/plain", "This device is the trainer");
      break;
    case BleEnqueueResult::BUSY:
      request->send(409, "text/plain", "Discovery or trainer setup running");
      break;
    case BleEnqueueResult::NO_TRAINER:
      request->send(409, "text/plain", "No trainer set up");
      break;
#endif
  }
}
#endif

void ApiActions::handleSensorConnect(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_BLE
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
#endif
  
  String name;
  if (!getStringParam(request, "name", name, false)) {
    // Try "id" as fallback
    if (!getStringParam(request, "id", name, true)) {
      return;
    }
  }
  
  if (name.length() == 0) {
    sendError(request, 400, "Missing sensor name/id");
    return;
  }
  
#if HW_ENABLE_BLE
  sendBleEnqueueResult(request, g_bleRelayManager->enqueueConnect(name.c_str()));
#else
  sendSuccess(request, "OK");
#endif
}

void ApiActions::handleSensorDisconnect(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_BLE
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
#endif
  
  String name;
  if (!getStringParam(request, "name", name, false)) {
    // Try "id" as fallback
    if (!getStringParam(request, "id", name, true)) {
      return;
    }
  }
  
  if (name.length() == 0) {
    sendError(request, 400, "Missing sensor name/id");
    return;
  }
  
#if HW_ENABLE_BLE
  sendBleEnqueueResult(request, g_bleRelayManager->enqueueDisconnect(name.c_str()));
#else
  sendSuccess(request, "OK");
#endif
}

void ApiActions::handleSensorDelete(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_BLE
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
#endif
  
  String name;
  if (!getStringParam(request, "name", name, false)) {
    // Try "id" as fallback
    if (!getStringParam(request, "id", name, true)) {
      return;
    }
  }
  
  if (name.length() == 0) {
    sendError(request, 400, "Missing sensor name/id");
    return;
  }
  
#if HW_ENABLE_BLE
  sendBleEnqueueResult(request, g_bleRelayManager->enqueueDelete(name.c_str()));
#else
  sendSuccess(request, "OK");
#endif
}

void ApiActions::handleSensorSet(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_BLE
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
#endif
  
  // Get index parameter (discovery cache index, or -1 for cancel)
  // OPTIMIZATION: Use getIntParam directly (no String allocation)
  int index;
  if (!getIntParam(request, "index", index, false)) {
    sendError(request, 400, "Missing sensor index parameter");
    return;
  }
  
  // Handle cancel (-1)
  if (index < 0) {
    sendSuccess(request, "Cancelled");
    return;
  }
  
#if HW_ENABLE_BLE
  if (index > 255) {
    sendError(request, 404, "Invalid sensor index (not found in discovery cache)");
    return;
  }

  // Discovery generation the index belongs to (DISCOVERY_RESULTS frame).
  // Pre-1.6.0 WebUIs send no generation: use the current discovery list.
  char genStr[12];
  unsigned long generation;
  if (WebHelpers::getParamToBuffer(request, "generation", genStr, sizeof(genStr), false)) {
    char* end = nullptr;
    generation = strtoul(genStr, &end, 10);
    if (end == genStr || *end != '\0') {
      sendError(request, 400, "Invalid generation parameter");
      return;
    }
  } else {
    uint32_t current = 0;
    g_bleRelayManager->discoverySnapshot(current);
    generation = current;
  }
  
  // Get forceApply parameter (optional)
  // OPTIMIZATION: Use fixed buffer instead of String
  char forceStr[8];
  bool forceApply = false;
  if (WebHelpers::getParamToBuffer(request, "forceApply", forceStr, sizeof(forceStr), false) || 
      WebHelpers::getParamToBuffer(request, "force", forceStr, sizeof(forceStr), false)) {
    forceApply = (strcmp(forceStr, "true") == 0 || strcmp(forceStr, "1") == 0);
  }
  
  sendBleEnqueueResult(request, g_bleRelayManager->enqueueSetFromDiscovery(
      static_cast<uint32_t>(generation), static_cast<uint8_t>(index), forceApply));
#else
  sendSuccess(request, "OK");
#endif
}

void ApiActions::handleSensorReload(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_BLE
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
  
  sendBleEnqueueResult(request, g_bleRelayManager->enqueueReload());
#else
  sendSuccess(request, "OK");
#endif
}

void ApiActions::handleSensorServerPause(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_BLE
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
  
  sendBleEnqueueResult(request, g_bleRelayManager->requestServerPaused(true));
#else
  sendSuccess(request, "OK");
#endif
}

void ApiActions::handleSensorServerResume(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_BLE
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
  
  sendBleEnqueueResult(request, g_bleRelayManager->requestServerPaused(false));
#else
  sendSuccess(request, "OK");
#endif
}

// Discovery action handlers

void ApiActions::handleDiscoveryStart(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_BLE
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
#endif
  
  String type;
  if (!getStringParam(request, "type", type, false)) {
    // Type is optional - use default if not provided
    type = "";
  }
  
  if (type.length() > 0 && !validateSensorType(type)) {
    sendError(request, 400, "Invalid sensor type");
    return;
  }
  
#if HW_ENABLE_BLE
  // Empty type = all; otherwise HR, CSC or PWR (validated above)
  uint8_t mask = hw::kBleTypeHR | hw::kBleTypeCSC | hw::kBleTypePWR;
  if (type.length() > 0) {
    if (strcasecmp(type.c_str(), "HR") == 0) mask = hw::kBleTypeHR;
    else if (strcasecmp(type.c_str(), "CSC") == 0) mask = hw::kBleTypeCSC;
    else mask = hw::kBleTypePWR;
  }
  // "busy" (discovery already open) is reported in the DISCOVERY_STATUS frame
  sendBleEnqueueResult(request, g_bleRelayManager->requestDiscoveryStart(mask));
#else
  sendSuccess(request, "OK");
#endif
}

void ApiActions::handleDiscoveryStop(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_BLE
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
  
  sendBleEnqueueResult(request, g_bleRelayManager->requestDiscoveryStop());
#else
  sendSuccess(request, "OK");
#endif
}

// Fan action handlers

void ApiActions::handleFanControl(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_FANS
  if (!g_fanController || !g_fanController->ready()) {
    sendError(request, 503, "Fan controller not available");
    return;
  }
  
  // The slot addresses the fan, so no token reaches the browser or a request
  int slot = -1;
  if (!getIntParam(request, "slot", slot, true)) return;
  FanConfig cfg;
  if (slot < 0 || slot >= FanController::MAX_FANS || !g_fanController->getFanConfig(slot, cfg)) {
    sendError(request, 404, "Fan not found");
    return;
  }
  const String token(cfg.token);

  bool active;
  // Support both "active" and "controlState" parameters
  // OPTIMIZATION: Use fixed buffer instead of String
  char controlState[16];
  if (WebHelpers::getParamToBuffer(request, "controlState", controlState, sizeof(controlState), false)) {
    // Case-insensitive check for "ACTIVE" (avoid strcasecmp for portability)
    active = (strcmp(controlState, "ACTIVE") == 0 || 
              strcmp(controlState, "active") == 0 || 
              strcmp(controlState, "1") == 0);
  } else if (!getBoolParam(request, "active", active, true)) {
    return;
  }
  
  if (!g_fanController->setFanControlState(token, active)) {
    if (MaintenanceMode::admissionClosed()) {
      sendError(request, 409, "Maintenance active");
      return;
    }
    sendError(request, 500, "Failed to set fan control state");
    return;
  }
  
  sendSuccess(request, "OK");
#else
  sendError(request, 503, "Fans not enabled");
#endif
}

void ApiActions::handleFanDiscoveryStart(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
  // TODO: Integrate with fan manager
  // if (!fanManager.startDiscovery()) {
  //   sendError(request, 409, "Discovery already in progress");
  //   return;
  // }
  
  sendSuccess(request, "OK");
}

void ApiActions::handleFanDiscoveryStop(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
  // TODO: Integrate with fan manager
  // if (!fanManager.stopDiscovery()) {
  //   sendError(request, 500, "Failed to stop discovery");
  //   return;
  // }
  
  sendSuccess(request, "OK");
}

void ApiActions::handleFanAdd(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_FANS
  if (!g_fanController || !g_fanController->ready()) {
    sendError(request, 503, "Fan controller not available");
    return;
  }
  
#if HW_ENABLE_FAN_DYSON
  if (g_fanController->fanType() == FanDriverType::None) {
    sendError(request, 409, "fan_type_not_set");
    return;
  }
  if (g_fanController->fanType() == FanDriverType::Dyson) {
    handleFanAddDyson(request);
    return;
  }
#endif

  String token;
  if (!getStringParam(request, "token", token, true)) {
    return;
  }
  
  if (!validateFanToken(token)) {
    sendError(request, 400, "Invalid fan token");
    return;
  }
  
  if (!g_fanController->addFan(token)) {
    if (MaintenanceMode::admissionClosed()) {
      sendError(request, 409, "Maintenance active");
      return;
    }
    sendError(request, 500, "Failed to add fan");
    return;
  }
  
  sendSuccess(request, "OK");
#else
  sendError(request, 503, "Fans not enabled");
#endif
}

void ApiActions::handleFanUpdate(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_FANS
  if (!g_fanController || !g_fanController->ready()) {
    sendError(request, 503, "Fan controller not available");
    return;
  }

#if HW_ENABLE_FAN_DYSON
  if (fanTypeIsDyson()) {
    handleFanUpdateDyson(request);
    return;
  }
#endif
  
  String oldToken;
  if (!getStringParam(request, "oldToken", oldToken, false)) {
    if (!getStringParam(request, "token", oldToken, false)) {
      sendError(request, 400, "Missing oldToken or token parameter");
      return;
    }
  }
  
  String newToken;
  if (!getStringParam(request, "newToken", newToken, false)) {
    if (!getStringParam(request, "token", newToken, false)) {
      sendError(request, 400, "Missing newToken or token parameter");
      return;
    }
  }
  
  if (!validateFanToken(oldToken) || !validateFanToken(newToken)) {
    sendError(request, 400, "Invalid fan token");
    return;
  }
  
  if (!g_fanController->updateFanToken(oldToken, newToken)) {
    if (MaintenanceMode::admissionClosed()) {
      sendError(request, 409, "Maintenance active");
      return;
    }
    sendError(request, 500, "Failed to update fan token");
    return;
  }
  
  sendSuccess(request, "OK");
#else
  sendError(request, 503, "Fans not enabled");
#endif
}

void ApiActions::handleFanRemove(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_FANS
  if (!g_fanController || !g_fanController->ready()) {
    sendError(request, 503, "Fan controller not available");
    return;
  }
  
  String token;
  // Try token first, then id (first 8 chars of token)
  if (!getStringParam(request, "token", token, false)) {
    if (!getStringParam(request, "id", token, false)) {
      sendError(request, 400, "Missing token or id parameter");
      return;
    }
  }
  
  // Resolve token from ID (8 chars) to full token (32 chars)
  if (!resolveFanToken(token)) {
    sendError(request, 404, "Fan not found");
    return;
  }
  
  if (!validateFanIdentity(token)) {
    sendError(request, 400, "Invalid fan token");
    return;
  }
  
  // Removal, library cleanup and the NVS save are queued for loop()
  if (!g_fanController->removeFanFast(token)) {
    if (MaintenanceMode::admissionClosed()) {
      sendError(request, 409, "Maintenance active");
      return;
    }
    sendError(request, 500, "Failed to remove fan");
    return;
  }
  
  sendSuccess(request, "OK");
#else
  sendError(request, 503, "Fans not enabled");
#endif
}

// Optional POST type=xiaomi|dyson; false on any other value. Absent: kFanTypeNone.
[[maybe_unused]] static bool fanTypeParam(AsyncWebServerRequest* request, uint8_t& type) {
  const AsyncWebParameter* p = request->getParam("type", true);
  const char* asked = p ? p->value().c_str() : "";
  type = !strcmp(asked, "xiaomi") ? hw::kFanTypeXiaomi
         : !strcmp(asked, "dyson") ? hw::kFanTypeDyson
                                   : hw::kFanTypeNone;
  return !*asked || type != hw::kFanTypeNone;
}

#if HW_ENABLE_FANS && HW_ENABLE_FAN_DYSON
static void sendAdmitResult(AsyncWebServerRequest* request, hw::MaintAdmit admit, const char* job);

// fan/add for Dyson: serial, ptype, cred, ip. Buffers are one byte larger than
// the stored fields so an over-long value fails addDysonFan instead of being cut.
void ApiActions::handleFanAddDyson(AsyncWebServerRequest* request) {
  char serial[hw::kDysonSerialMax + 1];
  char ptype[hw::kDysonProductMax + 1];
  char cred[hw::kDysonCredMax + 1];
  char ip[17];
  if (!WebHelpers::getParamToBuffer(request, "serial", serial, sizeof(serial), true) ||
      !WebHelpers::getParamToBuffer(request, "ptype", ptype, sizeof(ptype), true) ||
      !WebHelpers::getParamToBuffer(request, "cred", cred, sizeof(cred), true) ||
      !WebHelpers::getParamToBuffer(request, "ip", ip, sizeof(ip), true)) {
    sendError(request, 400, "Missing serial, ptype, cred or ip");
    return;
  }
  const FanController::DysonAddResult res = g_fanController->addDysonFan(serial, ptype, cred, ip);
  memset(cred, 0, sizeof(cred));
  switch (res) {
    case FanController::DysonAddResult::Ok:
      sendSuccess(request, "OK");
      return;
    case FanController::DysonAddResult::Invalid:
      sendError(request, 400, "Invalid Dyson fan");
      return;
    case FanController::DysonAddResult::Exists:
      sendError(request, 409, "fan_exists");
      return;
    case FanController::DysonAddResult::Full:
      sendError(request, 409, "no_free_slot");
      return;
    case FanController::DysonAddResult::Busy:
      break;
  }
  if (MaintenanceMode::admissionClosed()) {
    sendError(request, 409, "Maintenance active");
    return;
  }
  sendError(request, 503, "busy");
}

// fan/update for Dyson: id (or token = serial) and a new ip and/or cred.
// The credential belongs in the form body, like in fan/add.
void ApiActions::handleFanUpdateDyson(AsyncWebServerRequest* request) {
  String serial;
  if (!getStringParam(request, "id", serial, false) && !getStringParam(request, "token", serial, false)) {
    sendError(request, 400, "Missing id, or ip and cred");
    return;
  }
  char ip[17];
  char cred[hw::kDysonCredMax + 1];
  const bool hasIp = WebHelpers::getParamToBuffer(request, "ip", ip, sizeof(ip), false) && ip[0];
  const bool hasCred = WebHelpers::getParamToBuffer(request, "cred", cred, sizeof(cred), false) && cred[0];
  if (!hasIp && !hasCred) {
    sendError(request, 400, "Missing id, or ip and cred");
    return;
  }
  IPAddress addr;
  if (hasIp && (!addr.fromString(ip) || addr == IPAddress(0, 0, 0, 0))) {
    memset(cred, 0, sizeof(cred));
    sendError(request, 400, "Invalid ip");
    return;
  }
  bool credValid = !hasCred || strnlen(cred, sizeof(cred)) < hw::kDysonCredMax;
  for (const char* c = cred; hasCred && credValid && *c; ++c) credValid = *c > ' ' && *c <= '~';
  if (!credValid) {
    memset(cred, 0, sizeof(cred));
    sendError(request, 400, "Invalid cred");
    return;
  }
  if (!resolveFanToken(serial)) {
    memset(cred, 0, sizeof(cred));
    sendError(request, 404, "Fan not found");
    return;
  }
  bool ok = !hasIp || g_fanController->updateDysonIp(serial, ip);
  if (ok && hasCred) ok = g_fanController->updateDysonCred(serial, cred);
  memset(cred, 0, sizeof(cred));
  if (!ok) {
    if (MaintenanceMode::admissionClosed()) {
      sendError(request, 409, "Maintenance active");
      return;
    }
    sendError(request, 503, "busy");
    return;
  }
  sendSuccess(request, "OK");
}

void ApiActions::handleFanType(AsyncWebServerRequest* request) {
  if (!g_fanController || !g_fanController->ready()) {
    sendError(request, 503, "Fan controller not available");
    return;
  }
  char type[8];
  if (!WebHelpers::getParamToBuffer(request, "type", type, sizeof(type), true)) {
    sendError(request, 400, "Missing type");
    return;
  }
  FanDriverType t;
  if (strcmp(type, "xiaomi") == 0) {
    t = FanDriverType::Xiaomi;
  } else if (strcmp(type, "dyson") == 0) {
    t = FanDriverType::Dyson;
  } else {
    sendError(request, 400, "type must be xiaomi or dyson");
    return;
  }
  if (g_fanController->fanType() != FanDriverType::None || g_fanController->fanTypePending()) {
    request->send(409, "application/json", "{\"ok\":false,\"error\":\"fan_type_already_set\"}");
    return;
  }
  if (!g_fanController->setFanType(t)) {
    sendError(request, 500, "Failed to store fan type");
    return;
  }
  HW_DEBUG_PRINTF("[ApiActions] fan_type=%s stored, restarting\n", type);
  MaintenanceMode::requestRestart();
  request->send(202, "application/json", "{\"ok\":true,\"job\":\"restart\"}");
}

void ApiActions::handleFanReset(AsyncWebServerRequest* request) {
  // Whitelisted like factory_reset; erase and reboot run in loop() after the maintenance ACK.
  // type= switches the manufacturer: the job stores it instead of clearing fan_type.
  uint8_t type;
  if (!fanTypeParam(request, type)) {
    request->send(400, "application/json", "{\"ok\":false,\"error\":\"bad_type\"}");
    return;
  }
  HW_DEBUG_PRINTLN("[Reset] Fan reset requested");
  sendAdmitResult(request, MaintenanceMode::requestFanReset(type), "fan_reset");
}
#endif

#if HW_ENABLE_FAN_SETUP
void ApiActions::handleFanSetup(AsyncWebServerRequest* request) {
  if (MaintenanceMode::admissionClosed() || FanSetupMode::enterPending()) {
    request->send(409, "application/json", "{\"ok\":false,\"error\":\"maintenance_active\"}");
    return;
  }
#if HW_ENABLE_OTA
  if (g_firmwareUpdateManager && g_firmwareUpdateManager->isUpdating()) {
    request->send(409, "application/json", "{\"ok\":false,\"error\":\"update_running\"}");
    return;
  }
#endif
#if HW_ENABLE_TRAINER_MIRROR
  if (g_bleRelayManager && g_bleRelayManager->ready()) {
    BLERelayManager::TrainerStatus s;
    g_bleRelayManager->trainerStatus(s);
    if (s.appConnected) {
      request->send(409, "application/json", "{\"ok\":false,\"error\":\"app_connected\"}");
      return;
    }
  }
#endif
  // The manufacturer is chosen before the mode; it reaches NVS only when the mode saves.
  uint8_t type = hw::kFanTypeNone;
#if HW_ENABLE_FANS
  if (g_fanController) type = static_cast<uint8_t>(g_fanController->fanType());
#endif
  uint8_t askedType;
  if (!fanTypeParam(request, askedType)) {
    request->send(400, "application/json", "{\"ok\":false,\"error\":\"bad_type\"}");
    return;
  }
  if (!hw::fanTypeValid(type)) {
    if (askedType == hw::kFanTypeNone) {
      request->send(400, "application/json", "{\"ok\":false,\"error\":\"type_required\"}");
      return;
    }
    type = askedType;
  } else if (askedType != hw::kFanTypeNone && askedType != type) {
    request->send(400, "application/json", "{\"ok\":false,\"error\":\"type_mismatch\"}");
    return;
  }
  // What the setup page opens first; an unknown fan opens the overview.
  uint8_t open = FanSetupMode::kOpenNone;
  const AsyncWebParameter* openParam = request->getParam("open", true);
  const AsyncWebParameter* fanParam = request->getParam("fan", true);
  if (openParam && openParam->value() == "add") {
    open = FanSetupMode::kOpenAdd;
  } else if (fanParam) {
    const String& v = fanParam->value();
    if (v.length() == 1 && v[0] >= '0' && v[0] <= '3') open = static_cast<uint8_t>(v[0] - '0');
  }
  if (!FanSetupMode::requestEnter()) {
    request->send(409, "application/json", "{\"ok\":false,\"error\":\"maintenance_active\"}");
    return;
  }
  char token[FanSetupMode::kTokenHexLen + 1];
  FanSetupMode::arm(token, sizeof(token), type, open);
  char json[96];
  snprintf(json, sizeof(json), "{\"ok\":true,\"job\":\"fan_setup\",\"token\":\"%s\"}", token);
  fansetup::secureZero(token, sizeof(token));
  HW_DEBUG_PRINTLN("[ApiActions] Fan setup requested, fans off and restart");
  request->send(202, "application/json", json);
  fansetup::secureZero(json, sizeof(json));
}
#endif

// Firmware action handlers

void ApiActions::handleFirmwareSearch(AsyncWebServerRequest* request) {
  // Whitelisted - no maintenance gate check
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_OTA
  if (!g_firmwareUpdateManager || !g_firmwareUpdateManager->isReady()) {
    sendError(request, 503, "Firmware update not available");
    return;
  }
  
  if (g_firmwareUpdateManager->isUpdating() || MaintenanceMode::admissionClosed()) {
    sendError(request, 409, "Update already in progress");
    return;
  }
  
  // Request async search (returns immediately)
  if (!g_firmwareUpdateManager->requestSearch()) {
    sendError(request, 500, "Failed to start search");
    return;
  }
  
  // Return 202 Accepted - search is in progress, UI should poll status
  request->send(202, "application/json", "{\"ok\":true,\"state\":\"searching\"}");
#else
  sendError(request, 503, "Firmware update not enabled");
  return;
#endif
}

void ApiActions::handleFirmwareDownload(AsyncWebServerRequest* request) {
  // Whitelisted - no maintenance gate check
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_OTA
  if (!g_firmwareUpdateManager || !g_firmwareUpdateManager->isReady()) {
    sendError(request, 503, "Firmware update not available");
    return;
  }
  
  // Admission + enqueue only; the loop quiesces BLE/fans, the worker downloads
  // after the ACK. Progress and result via firmware/status (design §7.4).
  switch (g_firmwareUpdateManager->requestDownload()) {
    case FirmwareUpdateManager::DownloadRequest::ACCEPTED:
      request->send(202, "application/json", "{\"ok\":true,\"job\":\"ota\",\"state\":\"quiescing\"}");
      return;
    case FirmwareUpdateManager::DownloadRequest::CONFLICT:
      request->send(409, "application/json", "{\"ok\":false,\"error\":\"maintenance_active\"}");
      return;
    case FirmwareUpdateManager::DownloadRequest::NOT_READY:
      request->send(409, "application/json", "{\"ok\":false,\"error\":\"not_ready_to_update\"}");
      return;
    case FirmwareUpdateManager::DownloadRequest::QUEUE_FAILED:
      request->send(500, "application/json", "{\"ok\":false,\"error\":\"restart_required\"}");
      return;
  }
#else
  sendError(request, 503, "Firmware update not enabled");
  return;
#endif
}

void ApiActions::handleFirmwareInstall(AsyncWebServerRequest* request) {
  // Whitelisted - no maintenance gate check
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_OTA
  if (!g_firmwareUpdateManager || !g_firmwareUpdateManager->isReady()) {
    sendError(request, 503, "Firmware update not available");
    return;
  }
  
  // Installation is handled automatically by GitFirmwareUpdate after download
  // This endpoint just confirms the transition
  if (!g_firmwareUpdateManager->startInstall()) {
    sendError(request, 400, "Firmware not ready for installation");
    return;
  }
#else
  sendError(request, 503, "Firmware update not enabled");
  return;
#endif
  
  sendSuccess(request, "OK");
}

void ApiActions::handleFirmwareAbort(AsyncWebServerRequest* request) {
  // Whitelisted - no maintenance gate check
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HW_ENABLE_OTA
  if (!g_firmwareUpdateManager || !g_firmwareUpdateManager->isReady()) {
    sendError(request, 503, "Firmware update not available");
    return;
  }
  
  if (!g_firmwareUpdateManager->abort()) {
    sendError(request, 500, "Failed to abort update");
    return;
  }
#else
  sendError(request, 503, "Firmware update not enabled");
  return;
#endif
  
  sendSuccess(request, "OK");
}

void ApiActions::handleFirmwareStatus(AsyncWebServerRequest* request) {
  // Whitelisted - no maintenance gate check
  // Status endpoint - always available (read-only)
#if HW_ENABLE_OTA
  if (!g_firmwareUpdateManager || !g_firmwareUpdateManager->isReady()) {
    sendResponse(request, 200, "state=unavailable\n");
    return;
  }
  
  // Fixed-size buffer for deterministic response (no heap allocation)
  static const size_t OUT_BUF_SIZE = 512;
  static_assert(OUT_BUF_SIZE >= 512, "Buffer must be at least 512 bytes");
  char out[OUT_BUF_SIZE];
  size_t used = 0;
  bool truncated = false;
  
  // OPTIMIZATION: All getters now return const char* (no String allocation)
  const char* state = g_firmwareUpdateManager->getStateString();
  int progress = g_firmwareUpdateManager->getProgress();
  const char* error = g_firmwareUpdateManager->getLastError();
  const char* remoteVersion = g_firmwareUpdateManager->getRemoteVersion();
  // const char* releaseNotes = g_firmwareUpdateManager->getReleaseNotes();  // Unused, delivered via WS
  
  // Build response in text/plain format (key=value pairs) using fixed buffer
  if (!appendf(out, OUT_BUF_SIZE, used, "state=%s\nprogress=%d\n", 
               state, progress)) {
    truncated = true;
  }
  
  if (error[0] != '\0' && !truncated) {
    if (!appendf(out, OUT_BUF_SIZE, used, "error=%s\n", error)) {
      truncated = true;
    }
  }
  
  if (remoteVersion[0] != '\0' && !truncated) {
    // Truncate version to max 32 chars
    char versionBuf[33];
    truncate_ascii(versionBuf, sizeof(versionBuf), remoteVersion, 32, false);
    if (!appendf(out, OUT_BUF_SIZE, used, "remote_version=%s\n", versionBuf)) {
      truncated = true;
    }
  }
  
  // Notes delivered via WebSocket FIRMWARE_SEARCH_RESULT frame
  // Omit from HTTP to keep response small
  // (releaseNotes available via getReleaseNotes() if needed)
  
  if (truncated) {
    // Indicate truncation in response
    appendf(out, OUT_BUF_SIZE, used, "truncated=1\n");
  }
  
  // Ensure NUL termination
  if (used >= OUT_BUF_SIZE) {
    used = OUT_BUF_SIZE - 1;
  }
  out[used] = '\0';
  
  sendResponse(request, 200, out);
#else
  sendResponse(request, 200, "state=disabled\n");
#endif
}

void ApiActions::handleSystemInfo(AsyncWebServerRequest* request) {
  // System info endpoint (read-only)
  // Returns: name, version, build_id, uptime, free_heap, device_id, hostname
  // (+ board, te_pulses with display). Fixed 512-byte buffer, 768 with the Ride Control counters.
  static const size_t OUT_BUF_SIZE = (HW_ENABLE_RIDE_CONTROL && HW_DEBUG_RIDE_CONTROL_CMD) ? 768 : 512;
  static_assert(OUT_BUF_SIZE >= 512, "Buffer must be at least 512 bytes");
  char out[OUT_BUF_SIZE];
  size_t used = 0;
  bool truncated = false;
  
  // Truncate build_id to max 8 chars
  const char* buildId = BuildInfo::getBuildId();
  char buildIdBuf[9];
  truncate_ascii(buildIdBuf, sizeof(buildIdBuf), buildId, 8, false);
  
  // Truncate version to max 32 chars
  const char* version = BuildInfo::getVersion();
  char versionBuf[33];
  truncate_ascii(versionBuf, sizeof(versionBuf), version, 32, false);

  char deviceId[hw::kDeviceIdMax];
  char hostname[hw::kHostnameMax];
  const uint64_t mac = ESP.getEfuseMac();
  hw::formatDeviceId(deviceId, sizeof(deviceId), mac);
  hw::formatHostname(hostname, sizeof(hostname), mac);
  
  if (!appendf(out, OUT_BUF_SIZE, used, "name=%s\nversion=%s\nbuild_id=%s\n",
               BuildInfo::getName(), versionBuf, buildIdBuf)) {
    truncated = true;
  }
  
  if (!truncated) {
    if (!appendf(out, OUT_BUF_SIZE, used, "uptime_ms=%lu\nfree_heap=%lu\nlargest_free_block=%lu\nready=%d\n",
                 SystemState::getUptimeMs(), 
                 SystemState::getFreeHeap(),
                 SystemState::getLargestFreeBlock(),
                 SystemState::isReady() ? 1 : 0)) {
      truncated = true;
    }
  }

  if (!truncated) {
    if (!appendf(out, OUT_BUF_SIZE, used, "device_id=%s\nhostname=%s\n",
                 deviceId, hostname)) {
      truncated = true;
    }
  }

#if HW_ENABLE_FAN_SETUP
  if (!truncated && !appendf(out, OUT_BUF_SIZE, used, FanSetupMode::active() ? "mode=fan_setup\n" : "fan_setup=1\n")) {
    truncated = true;
  }
  static const char* const kSetupResult[] = {nullptr, "ended", "unchanged", "saved", "failed"};
  const char* setupResult = kSetupResult[FanSetupMode::lastResult()];
  if (!truncated && setupResult && !appendf(out, OUT_BUF_SIZE, used, "fan_setup_result=%s\n", setupResult)) {
    truncated = true;
  }
#endif

#if HW_ENABLE_FANS && HW_ENABLE_FAN_DYSON
#if HW_ENABLE_FAN_SETUP
  if (!truncated && !FanSetupMode::active()) {
#else
  if (!truncated) {
#endif
    const bool known = g_fanController && g_fanController->fanTypeResolved();
    const FanDriverType ft = known ? g_fanController->fanType() : FanDriverType::None;
    if (!appendf(out, OUT_BUF_SIZE, used, "fan_type=%s\n",
                 !known ? "unknown"
                 : ft == FanDriverType::Dyson ? "dyson" : ft == FanDriverType::Xiaomi ? "xiaomi" : "none")) {
      truncated = true;
    }
  }
#endif

#if HW_ENABLE_RIDE_CONTROL && HW_DEBUG_RIDE_CONTROL_CMD
  if (!truncated
#if HW_ENABLE_FAN_SETUP
      && !FanSetupMode::active()
#endif
  ) {
    RideControl::Status rc;
    RideControl::status(rc);
    // Short keys: with every line at its longest the answer stays within OUT_BUF_SIZE.
    if (!appendf(out, OUT_BUF_SIZE, used,
                 "rc_d_input=%lu\nrc_d_age=%lu\nrc_d_burst=%lu\nrc_d_queue=%lu\n"
                 "rc_stack_min=%lu\nrc_gap_ms=%lu\n"
                 "rc_d_stop=%lu\nrc_d_notsent=%lu\nrc_save_fail=%d\nrc_restart=%d\n",
                 static_cast<unsigned long>(rc.dropInput), static_cast<unsigned long>(rc.dropAge),
                 static_cast<unsigned long>(rc.dropBurst), static_cast<unsigned long>(rc.dropQueueFull),
                 static_cast<unsigned long>(rc.stackFreeMin), static_cast<unsigned long>(rc.maxLoopGapMs),
                 static_cast<unsigned long>(rc.dropStopped), static_cast<unsigned long>(rc.dropNotSent),
                 rc.saveFailed ? 1 : 0, rc.restartPending ? 1 : 0)) {
      truncated = true;
    }
    const RideControl::KarooCounters& k = rc.karoo;
    if (!truncated && !appendf(out, OUT_BUF_SIZE, used,
                               "rc_k_ok=%lu\nrc_k_drop=%lu,%lu,%lu,%lu,%lu,%lu\nrc_k_dup=%lu\n"
                               "rc_k_sess=%lu\nrc_k_delay_ms=%lu\n",
                               static_cast<unsigned long>(k.ok), static_cast<unsigned long>(k.drop[0]),
                               static_cast<unsigned long>(k.drop[1]), static_cast<unsigned long>(k.drop[2]),
                               static_cast<unsigned long>(k.drop[3]), static_cast<unsigned long>(k.drop[4]),
                               static_cast<unsigned long>(k.drop[5]), static_cast<unsigned long>(k.dup),
                               static_cast<unsigned long>(k.sessions), static_cast<unsigned long>(k.maxDelayMs))) {
      truncated = true;
    }
  }
#endif

#if HW_ENABLE_DISPLAY
  if (!truncated && g_displayManager && g_displayManager->boardRevision()) {
    if (!appendf(out, OUT_BUF_SIZE, used, "board=%s\nte_pulses=%lu\n",
                 g_displayManager->boardRevision(),
                 static_cast<unsigned long>(g_displayManager->tePulseCount()))) {
      truncated = true;
    }
  }
#endif
  
  if (truncated) {
    // Indicate truncation in response
    appendf(out, OUT_BUF_SIZE, used, "truncated=1\n");
  }
  
  // Ensure NUL termination
  if (used >= OUT_BUF_SIZE) {
    used = OUT_BUF_SIZE - 1;
  }
  out[used] = '\0';
  
  sendResponse(request, 200, out);
}

void ApiActions::handleState(AsyncWebServerRequest* request) {
  // Karoo / HTTP clients: key=value snapshot (docs/AGENT + Feature request schema).
  // Names are last so commas/spaces in them do not break parsing.
  static const size_t OUT_BUF_SIZE = 768;
  char out[OUT_BUF_SIZE];
  size_t used = 0;
  bool truncated = false;

  auto modeName = [](hw::FanMode m) -> const char* {
    switch (m) {
      case hw::FanMode::Smart:  return "smart";
      case hw::FanMode::Hybrid: return "hybrid";
      default:                  return "pure";
    }
  };

  hw::FanMode mode = hw::FanMode::Pure;
  hw::FanMode effective = hw::FanMode::Pure;
  uint8_t fanPct = 0;
  uint16_t ftp = 0;
#if HW_ENABLE_FAN_POWER_MODE
  if (g_fanModeSettings) {
    mode = g_fanModeSettings->mode();
    effective = mode;
    ftp = g_fanModeSettings->ftpW();
  }
  if (g_fanHrAdapter && g_fanHrAdapter->ready()) {
    hw::FanControlStatus st;
    if (g_fanHrAdapter->fanControlStatus(st)) {
      mode = st.mode;
      effective = st.effective;
      fanPct = st.targetOn ? st.targetPct : 0;
      ftp = st.ftpW;
    } else {
      const hw::FanControlStatus live = g_fanHrAdapter->currentStatus();
      mode = live.mode;
      effective = live.effective;
      fanPct = live.targetOn ? live.targetPct : 0;
      ftp = live.ftpW;
    }
  }
#endif

  char fans[16];
  {
    // 0 empty, 1 on, 2 off, 3 error — four fixed slots
    uint8_t slot[4] = {0, 0, 0, 0};
#if HW_ENABLE_FANS
    if (g_fanController && g_fanController->ready()) {
      for (uint8_t i = 0; i < FanController::MAX_FANS && i < 4; i++) {
        FanConfig cfg;
        if (!g_fanController->getFanConfig(i, cfg)) {
          slot[i] = 0;
          continue;
        }
        FanSlotView info;
        if (!FanBus::slot(i, info)) {
          slot[i] = 3;
          continue;
        }
        const FanParticipationState p = FanBus::participation(i);
        if (p == FanParticipationState::ERROR || !info.ready) {
          slot[i] = 3;
        } else if (p == FanParticipationState::ACTIVE) {
          slot[i] = 1;
        } else {
          slot[i] = 2;
        }
      }
    }
#endif
    snprintf(fans, sizeof(fans), "%u,%u,%u,%u", slot[0], slot[1], slot[2], slot[3]);
  }

  uint16_t hr = 0;
  uint16_t hrMin = 80;
  uint16_t hrMax = 160;
  const char* limit = "none";
#if HW_ENABLE_NVS
  if (g_heartRateSettings && g_heartRateSettings->ready()) {
    hrMin = g_heartRateSettings->getMin();
    hrMax = g_heartRateSettings->getMax();
    // Plus lowers the range (−5); minus raises it (+5). Same as Touch.
    const bool blockPlus = g_heartRateSettings->plusAtLimit();
    const bool blockMinus = g_heartRateSettings->minusAtLimit();
    if (blockPlus && blockMinus) limit = "min";  // at both hard ends; plus is the tighter UX
    else if (blockPlus) limit = "min";
    else if (blockMinus) limit = "max";
  }
#endif
#if HW_ENABLE_BLE
  if (g_bleRelayManager && g_bleRelayManager->ready()) {
    uint16_t bpm = 0;
    if (g_bleRelayManager->lastHeartRate(bpm)) hr = bpm;
  }
#endif

  char hrSensor = '-';
  char pwrSensor = '-';
  char cscSensor = '-';
  char hrName[64];
  char pwrName[64];
  char cscName[64];
  hrName[0] = pwrName[0] = cscName[0] = '\0';
#if HW_ENABLE_BLE
  if (g_bleRelayManager && g_bleRelayManager->ready()) {
    HwSensorInfo sensors[BLERelayManager::MAX_SENSORS];
    const uint8_t count =
        g_bleRelayManager->getConfiguredSensors(sensors, BLERelayManager::MAX_SENSORS);
    for (uint8_t i = 0; i < count; i++) {
      const char flag = sensors[i].connected ? '1' : '0';
      if (strcmp(sensors[i].type, "HR") == 0) {
        hrSensor = flag;
        strncpy(hrName, sensors[i].name, sizeof(hrName) - 1);
        hrName[sizeof(hrName) - 1] = '\0';
      } else if (strcmp(sensors[i].type, "PWR") == 0) {
        pwrSensor = flag;
        strncpy(pwrName, sensors[i].name, sizeof(pwrName) - 1);
        pwrName[sizeof(pwrName) - 1] = '\0';
      } else if (strcmp(sensors[i].type, "CSC") == 0) {
        cscSensor = flag;
        strncpy(cscName, sensors[i].name, sizeof(cscName) - 1);
        cscName[sizeof(cscName) - 1] = '\0';
      }
    }
  }
#endif

  int powerW = 0;
  uint8_t powerValid = 0;
  uint8_t powerFromTrainer = 0;
  uint16_t cadenceRpm = 0;
  uint8_t cadenceValid = 0;
  uint8_t cadenceFromPower = 0;
#if HW_ENABLE_BLE
  if (g_bleRelayManager && g_bleRelayManager->ready()) {
    const hw::BikeMetrics& m = g_bleRelayManager->bikeMetrics();
    powerValid = (m.flags & hw::kBikePowerValid) ? 1 : 0;
    powerFromTrainer = (m.flags & hw::kBikePowerFromTrainer) ? 1 : 0;
    powerW = m.powerW;
    if (powerW < 0) powerW = 0;
    cadenceValid = (m.flags & hw::kBikeCadenceValid) ? 1 : 0;
    cadenceFromPower = (m.flags & hw::kBikeCadenceFromPower) ? 1 : 0;
    cadenceRpm = m.cadenceRpm;
  }
#endif

  uint8_t trainerState = 0;
  uint8_t trainerMirror = 0;
  uint16_t speedDkmh = 0;
  uint8_t speedValid = 0;
  char trainerName[32];
  trainerName[0] = '\0';
#if HW_ENABLE_TRAINER_MIRROR
  if (g_bleRelayManager && g_bleRelayManager->ready()) {
    BLERelayManager::TrainerStatus ts;
    g_bleRelayManager->trainerStatus(ts);
    trainerState = ts.state;
    trainerMirror = ts.mirror ? 1 : 0;
    strncpy(trainerName, ts.name, sizeof(trainerName) - 1);
    trainerName[sizeof(trainerName) - 1] = '\0';
    speedValid = g_bleRelayManager->trainerSpeed(speedDkmh) ? 1 : 0;
  }
#endif

  uint8_t apps = 0;
#if HW_ENABLE_BLE
  apps = BikeSensor::centralCount();
#endif

  if (!appendf(out, OUT_BUF_SIZE, used,
               "v=1\nmode=%s\neffective=%s\nfan_pct=%u\nfans=%s\n"
               "hr=%u\nhr_min=%u\nhr_max=%u\nftp=%u\nlimit=%s\n"
               "hr_sensor=%c\npwr_sensor=%c\ncsc_sensor=%c\n"
               "power=%d,%u,%u\ncadence=%u,%u,%u\nspeed=%u,%u\n"
               "trainer=%u,%u\napps=%u\n",
               modeName(mode), modeName(effective), static_cast<unsigned>(fanPct), fans,
               static_cast<unsigned>(hr), static_cast<unsigned>(hrMin),
               static_cast<unsigned>(hrMax), static_cast<unsigned>(ftp), limit,
               hrSensor, pwrSensor, cscSensor,
               powerW, static_cast<unsigned>(powerValid),
               static_cast<unsigned>(powerFromTrainer),
               static_cast<unsigned>(cadenceRpm), static_cast<unsigned>(cadenceValid),
               static_cast<unsigned>(cadenceFromPower),
               static_cast<unsigned>(speedDkmh), static_cast<unsigned>(speedValid),
               static_cast<unsigned>(trainerState), static_cast<unsigned>(trainerMirror),
               static_cast<unsigned>(apps))) {
    truncated = true;
  }

#if HW_ENABLE_RIDE_CONTROL
  if (!truncated) {
    RideControl::Status rc;
    RideControl::status(rc);
    static const char* const kRcState[] = {"off", "nowifi", "waiting", "app", "lost"};
    const char* rcState = kRcState[static_cast<uint8_t>(hw::rideControlViewState(rc))];
    char rcApp[RideControl::kAppNameMax + 1];
    hw::rideControlViewApp(rc, rcApp);
    const bool rcSess = RideControl::sessionFor(request->client()->getRemoteAddress4().addr);
    if (!appendf(out, OUT_BUF_SIZE, used, "rc=%s\nrc_proto=%s\nrc_input=%s\nrc_comp=%u\nrc_sess=%u\nrc_app=%s\n",
                 rcState, rc.protocol == RideControl::Protocol::Zwift ? "zwift" : "obc",
                 rc.input == RideControl::Input::Karoo ? "karoo" : "touch",
                 rc.companion ? 1u : 0u, rcSess ? 1u : 0u, rcApp)) {
      truncated = true;
    }
  }
#endif

  if (!truncated) {
    if (!appendf(out, OUT_BUF_SIZE, used,
                 "hr_name=%s\npwr_name=%s\ncsc_name=%s\ntrainer_name=%s\n",
                 hrName, pwrName, cscName, trainerName)) {
      truncated = true;
    }
  }

  if (truncated) {
    appendf(out, OUT_BUF_SIZE, used, "truncated=1\n");
  }
  if (used >= OUT_BUF_SIZE) used = OUT_BUF_SIZE - 1;
  out[used] = '\0';
  sendResponse(request, 200, out);
}

#if HW_ENABLE_RIDE_CONTROL
// Degrees "3", "12" or "3.0" (one or two digits) to 0.1 degrees; -1 for anything else.
static int parseWholeDegrees(const char* v) {
  if (v[0] < '1' || v[0] > '9') return -1;
  int deg = v[0] - '0';
  size_t i = 1;
  if (v[i] >= '0' && v[i] <= '9') deg = deg * 10 + (v[i++] - '0');
  if (v[i] == '.' && v[i + 1] == '0') i += 2;
  return v[i] == '\0' ? deg * 10 : -1;
}

// Applies one setting and answers: 200 OK; 400 ERR:bad_input (also an unknown name);
// 409 ERR:input_fixed (Basic, input), ERR:maintenance_active or ERR:restart_pending;
// 503 ERR:not_started. They work with the feature off; protocol and zwift_reset save and
// restart by themselves.
void ApiActions::answerRideControlSetting(AsyncWebServerRequest* request, const char* name, const char* value) {
  bool setterOk = true;
  if (strcmp(name, "enable") == 0) {
    if (strcmp(value, "0") != 0 && strcmp(value, "1") != 0) { sendError(request, 400, "ERR:bad_input"); return; }
    setterOk = RideControl::setEnabled(value[0] == '1');
  } else if (strcmp(name, "input") == 0) {
    if (strcasecmp(value, "touch") == 0) setterOk = RideControl::setInput(RideControl::Input::Touch);
    else if (strcasecmp(value, "karoo") == 0) setterOk = RideControl::setInput(RideControl::Input::Karoo);
    else { sendError(request, 400, "ERR:bad_input"); return; }
#if HW_ENABLE_DISPLAY
  } else if (strcmp(name, "gyro") == 0) {
    if (strcmp(value, "0") != 0 && strcmp(value, "1") != 0) { sendError(request, 400, "ERR:bad_input"); return; }
    setterOk = RideControl::setGyro(value[0] == '1');
  } else if (strcmp(name, "gyro_rotation") == 0) {
    if (strcmp(value, "0") != 0 && strcmp(value, "180") != 0) { sendError(request, 400, "ERR:bad_input"); return; }
    setterOk = RideControl::setGyroRotation(value[0] == '1');
#endif
  } else if (strcmp(name, "dead_zone") == 0) {
    const int deci = parseWholeDegrees(value);
    if (!RideControl::validSteerStart(deci)) { sendError(request, 400, "ERR:bad_input"); return; }
    setterOk = RideControl::setSteerStart(static_cast<uint8_t>(deci));
  } else if (strcmp(name, "protocol") == 0) {
    RideControl::Protocol protocol;
    if (strcasecmp(value, "obc") == 0) protocol = RideControl::Protocol::Obc;
    else if (strcasecmp(value, "zwift") == 0) protocol = RideControl::Protocol::Zwift;
    else { sendError(request, 400, "ERR:bad_input"); return; }
    setterOk = RideControl::setProtocol(protocol);
  } else if (strcmp(name, "zwift_reset") == 0) {
    if (strcmp(value, "1") != 0) { sendError(request, 400, "ERR:bad_input"); return; }
    setterOk = RideControl::zwiftReset();
  } else {
    sendError(request, 400, "ERR:bad_input");
    return;
  }

  if (setterOk) {
    sendSuccess(request);
#if !HW_ENABLE_DISPLAY
  } else if (strcmp(name, "input") == 0) {
    sendError(request, 409, "ERR:input_fixed");
#endif
  } else if (MaintenanceMode::admissionClosed()) {
    sendError(request, 409, "ERR:maintenance_active");
  } else if (MaintenanceMode::restartPending()) {
    sendError(request, 409, "ERR:restart_pending");
  } else {
    sendError(request, 503, "ERR:not_started");
  }
}

// Exactly one parameter in total: enable=0|1, input=touch|karoo, gyro=0|1 (Touch only),
// gyro_rotation=0|180 (Touch only), dead_zone=3|6|9|12 (degrees), protocol=obc|zwift or
// zwift_reset=1. A protocol equal to the running one answers OK without a restart.
void ApiActions::handleRideControlSettings(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  if (request->params() != 1) {
    sendError(request, 400, "ERR:bad_input");
    return;
  }
  const AsyncWebParameter* param = request->getParam(0);
  answerRideControlSetting(request, param->name().c_str(), param->value().c_str());
}

// Karoo companion session (docs/RIDE_CONTROL_COMPANION.md), no parameters. 200
// token=<8 hex>\nport=<port>\n, the token bound to the caller's IPv4 address; 409
// ERR:ridecontrol_off, ERR:input_touch, ERR:maintenance_active, ERR:restart_pending or
// ERR:ipv4_only; 429 ERR:wait with Retry-After (seconds); 503 ERR:not_started.
void ApiActions::handleRideControlSession(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  uint32_t token = 0;
  uint32_t retryAfterS = 0;
  switch (RideControl::startSession(request->client()->getRemoteAddress4().addr, token, retryAfterS)) {
    case RideControl::SessionResult::Ok: {
      char out[32];
      snprintf(out, sizeof(out), "token=%08lx\nport=%u\n", static_cast<unsigned long>(token),
               static_cast<unsigned>(HW_RC_KAROO_PORT));
      sendResponse(request, 200, out);
      return;
    }
    case RideControl::SessionResult::Wait: {
      AsyncWebServerResponse* response = request->beginResponse(429, "text/plain", "ERR:wait");
      response->addHeader("Retry-After", static_cast<long>(retryAfterS));
      request->send(response);
      return;
    }
    case RideControl::SessionResult::Off:
      sendError(request, 409, "ERR:ridecontrol_off");
      return;
    case RideControl::SessionResult::InputTouch:
      sendError(request, 409, "ERR:input_touch");
      return;
    case RideControl::SessionResult::Maintenance:
      sendError(request, 409, "ERR:maintenance_active");
      return;
    case RideControl::SessionResult::RestartPending:
      sendError(request, 409, "ERR:restart_pending");
      return;
    case RideControl::SessionResult::NoIpv4:
      sendError(request, 409, "ERR:ipv4_only");
      return;
    case RideControl::SessionResult::NotStarted:
      sendError(request, 503, "ERR:not_started");
      return;
  }
}

#if HW_DEBUG_RIDE_CONTROL_CMD
// Test builds only. Exactly one parameter in total: shift=up|down, turn=left|right,
// steer=left|right|none (need the feature on; 409 ERR:ridecontrol_off, 503 ERR:queue_full) or
// one of the settings of handleRideControlSettings().
// Commands post as Source::Test, which no input filter drops.
void ApiActions::handleRideControlCmd(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  if (request->params() != 1) {
    sendError(request, 400, "ERR:bad_input");
    return;
  }
  const AsyncWebParameter* param = request->getParam(0);
  const char* name = param->name().c_str();
  const char* value = param->value().c_str();

  RideControl::Command cmd = RideControl::Command::SteerNone;
  if (strcmp(name, "shift") == 0) {
    if (strcasecmp(value, "up") == 0) cmd = RideControl::Command::ShiftUp;
    else if (strcasecmp(value, "down") == 0) cmd = RideControl::Command::ShiftDown;
    else { sendError(request, 400, "ERR:bad_input"); return; }
  } else if (strcmp(name, "turn") == 0) {
    if (strcasecmp(value, "left") == 0) cmd = RideControl::Command::TurnLeft;
    else if (strcasecmp(value, "right") == 0) cmd = RideControl::Command::TurnRight;
    else { sendError(request, 400, "ERR:bad_input"); return; }
  } else if (strcmp(name, "steer") == 0) {
    if (strcasecmp(value, "left") == 0) cmd = RideControl::Command::SteerLeft;
    else if (strcasecmp(value, "right") == 0) cmd = RideControl::Command::SteerRight;
    else if (strcasecmp(value, "none") == 0) cmd = RideControl::Command::SteerNone;
    else { sendError(request, 400, "ERR:bad_input"); return; }
  } else {
    answerRideControlSetting(request, name, value);
    return;
  }

  RideControl::Status st;
  RideControl::status(st);
  if (!st.enabled) {
    sendError(request, 409, "ERR:ridecontrol_off");
    return;
  }
  if (!RideControl::post(RideControl::Source::Test, cmd)) {
    sendError(request, 503, "ERR:queue_full");
    return;
  }
  sendSuccess(request);
}
#endif
#endif

// Maintenance endpoints (design §7.4: one-way until reboot)

static void sendAdmitResult(AsyncWebServerRequest* request, hw::MaintAdmit admit, const char* job) {
  char json[96];
  if (admit == hw::MaintAdmit::ACCEPTED || admit == hw::MaintAdmit::ALREADY) {
    snprintf(json, sizeof(json), "{\"ok\":true,\"job\":\"%s\"}", job);
    request->send(202, "application/json", json);
  } else {
    request->send(409, "application/json", "{\"ok\":false,\"error\":\"maintenance_active\"}");
  }
}

void ApiActions::handleMaintenanceBegin(AsyncWebServerRequest* request) {
  // Whitelisted - no maintenance gate check (by definition)
  // Manual maintenance only: an erase or a download needs its own endpoint.
  sendAdmitResult(request, MaintenanceMode::request(hw::MaintReason::MANUAL), "maintenance");
}

void ApiActions::handleMaintenanceEnd(AsyncWebServerRequest* request) {
  // Whitelisted - no maintenance gate check (by definition)
  // Documented no-op: maintenance ends with a reboot.
  MaintenanceMode::end();
  request->send(409, "application/json", "{\"ok\":false,\"error\":\"restart_required\"}");
}

void ApiActions::handleMaintenanceStatus(AsyncWebServerRequest* request) {
  // Whitelisted, heap-free
  char json[320];
  int n = snprintf(json, sizeof(json),
                   "{\"state\":\"%s\",\"reason\":\"%s\",\"result\":\"%s\",\"restart_required\":%s",
                   MaintenanceMode::stateString(), MaintenanceMode::reasonString(),
                   MaintenanceMode::resultString(),
                   MaintenanceMode::restartRequired() ? "true" : "false");
  if (n > 0 && static_cast<size_t>(n) < sizeof(json) &&
      strcmp(MaintenanceMode::resultString(), "failed") == 0) {
    n += snprintf(json + n, sizeof(json) - static_cast<size_t>(n),
                  ",\"failed_step\":\"%s\",\"failed_elapsed_ms\":%lu",
                  MaintenanceMode::failedStepString(),
                  static_cast<unsigned long>(MaintenanceMode::failedElapsedMs()));
  }
  uint32_t attempted = 0;
  uint32_t failedMask = 0;
  if (n > 0 && static_cast<size_t>(n) < sizeof(json) &&
      MaintenanceMode::factoryResetReport(attempted, failedMask)) {
    n += snprintf(json + n, sizeof(json) - static_cast<size_t>(n),
                  ",\"factory_reset\":{\"attempted\":%lu,\"failed_mask\":%lu}",
                  static_cast<unsigned long>(attempted), static_cast<unsigned long>(failedMask));
  }
  if (n > 0 && static_cast<size_t>(n) < sizeof(json) - 1) {
    json[n++] = '}';
    json[n] = '\0';
  }
  request->send(200, "application/json", json);
}

void ApiActions::handleFactoryReset(AsyncWebServerRequest* request) {
  // Whitelisted - no maintenance gate check (by definition)
  // Erase and reboot run in loop() after the maintenance ACK.
  HW_DEBUG_PRINTLN("[Reset] Factory reset requested");
  const hw::MaintAdmit admit = MaintenanceMode::request(hw::MaintReason::FACTORY_RESET);
#if HW_ENABLE_WIFI && HW_WIFI_BACKEND_WML
  if (admit == hw::MaintAdmit::ACCEPTED || admit == hw::MaintAdmit::ALREADY) {
    // The WiFi credentials are erased too: the device comes back as access point.
    request->send(202, "application/json",
                  "{\"ok\":true,\"job\":\"factory_reset\",\"ap_mode_after_reboot\":true}");
    return;
  }
#endif
  sendAdmitResult(request, admit, "factory_reset");
}

void ApiActions::handleSystemRestart(AsyncWebServerRequest* request) {
  // Whitelisted: also the way out of maintenance
  HW_DEBUG_PRINTLN("[ApiActions] Device restart requested");
  MaintenanceMode::requestRestart();
  request->send(202, "application/json", "{\"ok\":true,\"job\":\"restart\"}");
}

void ApiActions::handleWifiReset(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
#if HW_ENABLE_WIFI && HW_WIFI_BACKEND_WML
  if (!MaintenanceMode::requestWifiReset()) {
    request->send(409, "application/json", "{\"ok\":false,\"error\":\"maintenance_active\"}");
    return;
  }
  HW_DEBUG_PRINTLN("[ApiActions] WiFi reset queued, WML will reboot");
  request->send(202, "application/json", "{\"ok\":true,\"job\":\"wifi_reset\",\"rebooting\":true}");
#else
  sendError(request, 503, "WiFi reset not available");
#endif
}

#if HW_ENABLE_NVS
// NOTE: handleHeartRateGet() removed - settings are now sent via WebSocket (HEART_RATE_SETTINGS frame)

void ApiActions::handleHeartRateSetMin(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
  if (!g_heartRateSettings) {
    sendError(request, 503, "Heart rate settings not available");
    return;
  }
  
  int value;
  if (!getIntParam(request, "value", value, true)) {
    return;
  }
  
  if (value < 0 || value > 65535) {
    sendError(request, 400, "Invalid value");
    return;
  }
  
  uint16_t minValue = static_cast<uint16_t>(value);
  uint16_t newMin;
  uint16_t newMax;
  if (g_heartRateSettings->requestMin(minValue, newMin, newMax)) {
    char json[128];
    snprintf(json, sizeof(json), "{\"min\":%u,\"max\":%u}", newMin, newMax);
    sendJSON(request, 200, json);
  } else if (MaintenanceMode::admissionClosed()) {
    sendError(request, 409, "Maintenance active");
  } else {
    sendError(request, 500, "Failed to set min heart rate");
  }
}

void ApiActions::handleHeartRateSetMax(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
  if (!g_heartRateSettings) {
    sendError(request, 503, "Heart rate settings not available");
    return;
  }
  
  int value;
  if (!getIntParam(request, "value", value, true)) {
    return;
  }
  
  if (value < 0 || value > 65535) {
    sendError(request, 400, "Invalid value");
    return;
  }
  
  uint16_t maxValue = static_cast<uint16_t>(value);
  uint16_t newMin;
  uint16_t newMax;
  if (g_heartRateSettings->requestMax(maxValue, newMin, newMax)) {
    char json[128];
    snprintf(json, sizeof(json), "{\"min\":%u,\"max\":%u}", newMin, newMax);
    sendJSON(request, 200, json);
  } else if (MaintenanceMode::admissionClosed()) {
    sendError(request, 409, "Maintenance active");
  } else {
    sendError(request, 500, "Failed to set max heart rate");
  }
}

// dir=up|down: up = more wind (lower HR range, −5 bpm), down = less wind (+5 bpm).
// Same path as the Touch plus/minus; FanHRAdapter releases the Smart/Hybrid hold
// when the range changes. 409 ERR:limit_min|limit_max when the step would cross 50/200.
void ApiActions::handleFanStep(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
#if !HW_ENABLE_NVS
  sendError(request, 503, "Heart rate settings not available");
#else
  if (!g_heartRateSettings) {
    sendError(request, 503, "Heart rate settings not available");
    return;
  }

  char dir[8];
  if (!WebHelpers::getParamToBuffer(request, "dir", dir, sizeof(dir), true)) {
    sendError(request, 400, "dir required (up|down)");
    return;
  }
  int8_t steps = 0;
  if (strcasecmp(dir, "up") == 0) {
    steps = -1;  // plus / more wind
  } else if (strcasecmp(dir, "down") == 0) {
    steps = 1;   // minus / less wind
  } else {
    sendError(request, 400, "dir must be up or down");
    return;
  }

  uint16_t newMin = 0;
  uint16_t newMax = 0;
  const HrShiftResult result = g_heartRateSettings->requestShift(steps, newMin, newMax);
  if (result == HrShiftResult::Applied) {
    char out[48];
    snprintf(out, sizeof(out), "min=%u\nmax=%u\n", newMin, newMax);
    sendResponse(request, 200, out);
  } else if (result == HrShiftResult::Rejected) {
    sendError(request, 409, "Maintenance active");
  } else {
    // LimitMin/LimitMax: requestShift already marks HEART_RATE_SETTINGS dirty.
    sendError(request, 409,
              result == HrShiftResult::LimitMin ? "ERR:limit_min" : "ERR:limit_max");
  }
#endif
}

#if HW_ENABLE_FAN_POWER_MODE
// mode: pure|smart|hybrid, ftp: watts (clamped to 100..500), cooldown: -2..2; all optional,
// applied together.
// Values are read back through the FAN_CONTROL frame.
void ApiActions::handleFanModeSet(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  if (!g_fanModeSettings || !g_heartRateSettings) {
    sendError(request, 503, "Fan mode settings not available");
    return;
  }

  char modeBuf[16];
  const bool setMode = WebHelpers::getParamToBuffer(request, "mode", modeBuf, sizeof(modeBuf));
  uint8_t mode = 0;
  if (setMode) {
    if (strcasecmp(modeBuf, "pure") == 0) {
      mode = static_cast<uint8_t>(hw::FanMode::Pure);
    } else if (strcasecmp(modeBuf, "smart") == 0) {
      mode = static_cast<uint8_t>(hw::FanMode::Smart);
    } else if (strcasecmp(modeBuf, "hybrid") == 0) {
      mode = static_cast<uint8_t>(hw::FanMode::Hybrid);
    } else {
      sendError(request, 400, "Invalid mode");
      return;
    }
  }

  const bool setFtp = request->hasParam("ftp", true) || request->hasParam("ftp");
  int ftp = 0;
  if (setFtp && !getIntParam(request, "ftp", ftp, true)) {
    return;
  }
  if (setFtp && (ftp < 0 || ftp > 65535)) {
    sendError(request, 400, "Invalid ftp");
    return;
  }
  const bool setCooldown = request->hasParam("cooldown", true) || request->hasParam("cooldown");
  int cooldown = 0;
  if (setCooldown && !getIntParam(request, "cooldown", cooldown, true)) {
    return;
  }
  if (setCooldown && !hw::fanCooldownValid(cooldown)) {
    sendError(request, 400, "Invalid cooldown");
    return;
  }
  if (!setMode && !setFtp && !setCooldown) {
    sendError(request, 400, "mode, ftp or cooldown required");
    return;
  }

  if (setMode && mode == static_cast<uint8_t>(hw::FanMode::Hybrid)) {
    const char* reason = FanModeSettings::hybridBlockReason();
    if (reason) {
      char json[64];
      snprintf(json, sizeof(json), "{\"ok\":false,\"error\":\"%s\"}", reason);
      sendJSON(request, 409, json);
      return;
    }
  }

  if (g_fanModeSettings->request(setMode, mode, setFtp, static_cast<uint16_t>(ftp), setCooldown,
                                 static_cast<int8_t>(cooldown))) {
    sendJSON(request, 200, "{\"ok\":true}");
  } else if (MaintenanceMode::admissionClosed()) {
    sendJSON(request, 409, "{\"ok\":false,\"error\":\"maintenance_active\"}");
  } else {
    sendError(request, 500, "Failed to set fan mode");
  }
}

// Pure → Smart → Hybrid → Pure; skips Hybrid when hybridBlockReason() is set (same as Touch).
void ApiActions::handleFanModeCycle(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  if (!g_fanModeSettings) {
    sendError(request, 503, "Fan mode settings not available");
    return;
  }

  hw::FanMode next = hw::FanMode::Pure;
  switch (g_fanModeSettings->mode()) {
    case hw::FanMode::Pure:  next = hw::FanMode::Smart; break;
    case hw::FanMode::Smart: next = hw::FanMode::Hybrid; break;
    default:                 next = hw::FanMode::Pure; break;
  }
  if (next == hw::FanMode::Hybrid && FanModeSettings::hybridBlockReason()) {
    next = hw::FanMode::Pure;
  }

  if (g_fanModeSettings->request(true, static_cast<uint8_t>(next), false, 0, false, 0)) {
    const char* name = "pure";
    if (next == hw::FanMode::Smart) name = "smart";
    else if (next == hw::FanMode::Hybrid) name = "hybrid";
    char out[32];
    snprintf(out, sizeof(out), "mode=%s\n", name);
    sendResponse(request, 200, out);
  } else if (MaintenanceMode::admissionClosed()) {
    sendError(request, 409, "Maintenance active");
  } else {
    sendError(request, 500, "Failed to cycle fan mode");
  }
}
#endif // HW_ENABLE_FAN_POWER_MODE

#if HW_ENABLE_TRAINER_MIRROR
// Trainer mirror (AGENT_TRAINER_MIRROR.md Task 4). setup/enable/forget are applied
// by BLERelayManager::loop(); setup and enable take effect after system/restart.
void ApiActions::handleTrainerSetup(AsyncWebServerRequest* request) {
  if (!checkSystemReady() || !g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
  // WebUI: generation + index of DISCOVERY_RESULTS instead of mac + name.
  int index = 0;
  if (request->hasParam("index", true) || request->hasParam("index")) {
    char genStr[12];
    char* end = nullptr;
    const unsigned long generation =
        WebHelpers::getParamToBuffer(request, "generation", genStr, sizeof(genStr), false)
            ? strtoul(genStr, &end, 10) : 0;
    if (!getIntParam(request, "index", index, true)) {
      return;
    }
    if (!end || end == genStr || *end != '\0' || index < 0 || index > 255) {
      sendError(request, 400, "Invalid generation or index");
      return;
    }
    sendBleEnqueueResult(request, g_bleRelayManager->enqueueTrainerSetupFromDiscovery(
        static_cast<uint32_t>(generation), static_cast<uint8_t>(index)));
    return;
  }
  char mac[20];
  if (!WebHelpers::getParamToBuffer(request, "mac", mac, sizeof(mac)) || !hw::bleAddressValid(mac, 0)) {
    sendError(request, 400, "Invalid mac");
    return;
  }
  // Sent unescaped in trainer/status JSON.
  char name[33];
  WebHelpers::getParamToBuffer(request, "name", name, sizeof(name));
  bool nameOk = strlen(name) < sizeof(name) - 1;
  for (const char* c = name; *c; c++) {
    if (*c == '"' || *c == '\\' || static_cast<unsigned char>(*c) < 0x20) nameOk = false;
  }
  if (!nameOk) {
    sendError(request, 400, "Invalid name");
    return;
  }
  sendBleEnqueueResult(request, g_bleRelayManager->enqueueTrainerSetup(mac, name));
}

void ApiActions::handleTrainerEnable(AsyncWebServerRequest* request) {
  if (!checkSystemReady() || !g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
  bool on = false;
  if (!getBoolParam(request, "on", on, true)) {
    return;
  }
  sendBleEnqueueResult(request, g_bleRelayManager->enqueueTrainerEnable(on));
}

void ApiActions::handleTrainerForget(AsyncWebServerRequest* request) {
  if (!checkSystemReady() || !g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
  sendBleEnqueueResult(request, g_bleRelayManager->enqueueTrainerForget());
}

// enabled: NVS trn_on (next boot); mirror: this boot mirrors the trainer.
void ApiActions::handleTrainerStatus(AsyncWebServerRequest* request) {
  if (!g_bleRelayManager || !g_bleRelayManager->ready()) {
    sendError(request, 503, "BLE service not available");
    return;
  }
  static const char* const kStates[] = {"off", "waiting", "connecting", "discovering", "ready", "changed", "setup"};
  static const char* const kChecks[] = {"ok", "not_found", "link_failed", "too_large", "empty",
                                        "empty_service", "no_cccd", "missing_advertised", "store_failed"};
  BLERelayManager::TrainerStatus s;
  g_bleRelayManager->trainerStatus(s);
  const char* setup = s.setup < sizeof(kChecks) / sizeof(kChecks[0]) ? kChecks[s.setup]
                      : s.setup == BLERelayManager::kTrainerSetupRunning ? "running"
                      : s.setup == BLERelayManager::kTrainerSetupBusy    ? "busy"
                      : s.setup == BLERelayManager::kTrainerSetupRule    ? "device_rule"
                                                                         : "idle";
  const char* state = s.state < sizeof(kStates) / sizeof(kStates[0]) ? kStates[s.state] : "unknown";
  char json[224];
  snprintf(json, sizeof(json),
           "{\"enabled\":%s,\"mirror\":%s,\"state\":\"%s\",\"app_connected\":%s,\"setup\":\"%s\","
           "\"name\":\"%s\",\"mac\":\"%s\"}",
           s.enabled ? "true" : "false", s.mirror ? "true" : "false", state,
           s.appConnected ? "true" : "false", setup, s.name, s.mac);
  sendJSON(request, 200, json);
}
#endif

void ApiActions::handleTelemetryRefresh(AsyncWebServerRequest* request) {
  if (!checkSystemReady()) {
    sendError(request, 503, "System not ready");
    return;
  }
  
#if HOMEWIND_ENABLE_WEBSOCKET
  if (!g_webSocketTelemetry || !g_webSocketTelemetry->ready()) {
    sendError(request, 503, "WebSocket not ready");
    return;
  }
  
  // Trigger immediate refresh for key UI snapshots.
  //
  // IMPORTANT (heap/fragmentation):
  // The UI may call this right after a cold page load (no browser cache),
  // when the web server is already under memory pressure from concurrent
  // HTTP asset transfers. Broadcasting *both* heavy snapshots (SENSORS+FANS)
  // to multiple WS clients can cause a large temporary largest-block collapse.
  //
  // Strategy:
  // - Always allow "small" frames (cheap)
  // - Only allow "heavy" snapshots when <= 1 client is connected
  //   (multi-client heavy is handled by WebSocketTelemetry's budgeted scheduler)
  g_webSocketTelemetry->markDirty(TelemetryFrameType::SYSTEM_STATUS);
  g_webSocketTelemetry->markDirty(TelemetryFrameType::FIRMWARE_VERSION);
  g_webSocketTelemetry->markDirty(TelemetryFrameType::HEART_RATE_SETTINGS);
#if HW_ENABLE_FAN_POWER_MODE
  g_webSocketTelemetry->markDirty(TelemetryFrameType::FAN_CONTROL);
#endif
#if HW_ENABLE_TRAINER_MIRROR
  g_webSocketTelemetry->markDirty(TelemetryFrameType::TRAINER_STATUS);
#endif

  // If the UI provides its WS client_id (sent via a small WS control frame),
  // unicast heavy snapshots to that specific client even in multi-client scenarios.
  int clientIdParam = 0;
  bool hasClientId = getIntParam(request, "client_id", clientIdParam, false);
  if (hasClientId && clientIdParam > 0) {
    const uint32_t clientId = static_cast<uint32_t>(clientIdParam);
    g_webSocketTelemetry->requestSnapshotsForClient(clientId);
  } else {
    g_webSocketTelemetry->markDirty(TelemetryFrameType::BIKE_METRICS);
#if HW_ENABLE_RIDE_CONTROL
    g_webSocketTelemetry->markDirty(TelemetryFrameType::RIDE_CONTROL);
#endif
    const uint8_t clients = g_webSocketTelemetry->getClientCount();
    if (clients <= 1) {
      g_webSocketTelemetry->markDirty(TelemetryFrameType::SENSORS_SNAPSHOT);
      g_webSocketTelemetry->markDirty(TelemetryFrameType::FANS_SNAPSHOT);
    }
  }
  
  sendSuccess(request, "OK");
#else
  sendError(request, 503, "WebSocket disabled");
#endif
}
#endif // HW_ENABLE_NVS

#else // HW_ENABLE_WEB == 0

ApiActions::ApiActions()
  : routesRegistered(false)
{
}

void ApiActions::registerRoutes(void* server) {
  (void)server;
  if (routesRegistered) {
    return;
  }
  HW_DEBUG_PRINTLN("[ApiActions] Routes registered (stub - Web server not enabled)");
  routesRegistered = true;
}

#endif // HW_ENABLE_WEB

#else // HOMEWIND_ENABLE_API_ACTIONS == 0

// Stub implementation when API Actions are disabled
#include "../core/DebugLog.h"

ApiActions::ApiActions() : routesRegistered(false) {}

void ApiActions::registerRoutes(void* server) {
  (void)server;
}

#endif // HOMEWIND_ENABLE_API_ACTIONS
