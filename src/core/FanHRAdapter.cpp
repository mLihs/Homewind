/**
 * @file FanHRAdapter.cpp
 * @brief HR-driven fan control orchestrator implementation
 */

#include "FanHRAdapter.h"
#include "../core/DebugLog.h"
#include "../core/FanController.h"
#include "../core/HeartRateSettings.h"
#include "../core/MaintenanceMode.h"

// Module-specific debug logging (gated by HW_DEBUG_FANHR)
// These logs are very verbose (HR samples, speed calculations) and can be disabled separately
#if HW_ENABLE_DEBUG_LOGS && HW_DEBUG_FANHR
  #define FANHR_DEBUG_PRINT(x) Serial.print(x)
  #define FANHR_DEBUG_PRINTLN(x) Serial.println(x)
  #define FANHR_DEBUG_PRINTF(fmt, ...) Serial.printf(fmt, ##__VA_ARGS__)
#else
  #define FANHR_DEBUG_PRINT(x) ((void)0)
  #define FANHR_DEBUG_PRINTLN(x) ((void)0)
  #define FANHR_DEBUG_PRINTF(fmt, ...) ((void)0)
#endif

#if HW_ENABLE_FANS && HW_ENABLE_BLE

// Include SmartMiFanAsync for participation state
#include "FanBus.h"

#if HW_ENABLE_FAN_POWER_MODE
#include <BikeSensor.h>
#include "../core/FanModeSettings.h"
extern FanModeSettings* g_fanModeSettings;
#if HOMEWIND_ENABLE_WEBSOCKET
#include "../web/WebSocketTelemetry.h"
extern WebSocketTelemetry* g_webSocketTelemetry;
#endif
#endif

FanHRAdapter::FanHRAdapter()
  : _initialized(false)
  , _stopped(false)
  , _fanController(nullptr)
  , _hrSettings(nullptr)
  , _hrCount(0)
  , _hrIndex(0)
  , _hrValid(false)
  , _hrRaw(0)
  , _hrUsed(0)
  , _lastHrMs(0)
  , _lastControlMs(0)
  , _lastCommandSentMs(0)
  , _globalTargetPower(false)
  , _globalTargetSpeedPct(0)
  , _maxSpeedLatch(false)
  , _postConnectResetPending(false)
  , _powerSeq(0)
  , _speedSeq(0)
  , _pendingSpeedPct(0)
  , _lastHrValidState(true)
  , _pureEverHadHr(false)
  , _reassertPending(false)
  , _reassertSent(false)
  , _disconnectAtMs(0)
{
  clearHrBuffer();
  memset(_lastSentSpeedPct, 0, sizeof(_lastSentSpeedPct));
  memset(_lastSentPowerOn, 0, sizeof(_lastSentPowerOn));
  // Initialize all fans to ACTIVE by default (backward compatibility)
  for (uint8_t i = 0; i < MAX_FANS; i++) {
    _fanHrModes[i] = FanHrMode::ACTIVE;
  }
}

FanHRAdapter::~FanHRAdapter() {
  // No dynamic allocations to clean up
}

bool FanHRAdapter::begin(FanController* fanController, HeartRateSettings* hrSettings) {
  if (_initialized) {
    return true;
  }
  
  if (!fanController || !hrSettings) {
    HW_ERROR_PRINTLN("[FanHRAdapter] Invalid parameters");
    return false;
  }

  if (MaintenanceMode::admissionClosed()) {
    return false;
  }
  
  _fanController = fanController;
  _hrSettings = hrSettings;
  
  HW_DEBUG_PRINTLN("[FanHRAdapter] Initialized");
  _initialized = true;
  
  return true;
}

void FanHRAdapter::onHeartRateSample(uint16_t hrBpm, uint32_t nowMs) {
  if (!_initialized) {
    return;
  }
  
  // Only accept plausible HR values
  if (!isPlausibleHr(hrBpm)) {
    HW_DEBUG_PRINTF("[FanHRAdapter] Rejected implausible HR: %u bpm\n", hrBpm);
    return;
  }
  
  _hrRaw = hrBpm;
  _lastHrMs = nowMs;
  _hrValid = true;
#if HW_ENABLE_FAN_POWER_MODE
  _everHadHr = true;
#endif
  
  // Push to smoothing buffer
  pushHrSample(hrBpm);
  
  // Update smoothed HR
  _hrUsed = computeSmoothedHr();
  
  FANHR_DEBUG_PRINTF("[FanHRAdapter] HR sample: raw=%u, smoothed=%u\n", _hrRaw, _hrUsed);
}

