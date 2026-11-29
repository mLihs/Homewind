/**
 * @file FanHRAdapter.h
 * @brief HR-driven fan control orchestrator
 * 
 * Implements proportional fan control from BLE Heart Rate with:
 * - HR smoothing (moving average)
 * - Speed hysteresis (minimum change threshold)
 * - Per-fan inclusion state (ACTIVE/INACTIVE/ERROR)
 * - Deterministic priority order
 * - Status API for future display integration
 */

#ifndef HOMEWIND_FAN_HR_ADAPTER_H
#define HOMEWIND_FAN_HR_ADAPTER_H

#include "../app/Config.h"

#if HW_ENABLE_FANS && HW_ENABLE_BLE

#include <Arduino.h>
#include "FanBus.h"
#if HW_ENABLE_FAN_POWER_MODE
#include "FanBlend.h"
#include "FanControlFrame.h"
#endif

// Forward declarations
class FanController;
class HeartRateSettings;

// Compile-time constants
#define FANHR_SMOOTH_N 5              // Ring buffer size for HR smoothing
#define SPEED_DEADBAND_PERCENT 3       // Minimum speed change to trigger update (%)
#define FANHR_UPDATE_INTERVAL_MS 3000  // Default throttle interval (ms)
#define FANHR_FAILSAFE_REASSERT_MS 10000  // One fail-safe OFF re-assert after this delay (ms)
#define HR_PLAUSIBLE_MIN 30            // Minimum plausible HR (bpm)
#define HR_PLAUSIBLE_MAX 250           // Maximum plausible HR (bpm)

/**
 * @enum FanHrMode
 * @brief Per-fan HR control inclusion state
 */
enum class FanHrMode {
  ACTIVE = 0,   // Included in HR-based control
  INACTIVE = 1, // Excluded from HR control
  ERROR = 2     // Excluded from HR control (treated like INACTIVE)
};

/**
 * @struct FanHRStatus
 * @brief Immutable status snapshot for UI/WS/Display
 */
struct FanHRStatus {
  bool hrValid;              // HR sensor connected and valid
  uint16_t hrRaw;            // Last raw HR sample (bpm)
  uint16_t hrUsed;           // Smoothed HR used for control (bpm)
  uint16_t minHR;            // Current minHR setting
  uint16_t maxHR;            // Current maxHR setting
  bool globalTargetPower;     // Global target power state (ON/OFF)
  uint8_t globalTargetSpeedPct; // Global target speed (0-HW_FAN_MAX_SPEED_PERCENT)
  uint32_t lastUpdateMs;     // Last control update timestamp
  uint32_t lastHrMs;         // Last HR sample timestamp
  uint8_t flags;             // Status flags bitfield
};

/**
 * @class FanHRAdapter
 * @brief HR-driven fan control orchestrator
 * 
 * Handles all HR-to-fan control logic with smoothing, hysteresis,
 * and per-fan exclusion. Designed to be a minimal orchestration layer
 * that doesn't duplicate existing fan control primitives.
 */
class FanHRAdapter {
public:
  FanHRAdapter();
  ~FanHRAdapter();
  
  /**
   * Initialize adapter
   * @param fanController Fan controller instance
   * @param hrSettings Heart rate settings instance
   * @return true on success
   */
  bool begin(FanController* fanController, HeartRateSettings* hrSettings);
  
  /**
   * Check if adapter is initialized
   * @return true if initialized
   */
  bool ready() const { return _initialized; }

  /**
   * Notify adapter that post-connection control sequence completed.
   * This sequence powers fans ON → sets speed → powers OFF.
   * Reset tracking so HR-driven control resumes immediately.
   */
  void onPostConnectControlComplete();
  /** Fans that came back (recovery): their power state is unknown, re-send the target once. */
  void onFansReconnected(FanMask mask);
  void onGroupDone(const EventInfo& ev);
  void clearCommandWaiters();
  
  /**
   * HR input event: new sample received
   * @param hrBpm Heart rate in bpm
   * @param nowMs Current timestamp (millis())
   */
  void onHeartRateSample(uint16_t hrBpm, uint32_t nowMs);
  
  /**
   * HR input event: sensor disconnected
   * @param nowMs Current timestamp (millis())
   */
  void onHeartRateDisconnected(uint32_t nowMs);

#if HW_ENABLE_FAN_POWER_MODE
  /**
   * Power/cadence input (loop task): once per new packet, equal values included.
   * @param sampleMs packet time (millis() - ageMs)
   */
  void onPowerSample(int32_t watts, uint32_t sampleMs);
  void onCadenceSample(uint16_t rpm, uint32_t sampleMs);

  /** Loop task: the FAN_CONTROL status last marked for sending; false before the first. */
  bool fanControlStatus(hw::FanControlStatus& out) const {
    out = _reported;
    return _reportedValid;
  }
  /** Loop task: the live FAN_CONTROL status (display) */
  hw::FanControlStatus currentStatus() const;
#endif
  