void FanHRAdapter::onHeartRateDisconnected(uint32_t nowMs) {
  if (!_initialized) {
    return;
  }
  
  HW_DEBUG_PRINTLN("[FanHRAdapter] HR sensor disconnected");
  
  _hrValid = false;
  _hrRaw = 0;
  _hrUsed = 0;
  _lastHrMs = nowMs;
  
  // Clear smoothing buffer
  clearHrBuffer();
  
  // Global target becomes OFF
  _globalTargetPower = false;
  _globalTargetSpeedPct = 0;
  
  // Reset max speed latch so 100% will be sent again when HR reconnects
  _maxSpeedLatch = false;
}

void FanHRAdapter::onPostConnectControlComplete() {
  if (!_initialized) {
    return;
  }

  // Post-connection sequence turns fans OFF; reset tracking so HR control can
  // re-assert power/speed on the next update.
  for (uint8_t i = 0; i < MAX_FANS; i++) {
    _lastSentPowerOn[i] = false;
    _lastSentSpeedPct[i] = 0;
  }
  _maxSpeedLatch = false;
  _lastCommandSentMs = 0;
  _lastControlMs = 0; // allow immediate update
  _postConnectResetPending = true;
#if HW_ENABLE_FAN_POWER_MODE
  _switchedOn = false;
#endif

  HW_DEBUG_PRINTF("[FanHRAdapter] Post-connect control complete: reset HR tracking (t=%lums)\n",
                  (unsigned long)millis());
}

void FanHRAdapter::onFansReconnected(FanMask mask) {
  if (!_initialized) return;
  _powerUnknown |= mask;
  _sendNow = true;
}

void FanHRAdapter::clearCommandWaiters() {
  _powerSeq = 0;
  _speedSeq = 0;
}

void FanHRAdapter::onGroupDone(const EventInfo& ev) {
  if (ev.kind == CmdKind::POWER && _powerSeq != 0 && ev.seq == _powerSeq) {
    for (uint8_t i = 0; i < MAX_FANS; ++i) {
      if (ev.okMask & static_cast<FanMask>(1u << i)) {
        _lastSentPowerOn[i] = _globalTargetPower;
        if (!_globalTargetPower) _lastSentSpeedPct[i] = 0;
      }
    }
    _powerUnknown &= static_cast<FanMask>(~ev.okMask);
    _powerSeq = 0;
  }
  if (ev.kind == CmdKind::SPEED && _speedSeq != 0 && ev.seq == _speedSeq) {
    for (uint8_t i = 0; i < MAX_FANS; ++i) {
      if (ev.okMask & static_cast<FanMask>(1u << i)) {
        _lastSentSpeedPct[i] = _pendingSpeedPct;
      }
    }
    if (ev.anyOk && _pendingSpeedPct == HW_FAN_MAX_SPEED_PERCENT) {
      _maxSpeedLatch = true;
    }
    _speedSeq = 0;
  }
}

void FanHRAdapter::loop(uint32_t nowMs) {
  if (_stopped || !_initialized || !_fanController || !_fanController->ready()) {
    return;
  }

  if (_hrSettings) {
    const uint16_t lo = _hrSettings->getMin();
    const uint16_t hi = _hrSettings->getMax();
    if (lo != _rangeMin || hi != _rangeMax) {
      if (_rangeMax != 0) {
        _sendNow = true;
#if HW_ENABLE_FAN_POWER_MODE
        _blend.releaseHold();
#endif
      }
      _rangeMin = lo;
      _rangeMax = hi;
    }
  }

#if HW_ENABLE_FAN_POWER_MODE
  if (blendLoop(nowMs)) {
    return;
  }
#endif
  
  // OPTIMIZATION: If HR sensor not connected, skip expensive calculations
  // Only periodic fail-safe check: re-assert fans OFF every 5s (handles edge cases)
  if (!_hrValid) {
    // HR disconnected: skip updateGlobalTarget() entirely to save CPU
    // applyControl() handles:
    //   - Immediate turn-off on disconnect (state change)
    //   - Periodic fail-safe re-assert OFF every 5s (handles manual control, network issues, etc.)
    const uint32_t FAILSAFE_CHECK_INTERVAL_MS = 5000;  // Periodic fail-safe check interval
    static uint32_t lastFailsafeCheck = 0;
    if (nowMs - lastFailsafeCheck >= FAILSAFE_CHECK_INTERVAL_MS) {
      lastFailsafeCheck = nowMs;
      applyControl(nowMs);
    }
    return;
  }
  
  // HR valid: normal operation
  // Update global target from current HR state
  updateGlobalTarget();
  
  // Apply control (with throttling and hysteresis)
  applyControl(nowMs);
}

FanHRStatus FanHRAdapter::getStatus() const {
  FanHRStatus status = {};
  
  if (!_initialized) {
    return status;
  }
  
  status.hrValid = _hrValid;
  status.hrRaw = _hrRaw;
  status.hrUsed = _hrUsed;
  
  if (_hrSettings) {
    status.minHR = _hrSettings->getMin();
    status.maxHR = _hrSettings->getMax();
  } else {
    status.minHR = 80;  // Defaults
    status.maxHR = 160;
  }
  
  status.globalTargetPower = _globalTargetPower;
  status.globalTargetSpeedPct = _globalTargetSpeedPct;
  status.lastUpdateMs = _lastControlMs;
  status.lastHrMs = _lastHrMs;
  status.flags = 0;  // Reserved for future use
  
  return status;
}

void FanHRAdapter::setFanHrMode(size_t fanIndex, FanHrMode mode) {
  if (fanIndex >= MAX_FANS) {
    return;
  }
  
  _fanHrModes[fanIndex] = mode;
  HW_DEBUG_PRINTF("[FanHRAdapter] Set fan[%zu] HR mode: %d\n", fanIndex, static_cast<int>(mode));
}

FanHrMode FanHRAdapter::getFanHrMode(size_t fanIndex) const {
  if (fanIndex >= MAX_FANS) {
    return FanHrMode::INACTIVE;
  }
  
  return _fanHrModes[fanIndex];
}

void FanHRAdapter::clearHrBuffer() {
  _hrCount = 0;
  _hrIndex = 0;
  memset(_hrBuf, 0, sizeof(_hrBuf));
}

void FanHRAdapter::pushHrSample(uint16_t hr) {
  _hrBuf[_hrIndex] = hr;
  _hrIndex = (_hrIndex + 1) % FANHR_SMOOTH_N;
  
  if (_hrCount < FANHR_SMOOTH_N) {
    _hrCount++;
  }
}

uint16_t FanHRAdapter::computeSmoothedHr() const {
  if (_hrCount == 0) {
    return 0;
  }
  
  uint32_t sum = 0;
  for (uint8_t i = 0; i < _hrCount; i++) {
    sum += _hrBuf[i];
  }
  
  // Round to nearest integer
  return static_cast<uint16_t>((sum + _hrCount / 2) / _hrCount);
}