  /**
   * Main control loop (call from App::loop())
   * @param nowMs Current timestamp (millis())
   */
  void loop(uint32_t nowMs);

  /**
   * Maintenance stop (one-way until reboot): loop() returns immediately and
   * issues no SmartMiFan commands afterwards.
   */
  void stop() { _stopped = true; }
  
  /**
   * Get current status snapshot (for UI/WS/Display)
   * @return Immutable status struct
   */
  FanHRStatus getStatus() const;
  
  /**
   * Set per-fan HR control mode (runtime only, not persisted)
   * @param fanIndex Fan index (0-based)
   * @param mode ACTIVE/INACTIVE/ERROR
   */
  void setFanHrMode(size_t fanIndex, FanHrMode mode);
  
  /**
   * Get per-fan HR control mode
   * @param fanIndex Fan index (0-based)
   * @return Current mode
   */
  FanHrMode getFanHrMode(size_t fanIndex) const;

private:
  bool _initialized;
  bool _stopped;
  FanController* _fanController;
  HeartRateSettings* _hrSettings;
  
  // HR smoothing state
  uint16_t _hrBuf[FANHR_SMOOTH_N];
  uint8_t _hrCount;        // Number of valid samples in buffer
  uint8_t _hrIndex;        // Next write index (ring buffer)
  bool _hrValid;            // HR sensor connected and valid
  uint16_t _hrRaw;          // Last raw HR sample
  uint16_t _hrUsed;         // Smoothed HR used for control
  uint32_t _lastHrMs;       // Last HR sample timestamp
  
  // Control state
  uint32_t _lastControlMs;  // Last control update timestamp
  uint32_t _lastCommandSentMs; // Last time a command was actually sent (for rate limiting)
  bool _globalTargetPower;  // Global target power state
  uint8_t _globalTargetSpeedPct; // Global target speed
  bool _postConnectResetPending; // Set when post-connect sequence resets tracking
  // HR range of the last loop; a change (touch plus/minus, web UI) is sent at once
  uint16_t _rangeMin = 0;
  uint16_t _rangeMax = 0;
  bool _sendNow = false;
  
  // Per-fan runtime state (indexed by fan index)
  static const uint8_t MAX_FANS = 4;
  static_assert(MAX_FANS == SMARTMIFAN_MAX_FANS, "FanHRAdapter slots must match the library");
  uint8_t _lastSentSpeedPct[MAX_FANS];  // Last sent speed per fan
  bool _lastSentPowerOn[MAX_FANS];       // Last sent power state per fan
  FanMask _powerUnknown = 0;             // Fans whose real power state is unknown (also sent OFF)
  FanHrMode _fanHrModes[MAX_FANS];      // Per-fan HR mode
  
  // Max speed latch: prevents repeated max-speed commands that can cause timeouts
  // Set to true when HW_FAN_MAX_SPEED_PERCENT is successfully sent,
  // reset when speed drops below HW_FAN_MAX_SPEED_PERCENT
  bool _maxSpeedLatch;
  uint8_t _powerSeq;
  uint8_t _speedSeq;
  uint8_t _pendingSpeedPct;

  // Pure fail-safe state (applyControl)
  bool _lastHrValidState;
  bool _pureEverHadHr;
  bool _reassertPending;
  bool _reassertSent;
  uint32_t _disconnectAtMs;

#if HW_ENABLE_FAN_POWER_MODE
  // Smart/Hybrid (docs/FAN_POWER_HR_CONCEPT.md); Pure keeps the path above.
  hw::FanBlend _blend;
  hw::FanBlendOutput _blendOut;
  hw::FanMode _fanMode = hw::FanMode::Pure;
  uint32_t _powerSampleMs = 0;
  bool _powerSampleValid = false;
  bool _everHadHr = false;        // an HR sample was accepted since boot
  bool _switchedOn = false;       // last power command accepted from here was ON
  bool _blendReassertPending = false;
  uint32_t _blendFailsafeMs = 0;
  hw::FanControlStatus _reported;  // last status marked for FAN_CONTROL
  uint32_t _reportedMs = 0;
  bool _reportedValid = false;
#endif
  
  // Internal methods
  void clearHrBuffer();
  void pushHrSample(uint16_t hr);
  uint16_t computeSmoothedHr() const;
  void updateGlobalTarget();
  void applyControl(uint32_t nowMs);
  void sendTargets(uint32_t nowMs);
  bool isPlausibleHr(uint16_t hr) const;
#if HW_ENABLE_FAN_POWER_MODE
  bool blendLoop(uint32_t nowMs);  // true: Smart/Hybrid handled this loop
  bool powerOffAll();  // false if the library rejected the command
  void lastSent(bool& on, uint8_t& pct) const;  // over fans with power ON acknowledged
  void reportStatus(uint32_t nowMs);
#endif
};

#endif // HW_ENABLE_FANS && HW_ENABLE_BLE

#endif // HOMEWIND_FAN_HR_ADAPTER_H