void FanHRAdapter::updateGlobalTarget() {
  if (!_hrSettings) {
    _globalTargetPower = false;
    _globalTargetSpeedPct = 0;
    static bool loggedNull = false;
    if (!loggedNull) {
      HW_DEBUG_PRINTLN("[FanHRAdapter] updateGlobalTarget: _hrSettings is null!");
      loggedNull = true;
    }
    return;
  }
  
  uint16_t minHR = _hrSettings->getMin();
  uint16_t maxHR = _hrSettings->getMax();
  
  // DEBUG: Log HR range values (only when they change to avoid spam)
  static uint16_t lastLoggedMin = 0;
  static uint16_t lastLoggedMax = 0;
  if (minHR != lastLoggedMin || maxHR != lastLoggedMax) {
    FANHR_DEBUG_PRINTF("[FanHRAdapter] Using HR range: minHR=%u, maxHR=%u\n", minHR, maxHR);
    lastLoggedMin = minHR;
    lastLoggedMax = maxHR;
  }
  
  if (!_hrValid || _hrUsed == 0) {
    // HR disconnected or invalid: OFF
    bool wasOff = (!_globalTargetPower && _globalTargetSpeedPct == 0);
    _globalTargetPower = false;
    _globalTargetSpeedPct = 0;
    if (!wasOff) {
      HW_DEBUG_PRINTLN("[FanHRAdapter] HR invalid/disconnected: OFF");
    }
    return;
  }
  
  // Track previous state to only log when it changes
  static uint16_t lastLoggedHrUsed = 0;
  static uint8_t lastLoggedSpeed = 255;
  static bool lastLoggedPower = false;
  
  if (_hrUsed < minHR) {
    // Below minimum: OFF
    bool powerChanged = (_globalTargetPower != false);
    bool speedChanged = (_globalTargetSpeedPct != 0);
    bool hrChanged = (_hrUsed != lastLoggedHrUsed);
    _globalTargetPower = false;
    _globalTargetSpeedPct = 0;
    if (powerChanged || speedChanged || hrChanged) {
      FANHR_DEBUG_PRINTF("[FanHRAdapter] HR %u < minHR %u: OFF\n", _hrUsed, minHR);
      lastLoggedHrUsed = _hrUsed;
      lastLoggedSpeed = 0;
      lastLoggedPower = false;
    }
  } else if (_hrUsed >= minHR && _hrUsed <= maxHR) {
    // In range: linear mapping 0..HW_FAN_MAX_SPEED_PERCENT
    // Map from [minHR, maxHR] to [0, HW_FAN_MAX_SPEED_PERCENT]
    int32_t speed = ((int32_t)(_hrUsed - minHR) * (int32_t)HW_FAN_MAX_SPEED_PERCENT) / (maxHR - minHR);
    if (speed < 0) speed = 0;
    if (speed > (int32_t)HW_FAN_MAX_SPEED_PERCENT) speed = (int32_t)HW_FAN_MAX_SPEED_PERCENT;
    // When power is ON, minimum speed should be 1% (fan hardware minimum)
    uint8_t newSpeed = static_cast<uint8_t>((speed == 0) ? 1 : speed);
    
    // Check for changes BEFORE updating values
    bool powerChanged = (_globalTargetPower != true);
    bool speedChanged = (newSpeed != lastLoggedSpeed);
    bool hrChanged = (_hrUsed != lastLoggedHrUsed);
    
    _globalTargetPower = true;
    _globalTargetSpeedPct = newSpeed;
    
    // Only log when values actually change
    if (powerChanged || speedChanged || hrChanged) {
      FANHR_DEBUG_PRINTF("[FanHRAdapter] HR %u in range [%u-%u]: speed = ((%u-%u)*%u)/(%u-%u) = %u%%\n",
                     _hrUsed, minHR, maxHR, _hrUsed, minHR, (unsigned)HW_FAN_MAX_SPEED_PERCENT, maxHR, minHR, _globalTargetSpeedPct);
      lastLoggedHrUsed = _hrUsed;
      lastLoggedSpeed = _globalTargetSpeedPct;
      lastLoggedPower = true;
    }
  } else {
    // Above maximum: HW_FAN_MAX_SPEED_PERCENT
    bool powerChanged = (_globalTargetPower != true);
    bool speedChanged = (_globalTargetSpeedPct != HW_FAN_MAX_SPEED_PERCENT);
    bool hrChanged = (_hrUsed != lastLoggedHrUsed);
    _globalTargetPower = true;
    _globalTargetSpeedPct = HW_FAN_MAX_SPEED_PERCENT;
    if (powerChanged || speedChanged || hrChanged) {
      FANHR_DEBUG_PRINTF("[FanHRAdapter] HR %u > maxHR %u: %u%%\n", _hrUsed, maxHR, (unsigned)HW_FAN_MAX_SPEED_PERCENT);
      lastLoggedHrUsed = _hrUsed;
      lastLoggedSpeed = HW_FAN_MAX_SPEED_PERCENT;
      lastLoggedPower = true;
    }
  }
}

void FanHRAdapter::applyControl(uint32_t nowMs) {
  // OPTIMIZATION: If HR disconnected, handle fail-safe immediately without expensive fan discovery
  if (!_hrValid) {
    // Only enforce fail-safe OFF when we actually lost HR (was connected before).
    // This avoids constantly shutting down fans that are used in Smart Home mode
    // when Homewind is running but no HR sensor is connected.
    if (_lastHrValidState != _hrValid) {
      _lastHrValidState = _hrValid; // now disconnected
      if (_pureEverHadHr) {
        HW_DEBUG_PRINTLN("[FanHRAdapter] HR disconnected: turning off fans (fail-safe)");
        const CmdAccept acc = FanBus::setPowerAll(false);
        if (acc.result != CmdResult::REJECTED) {
          _powerSeq = acc.seq;
          for (size_t i = 0; i < MAX_FANS; i++) {
            _lastSentSpeedPct[i] = 0;
            _lastSentPowerOn[i] = false;
          }
#if HW_ENABLE_FAN_POWER_MODE
          _switchedOn = false;
#endif
        }
        // Schedule exactly one re-assert after 10 seconds
        _reassertPending = true;
        _reassertSent = false;
        _disconnectAtMs = nowMs;
      } else {
        // HR was never connected since boot → don't touch fans
        _reassertPending = false;
        _reassertSent = false;
        _disconnectAtMs = 0;
      }
    } else if (_reassertPending && !_reassertSent) {
      if (nowMs - _disconnectAtMs >= FANHR_FAILSAFE_REASSERT_MS) {
        const CmdAccept acc = FanBus::setPowerAll(false);
        if (acc.result != CmdResult::REJECTED) {
          _powerSeq = acc.seq;
          _reassertSent = true;
          _reassertPending = false;
#if HW_ENABLE_FAN_POWER_MODE
          _switchedOn = false;
#endif
        } else {
          _disconnectAtMs = nowMs;
        }
      }
    }
    return;
  }
  
  // Update the state tracker when HR becomes valid again
  if (_lastHrValidState != _hrValid) {
    _lastHrValidState = _hrValid;
    _pureEverHadHr = true;
    _reassertPending = false;
    _reassertSent = false;
    _disconnectAtMs = 0;
  }

  sendTargets(nowMs);
}

// Command stage for the global target (all modes): 3 s tick, deadband, per-fan state.
void FanHRAdapter::sendTargets(uint32_t nowMs) {
  // Get discovered fans (expensive operation)
  // Use SmartMiFanAsync as Single Source of Truth for fan state
  const FanMask used = FanBus::used();
  if (used == 0) {
    // No fans discovered yet (SmartConnect still running or failed)
    // Don't log every cycle - only on state change
    static bool noFansLogged = false;
    if (!noFansLogged) {
      HW_DEBUG_PRINTLN("[FanHRAdapter] No discovered fans - waiting for SmartConnect");
      noFansLogged = true;
    }
    return;
  }
  
  // Log once when fans become available
  static bool fansReadyLogged = false;
  if (!fansReadyLogged) {
    HW_DEBUG_PRINTF("[FanHRAdapter] SmartConnect ready - fans mask=0x%02X\n", used);
    fansReadyLogged = true;
  }
  
  // Throttle: only update if interval elapsed
  if (!_sendNow && nowMs - _lastControlMs < FANHR_UPDATE_INTERVAL_MS) {
    return;
  }
  
  _sendNow = false;
  _lastControlMs = nowMs;
  
  // Priority 2: Apply HR control to ACTIVE fans using orchestrated functions
  // SmartMiFanAsync holds the authoritative fan states (ACTIVE/INACTIVE/ERROR)
  // No need to sync - states are already set via setFanControlState() or NVS sync
  
  // Check if any ACTIVE fan needs update (hysteresis check)
  bool needsPowerUpdate = false;
  bool needsSpeedUpdate = false;
  uint8_t targetSpeed = (_globalTargetSpeedPct == 0) ? 1 : _globalTargetSpeedPct;
  
  // Track fan states for debug output
  struct FanState {
    uint8_t index;
    uint8_t lastSpeed;
    int16_t diff;
    uint8_t deadband;
  } fanStates[MAX_FANS];
  uint8_t activeFanCount = 0;
  
  for (uint8_t i = 0; i < MAX_FANS; i++) {
    if ((used & static_cast<FanMask>(1u << i)) == 0) continue;
    if (!_fanController->isFanActiveForHr(i)) {
      // Reset tracking for non-ACTIVE fans so they get power ON when re-activated
      // This ensures that when a fan switches from INACTIVE back to ACTIVE,
      // the HR adapter will see _lastSentPowerOn[i] == false and send power ON
      _lastSentPowerOn[i] = false;
      _lastSentSpeedPct[i] = 0;
      continue;  // Skip INACTIVE and ERROR fans
    }
    
    if (!_globalTargetPower) {
      // Target is OFF: needs power OFF
      if (_lastSentPowerOn[i] || (_powerUnknown & static_cast<FanMask>(1u << i))) {
        needsPowerUpdate = true;
      }
    } else {
      // Target is ON: check power and speed hysteresis
      if (!_lastSentPowerOn[i]) {
        needsPowerUpdate = true;
      }
      
      // Check hysteresis per fan
      int16_t speedDiff = static_cast<int16_t>(_globalTargetSpeedPct) - static_cast<int16_t>(_lastSentSpeedPct[i]);
      if (speedDiff < 0) speedDiff = -speedDiff;  // abs
      
      // Special case: if target is very low (0-3%), use smaller deadband (1%)
      uint8_t deadband = (_globalTargetSpeedPct <= 3 || _lastSentSpeedPct[i] <= 3) ? 1 : SPEED_DEADBAND_PERCENT;
      
      // Store fan state for debug output
      if (activeFanCount < MAX_FANS) {
        fanStates[activeFanCount].index = static_cast<uint8_t>(i);
        fanStates[activeFanCount].lastSpeed = _lastSentSpeedPct[i];
        fanStates[activeFanCount].diff = speedDiff;
        fanStates[activeFanCount].deadband = deadband;
        activeFanCount++;
      }
      
      if (speedDiff >= deadband) {
        needsSpeedUpdate = true;
        FANHR_DEBUG_PRINTF("[FanHRAdapter] Fan[%zu] needs speed update: target=%u%%, last=%u%%, diff=%d >= deadband=%u\n",
                       i, _globalTargetSpeedPct, _lastSentSpeedPct[i], speedDiff, deadband);
      }
    }
  }
  
  // Apply Power Update using orchestrated function
  if (needsPowerUpdate) {
    if (_postConnectResetPending && _globalTargetPower) {
      HW_DEBUG_PRINTF("[FanHRAdapter] HR reassert after post-connect: power ON (t=%lums, target=%u%%)\n",
                      (unsigned long)nowMs,
                      _globalTargetSpeedPct);
    }
    FANHR_DEBUG_PRINTF("[FanHRAdapter] Calling setPowerAll(%s)\n", _globalTargetPower ? "ON" : "OFF");
    const CmdAccept acc = FanBus::setPowerAll(_globalTargetPower);
    if (acc.result != CmdResult::REJECTED) {
      _powerSeq = acc.seq;
#if HW_ENABLE_FAN_POWER_MODE
      _switchedOn = _globalTargetPower;
#endif
    }
  }
  
  // Apply Speed Update using orchestrated function (with rate limiting)
  if (_globalTargetPower && needsSpeedUpdate) {
    // Debug counters to verify "max HR → max speed sent once"
    // These are only used for logging/diagnostics.
    static uint32_t s_maxSpeedSendCount = 0;
    static uint32_t s_maxSpeedSkipCount = 0;

    // MAX SPEED LATCH: Prevent repeated max-speed commands that can cause timeouts
    // When HR > maxHR, HW_FAN_MAX_SPEED_PERCENT is sent ONCE and latched until HR drops below maxHR
    // This prevents the timeout→ERROR→recovery→timeout loop at max speed
    if (targetSpeed == HW_FAN_MAX_SPEED_PERCENT && _maxSpeedLatch) {
      // Already at max and successfully sent - don't send again
      s_maxSpeedSkipCount++;
      HW_DEBUG_PRINTF("[FanHRAdapter] Max speed latched: SKIP #%lu (t=%lums, target=%u%%, HR=%u, smoothed=%u)\n",
                      (unsigned long)s_maxSpeedSkipCount,
                      (unsigned long)nowMs,
                      (unsigned)HW_FAN_MAX_SPEED_PERCENT,
                      (unsigned)_hrRaw,
                      (unsigned)_hrUsed);
      return;
    }
    
    // Reset latch when speed drops below max
    if (targetSpeed < HW_FAN_MAX_SPEED_PERCENT && _maxSpeedLatch) {
      _maxSpeedLatch = false;
      HW_DEBUG_PRINTF("[FanHRAdapter] Max speed latch released (speed < %u%%)\n", (unsigned)HW_FAN_MAX_SPEED_PERCENT);
    }
    
    if (FanBus::commandPending(CmdKind::POWER) || _powerSeq != 0) {
      return;
    }

    FANHR_DEBUG_PRINTF("[FanHRAdapter] Calling setSpeedAll(%u%%)\n", targetSpeed);
    const CmdAccept acc = FanBus::setSpeedAll(targetSpeed);
    if (acc.result != CmdResult::REJECTED) {
      _speedSeq = acc.seq;
      _pendingSpeedPct = targetSpeed;
      _lastCommandSentMs = nowMs;
      if (_postConnectResetPending) {
        _postConnectResetPending = false;
      }
      if (targetSpeed == HW_FAN_MAX_SPEED_PERCENT) {
        s_maxSpeedSendCount++;
      }
    } else {
      FANHR_DEBUG_PRINTF("[FanHRAdapter] Speed command rejected: %u%%\n", targetSpeed);
    }
  } else if (_globalTargetPower && !needsSpeedUpdate && activeFanCount > 0) {
    // Display fan states when speed is suppressed (only if we have active fans)
    FANHR_DEBUG_PRINTF("[FanHRAdapter] Speed suppressed (hysteresis): target=%u%%, fans[%u]: ", 
                   _globalTargetSpeedPct, activeFanCount);
    for (uint8_t j = 0; j < activeFanCount; j++) {
      if (j > 0) {
        FANHR_DEBUG_PRINT(", ");
      }
      int16_t actualDiff = static_cast<int16_t>(_globalTargetSpeedPct) - static_cast<int16_t>(fanStates[j].lastSpeed);
      FANHR_DEBUG_PRINTF("Fan[%u]=%u%%(diff=%d,db=%u)", 
                     fanStates[j].index, 
                     fanStates[j].lastSpeed,
                     actualDiff,
                     fanStates[j].deadband);
    }
    FANHR_DEBUG_PRINTF("\n");
  }
}

bool FanHRAdapter::isPlausibleHr(uint16_t hr) const {
  return (hr >= HR_PLAUSIBLE_MIN && hr <= HR_PLAUSIBLE_MAX);
}

#if HW_ENABLE_FAN_POWER_MODE

void FanHRAdapter::onPowerSample(int32_t watts, uint32_t sampleMs) {
  if (!_initialized || watts < 0 || watts > hw::kFanMaxPlausibleW) {
    return;
  }
  const uint16_t ftp = g_fanModeSettings ? g_fanModeSettings->ftpW() : hw::kFanFtpDefaultW;
  _blend.onPowerSample(sampleMs, watts, ftp);
  _powerSampleMs = sampleMs;
  _powerSampleValid = true;
}

void FanHRAdapter::onCadenceSample(uint16_t rpm, uint32_t sampleMs) {
  if (!_initialized) {
    return;
  }
  _blend.onCadence(sampleMs, rpm);
}

bool FanHRAdapter::powerOffAll() {
  const CmdAccept acc = FanBus::setPowerAll(false);
  if (acc.result == CmdResult::REJECTED) {
    return false;
  }
  _powerSeq = acc.seq;
  _switchedOn = false;
  for (uint8_t i = 0; i < MAX_FANS; i++) {
    _lastSentSpeedPct[i] = 0;
    _lastSentPowerOn[i] = false;
  }
  return true;
}

// Runs every loop in all modes (FanBlend state and power state stay current);
// returns false in Pure so the 1.7.1 path runs unchanged.
bool FanHRAdapter::blendLoop(uint32_t nowMs) {
  const hw::FanMode mode = g_fanModeSettings ? g_fanModeSettings->mode() : hw::FanMode::Pure;
  if (mode != _fanMode) {
    if (mode != hw::FanMode::Pure) {
      bool on = false;
      uint8_t pct = 0;
      lastSent(on, pct);
      _blend.seed(on, pct, HW_FAN_MAX_SPEED_PERCENT);
    } else {
      // Pure's fail-safe tracking was idle in Smart/Hybrid: take over the current HR state
      // so Pure neither misses a later HR loss nor repeats an OFF already sent.
      _lastHrValidState = _hrValid;
      _pureEverHadHr = _everHadHr;
      _reassertPending = false;
      _reassertSent = false;
      if (!_hrValid && _switchedOn) {
        // Pure has no target without HR; fans switched on by Hybrid on power must not keep running.
        powerOffAll();
      }
    }
    HW_DEBUG_PRINTF("[FanHRAdapter] Fan mode %u -> %u\n", static_cast<unsigned>(_fanMode),
                    static_cast<unsigned>(mode));
    _fanMode = mode;
  }

  if (_powerSampleValid &&
      static_cast<int32_t>(nowMs - _powerSampleMs) > static_cast<int32_t>(hw::kBikeStaleMs)) {
    _powerSampleValid = false;
  }
  hw::FanBlendInput in;
  in.mode = mode;
  in.ftpW = g_fanModeSettings ? g_fanModeSettings->ftpW() : hw::kFanFtpDefaultW;
  in.minHr = _hrSettings ? _hrSettings->getMin() : 80;
  in.maxHr = _hrSettings ? _hrSettings->getMax() : 160;
  in.maxPct = HW_FAN_MAX_SPEED_PERCENT;
  in.cooldown = g_fanModeSettings ? g_fanModeSettings->cooldown() : 0;
  in.hrValid = _hrValid && _hrUsed > 0;
  in.hrUsed = _hrUsed;
  if (mode == hw::FanMode::Hybrid) {
    BikeSensor::SensorInfo info;
    in.powerConfigured = BikeSensor::info(BikeSensor::SensorType::POWER, info) &&
                         info.state != BikeSensor::SlotState::EMPTY;
#if HW_ENABLE_TRAINER_MIRROR
    BikeSensor::TrainerInfo trainer;
    BikeSensor::trainerInfo(trainer);
    in.powerConfigured = in.powerConfigured || trainer.mirror;
#endif
  }
  in.powerFresh = _powerSampleValid;
  _blendOut = _blend.update(nowMs, in);
  // After update(): a mode change is reported at once, with its effective mode.
  reportStatus(nowMs);
  if (mode == hw::FanMode::Pure) {
    return false;
  }

  if (_blendOut.failsafe) {
    _globalTargetPower = false;
    _globalTargetSpeedPct = 0;
    if (_blendOut.failsafeEntered) {
      _blendReassertPending = false;
      // HR lost, no Hybrid presence. OFF also without HR since boot if Homewind switched the fans on.
      if (_everHadHr || _switchedOn) {
        HW_DEBUG_PRINTLN("[FanHRAdapter] Fail-safe: turning off fans");
        powerOffAll();
        _blendReassertPending = true;
        _blendFailsafeMs = nowMs;
      }
    } else if (_blendReassertPending && nowMs - _blendFailsafeMs >= FANHR_FAILSAFE_REASSERT_MS) {
      if (powerOffAll()) {
        _blendReassertPending = false;
      } else {
        _blendFailsafeMs = nowMs;
      }
    }
    return true;
  }

  _blendReassertPending = false;
  _globalTargetPower = _blendOut.on;
  _globalTargetSpeedPct = _blendOut.on ? _blendOut.pct : 0;
  sendTargets(nowMs);
  return true;
}

void FanHRAdapter::lastSent(bool& on, uint8_t& pct) const {
  on = false;
  pct = 0;
  for (uint8_t i = 0; i < MAX_FANS; i++) {
    if (!_lastSentPowerOn[i]) continue;
    on = true;
    if (_lastSentSpeedPct[i] > pct) pct = _lastSentSpeedPct[i];
  }
}

hw::FanControlStatus FanHRAdapter::currentStatus() const {
  hw::FanControlStatus s;
  s.mode = g_fanModeSettings ? g_fanModeSettings->mode() : hw::FanMode::Pure;
  s.effective = _blendOut.effective;
  s.reason = _blendOut.reason;
  lastSent(s.targetOn, s.targetPct);
  // Pure has no output shaping: the target follows HR or is the fail-safe.
  if (_fanMode == hw::FanMode::Pure) {
    s.dominant = _blendOut.failsafe ? hw::FanDominant::Failsafe : hw::FanDominant::Hr;
  } else {
    s.dominant = _blendOut.dominant;
  }
  s.power = _blendOut.power;
  s.ftpW = g_fanModeSettings ? g_fanModeSettings->ftpW() : hw::kFanFtpDefaultW;
  s.cooldown = g_fanModeSettings ? g_fanModeSettings->cooldown() : 0;
  return s;
}

// FAN_CONTROL: on change, at most once per 3 s; a setting change at once.
// The frame encodes _reported, so a client sees exactly the compared status.
void FanHRAdapter::reportStatus(uint32_t nowMs) {
#if HOMEWIND_ENABLE_WEBSOCKET
  if (!g_webSocketTelemetry) {
    return;
  }
  const hw::FanControlStatus s = currentStatus();
  if (_reportedValid) {
    if (s == _reported) {
      return;
    }
    const bool settingChanged =
        s.mode != _reported.mode || s.ftpW != _reported.ftpW || s.cooldown != _reported.cooldown;
    if (!settingChanged && nowMs - _reportedMs < FANHR_UPDATE_INTERVAL_MS) {
      return;
    }
  }
  _reported = s;
  _reportedMs = nowMs;
  _reportedValid = true;
  g_webSocketTelemetry->markDirty(TelemetryFrameType::FAN_CONTROL);
#else
  (void)nowMs;
#endif
}

#endif // HW_ENABLE_FAN_POWER_MODE

#endif // HW_ENABLE_FANS && HW_ENABLE_BLE
