/**
 * @file Config.h
 * @brief Compile-time configuration and feature gates
 * 
 * This file contains all compile-time switches for optional subsystems.
 * All features default to OFF to ensure minimal, deterministic builds.
 */

#ifndef HOMEWIND_CONFIG_H
#define HOMEWIND_CONFIG_H

// Optional stamp written by tools/build.sh (version, build id, display flag).
// Arduino IDE builds do not have this header and keep the defaults below.
#if defined(__has_include)
#  if __has_include("homewind_build_stamp.h")
#    include "homewind_build_stamp.h"
#  endif
#endif

// ============================================================
// Development Mode (compile-time only)
// ============================================================
// HW_DEV_MODE controls WiFi backend selection:
//   1 = Development: Fixed WiFi credentials (WiFiService)
//   0 = Production: WiFi via Captive Portal (wifiMangerLite + NVS)
//
// In DEV mode: Fast boot with compile-time SSID/PASS
// In PROD mode: AP/Portal for initial setup, NVS for credentials
#ifndef HW_DEV_MODE
#define HW_DEV_MODE 0
#endif

// WiFi Backend Selection (derived from HW_DEV_MODE)
#if HW_DEV_MODE == 1
  #define HW_WIFI_BACKEND_FIXED 1
  #define HW_WIFI_BACKEND_WML   0
#else
  #define HW_WIFI_BACKEND_FIXED 0
  #define HW_WIFI_BACKEND_WML   1
#endif

// ============================================================
// Feature Gates (compile-time only, no runtime overhead)
// Boot order is FIXED - these flags only enable/disable modules
// ============================================================

// NVS / Settings Store (required for settings persistence)
// Note: Always enabled in PROD mode (WML needs NVS for credentials)
#ifndef HW_ENABLE_NVS
  #if HW_WIFI_BACKEND_WML == 1
    #define HW_ENABLE_NVS 1  // Required for wifiMangerLite
  #else
    #define HW_ENABLE_NVS 1
  #endif
#endif

// WiFi support (required for web services)
#ifndef HW_ENABLE_WIFI
#define HW_ENABLE_WIFI 1
#endif

// Web Server support (requires ESPAsyncWebServer library)
// Depends on: HW_ENABLE_WIFI
#ifndef HW_ENABLE_WEB
#define HW_ENABLE_WEB 1
#endif

// BLE Relay + Sensors (background service, starts after PH_RUNNING)
#ifndef HW_ENABLE_BLE
#define HW_ENABLE_BLE 1
#endif

// Experimental: Two-phase BLE init
// If enabled, Homewind will pre-initialize ONLY the NimBLE stack at PH_RUNNING entry,
// and later start the full BLE server (BikeSensor::begin()) after Fans.
// This is intended to reduce heap fragmentation by placing NimBLE allocations earlier.
#ifndef HW_BLE_PREINIT_NIMBLE_STACK
#define HW_BLE_PREINIT_NIMBLE_STACK 1
#endif

// Fan Controller + Fans (background service, starts after PH_RUNNING)
#ifndef HW_ENABLE_FANS
#define HW_ENABLE_FANS 1
#endif

// Fan modes Smart and Hybrid (docs/FAN_POWER_HR_CONCEPT.md). With 0 the fans
// follow the Pure HR law of 1.7.1 only (no mode selector / NVS fan_mode).
// Depends on: HW_ENABLE_FANS, HW_ENABLE_BLE, HW_ENABLE_NVS
#ifndef HW_ENABLE_FAN_POWER_MODE
#define HW_ENABLE_FAN_POWER_MODE 1
#endif
#if HW_ENABLE_FAN_POWER_MODE && !(HW_ENABLE_FANS && HW_ENABLE_BLE && HW_ENABLE_NVS)
#error "HW_ENABLE_FAN_POWER_MODE requires HW_ENABLE_FANS, HW_ENABLE_BLE and HW_ENABLE_NVS"
#endif

// Dyson fan driver (Refactoring/FAN_DRIVER_CONCEPT.md §5, DysonFanAsync). With 1
// the fan type (NVS fan_type) chooses Xiaomi or Dyson at boot and no driver
// starts until a type is set; with 0 the device is Xiaomi-only as before.
// On in release builds from 2.6.0.
#ifndef HW_ENABLE_FAN_DYSON
#define HW_ENABLE_FAN_DYSON 1
#endif
#if HW_ENABLE_FAN_DYSON && !(HW_ENABLE_FANS && HW_ENABLE_NVS)
#error "HW_ENABLE_FAN_DYSON requires HW_ENABLE_FANS and HW_ENABLE_NVS"
#endif

// Test builds only (tools/build.sh --fake-hr): feeds a 5-min HR profile into
// the fan control instead of a strap, for long simulated rides.
#ifndef HW_DEBUG_FAKE_HR
#define HW_DEBUG_FAKE_HR 0
#endif

// Test builds only (tools/build.sh --demo-ui): the Touch main screen shows fixed
// values for product photos; touch input is ignored.
#ifndef HW_DEBUG_DEMO_UI
#define HW_DEBUG_DEMO_UI 0
#endif

// Fan setup mode (Refactoring/FAN_SETUP_MODE_CONCEPT.md): POST fan/setup restarts
// into a boot path without BLE, fans, trainer mirror, OTA and WebSocket that
// serves only the setup page. Ends with a restart into normal mode.
#ifndef HW_ENABLE_FAN_SETUP
#define HW_ENABLE_FAN_SETUP 1
#endif
#if HW_ENABLE_FAN_SETUP && !(HW_ENABLE_WEB && HW_ENABLE_WIFI && HW_ENABLE_FANS && HW_ENABLE_NVS && HW_ENABLE_FAN_DYSON)
#error "HW_ENABLE_FAN_SETUP requires HW_ENABLE_WEB, HW_ENABLE_WIFI, HW_ENABLE_FANS, HW_ENABLE_NVS and HW_ENABLE_FAN_DYSON"
#endif
// Test builds only (tools/build.sh --save-stop N): Save in the fan setup mode restarts
// right after NVS write N (1 fan_type, 2 fan blob, 3 fan_names) like a power cut.
#ifndef HW_DIAG_FAN_SAVE_STOP
#define HW_DIAG_FAN_SAVE_STOP 0
#endif
// Setup mode ends without saving after this long without a request from the session.
#ifndef HW_FAN_SETUP_IDLE_MS
#define HW_FAN_SETUP_IDLE_MS 600000
#endif
// ... or when the station is not online this long after boot (no access point).
#ifndef HW_FAN_SETUP_WIFI_MS
#define HW_FAN_SETUP_WIFI_MS 60000
#endif

// BLE trainer mirror (docs/AGENT_TRAINER_MIRROR.md). From 2.0 release builds
// enable it in build_opt.h together with BBS_COMPILE_TRAINER (all translation
// units). Depends on: HW_ENABLE_BLE, HW_ENABLE_NVS
#ifndef HW_ENABLE_TRAINER_MIRROR
#define HW_ENABLE_TRAINER_MIRROR 1
#endif
#if HW_ENABLE_TRAINER_MIRROR && !(HW_ENABLE_BLE && HW_ENABLE_NVS)
#error "HW_ENABLE_TRAINER_MIRROR requires HW_ENABLE_BLE and HW_ENABLE_NVS"
#endif

// Test builds only (tools/build.sh --rc-cmd): POST /api/v1/action/ridecontrol/cmd and the
// Ride Control counters in system/info.
#ifndef HW_DEBUG_RIDE_CONTROL_CMD
#define HW_DEBUG_RIDE_CONTROL_CMD 0
#endif

// Virtual Ride Control (HomewindRideControl library)
#ifndef HW_ENABLE_RIDE_CONTROL
#define HW_ENABLE_RIDE_CONTROL 1
#endif

// Ride Control: Karoo companion channel (docs/RIDE_CONTROL_COMPANION.md). Angles in 0.1 degrees.
#define HW_RC_KAROO_PORT 47112
#ifndef HW_RC_SESSION_INTERVAL_MS
#define HW_RC_SESSION_INTERVAL_MS 2000  // least time between two accepted session calls
#endif
#ifndef HW_RC_COMPANION_LIVE_MS
#define HW_RC_COMPANION_LIVE_MS 3000    // companion connected: a valid packet within this time
#endif
#ifndef HW_RC_EVENT_DEDUPE_MS
#define HW_RC_EVENT_DEDUPE_MS 2000      // an event id received again within this time is a copy
#endif
#ifndef HW_RC_STEER_START_DECIDEG
#define HW_RC_STEER_START_DECIDEG 30    // steering starts at or above, strength 0 (default of dead_zone)
#endif
#ifndef HW_RC_STEER_FULL_DECIDEG
#define HW_RC_STEER_FULL_DECIDEG 110    // strength 1 at or above (default; kept this far above dead_zone)
#endif
#ifndef HW_RC_STEER_RELEASE_DECIDEG
#define HW_RC_STEER_RELEASE_DECIDEG 20  // an active steer ends below (kept this far below dead_zone)
#endif
#ifndef HW_RC_STEER_SMOOTH_MS
#define HW_RC_STEER_SMOOTH_MS 100       // time constant of the angle smoothing
#endif
#ifndef HW_RC_STEER_STEP_PERMILLE
#define HW_RC_STEER_STEP_PERMILLE 50    // smallest strength change sent (0.4 degrees)
#endif

// OTA Update support (optional, starts after PH_RUNNING)
#ifndef HW_ENABLE_OTA
#define HW_ENABLE_OTA 1
#endif

// Display support (requires HomeWindWSAmoled library + compatible hardware)
// Set to 1 to enable AMOLED display (HR, CSC, Fans, QR), 0 to disable (headless)
#ifndef HW_ENABLE_DISPLAY
#define HW_ENABLE_DISPLAY 1  // Default: ON (Touch board); use 0 for headless/Basic
#endif

// Firmware update GitHub URL (raw JSON file)
// Example: "https://raw.githubusercontent.com/username/repo/main/latest.json"
#ifndef HW_FIRMWARE_GITHUB_URL
//#define HW_FIRMWARE_GITHUB_URL "https://raw.githubusercontent.com/mLihs/PulseFanSync/main/firmware/latest.json"
#if HW_ENABLE_DISPLAY == 1
#define HW_FIRMWARE_GITHUB_URL "http://homewind.io/src/firmware/homewind-touch/latest.json"
#else
#define HW_FIRMWARE_GITHUB_URL "http://homewind.io/src/firmware/homewind-basic/latest.json"
#endif
#endif

// Legacy feature gate aliases (for backward compatibility)
#ifndef HOMEWIND_ENABLE_SETTINGS
#define HOMEWIND_ENABLE_SETTINGS HW_ENABLE_NVS
#endif

#ifndef HOMEWIND_ENABLE_WEBSERVER
#if HW_ENABLE_WEB == 1
#define HOMEWIND_ENABLE_WEBSERVER 1
#else
#define HOMEWIND_ENABLE_WEBSERVER 0
#endif
#endif

// WebSocket Telemetry support (uses AsyncWebSocket from ESPAsyncWebServer)
// Depends on: HW_ENABLE_WEB
#ifndef HOMEWIND_ENABLE_WEBSOCKET
#define HOMEWIND_ENABLE_WEBSOCKET 1
#endif

// WebSocket client limit (applied on server-side)
#ifndef HW_WEBSOCKET_MAX_CLIENTS
#define HW_WEBSOCKET_MAX_CLIENTS 2
#endif

// API Actions support (depends on HW_ENABLE_WEB)
#ifndef HOMEWIND_ENABLE_API_ACTIONS
#define HOMEWIND_ENABLE_API_ACTIONS HW_ENABLE_WEB
#endif

// API Settings support (depends on HW_ENABLE_WEB && HW_ENABLE_NVS)
#ifndef HOMEWIND_ENABLE_API_SETTINGS
#define HOMEWIND_ENABLE_API_SETTINGS (HW_ENABLE_WEB && HW_ENABLE_NVS)
#endif

// ============================================================
// Default Values & Timeouts
// ============================================================

// Web server port (only used if HW_ENABLE_WEB == 1)
#define HOMEWIND_WEBSERVER_PORT 80

// WebSocket port (only used if HOMEWIND_ENABLE_WEBSOCKET == 1)
#define HOMEWIND_WEBSOCKET_PORT 81

// mDNS hostname (only used if HW_ENABLE_WIFI == 1)
#define HOMEWIND_MDNS_HOSTNAME "esp32-setup"

// WiFi connection timeout (milliseconds)
// If timeout expires, falls back to degraded mode or AP mode
#ifndef HW_WIFI_TIMEOUT_MS
#define HW_WIFI_TIMEOUT_MS 20000
#endif

// WiFi AP fallback mode (enables AP mode if STA connection fails)
#ifndef HW_WIFI_AP_FALLBACK
#define HW_WIFI_AP_FALLBACK 1
#endif

// WiFi compile-time credentials (DEV mode only - HW_WIFI_BACKEND_FIXED)
// In PROD mode (HW_WIFI_BACKEND_WML), credentials come from NVS via Captive Portal
#if HW_WIFI_BACKEND_FIXED == 1
  #ifndef HW_WIFI_SSID
  #define HW_WIFI_SSID "YOUR_WIFI_SSID"
  #endif

  #ifndef HW_WIFI_PASS
  #define HW_WIFI_PASS "YOUR_WIFI_PASSWORD"
  #endif

  // WiFi AP mode credentials (fallback mode - DEV only)
  #ifndef HW_WIFI_AP_SSID
  #define HW_WIFI_AP_SSID "Homewind"
  #endif

  #ifndef HW_WIFI_AP_PASS
  #define HW_WIFI_AP_PASS "homewind123"
  #endif
#endif

// WiFi hostname (used by both backends)
#ifndef HW_WIFI_HOSTNAME
#define HW_WIFI_HOSTNAME "homewind"
#endif

// WiFi identity base name (for wifiMangerLite AP SSID + mDNS)
// AP SSID will be: "Homewind-XXXX" (with MAC suffix)
#ifndef HW_WIFI_IDENTITY_BASE
#define HW_WIFI_IDENTITY_BASE "Homewind"
#endif

// Boot phase timeout (milliseconds per phase)
// Maximum time to wait for a phase before moving to next/degraded
#define HW_BOOT_PHASE_TIMEOUT_MS 5000

// Fan discovery timeout (milliseconds)
// Timeout for Async Discovery process when adding/updating fans
#ifndef HW_FAN_DISCOVERY_TIMEOUT_MS
#define HW_FAN_DISCOVERY_TIMEOUT_MS 5000  // Changed from 3000 to 5000
#endif

// Fan smart connect timeout (milliseconds)
// Timeout for Smart Connect process on startup
#ifndef HW_FAN_SMART_CONNECT_TIMEOUT_MS
#define HW_FAN_SMART_CONNECT_TIMEOUT_MS 3000
#endif

// Fan post-connection test speed (percent, 1-100)
// Speed used during the brief on/off test after successful connection
// Default: 25% - low enough to be quiet but high enough to verify fan works
#ifndef HW_FAN_POST_CONNECT_SPEED
#define HW_FAN_POST_CONNECT_SPEED 25
#endif

// Fan maximum speed limit (percent, 1-100)
// This is a global cap applied by Homewind when computing/clamping fan speeds.
// Set < 100 to reduce noise, power draw, or avoid instability at full speed.
//
// NOTE: SmartMiFan expects speed in percent. Keep this within 1..100.
#ifndef HW_FAN_MAX_SPEED_PERCENT
#define HW_FAN_MAX_SPEED_PERCENT 95
#endif

// Fan auto-recovery (compile-time tuning)
// - unhealthy checks: how many consecutive "unhealthy" observations are required before auto-recovery triggers
// - max attempts: how many recovery discovery cycles to try automatically before requiring explicit user action
#ifndef HW_FAN_AUTO_RECOVERY_UNHEALTHY_CHECKS
#define HW_FAN_AUTO_RECOVERY_UNHEALTHY_CHECKS 5
#endif

#ifndef HW_FAN_AUTO_RECOVERY_CHECK_INTERVAL_MS
#define HW_FAN_AUTO_RECOVERY_CHECK_INTERVAL_MS 3000  // One unhealthy observation per fan per interval
#endif

#ifndef HW_FAN_AUTO_RECOVERY_MAX_ATTEMPTS
#define HW_FAN_AUTO_RECOVERY_MAX_ATTEMPTS 3
#endif

#ifndef HW_FAN_AUTO_RECOVERY_RETRY_INTERVAL_MS
#define HW_FAN_AUTO_RECOVERY_RETRY_INTERVAL_MS 15000
#endif

#ifndef HW_FAN_HANDSHAKE_TTL_S
#define HW_FAN_HANDSHAKE_TTL_S 60
#endif

// Debug logging (production builds should disable this)
#ifndef HW_ENABLE_DEBUG_LOGS
#define HW_ENABLE_DEBUG_LOGS 0
#endif

// Module-specific debug logging (only effective if HW_ENABLE_DEBUG_LOGS=1)
// Set to 0 to disable verbose logs for specific modules
#ifndef HW_DEBUG_FANHR
#define HW_DEBUG_FANHR 0  // FanHRAdapter: HR samples, speed calculations (very verbose)
#endif

// Serial debug commands (type 'h' for heap info, '?' for help)
// Disable in production to save code size
#ifndef HW_ENABLE_SERIAL_COMMANDS
#define HW_ENABLE_SERIAL_COMMANDS 0
#endif

// Heap Diagnostics Runtime Tick interval (milliseconds)
// RUNTIME_TICK logs every N milliseconds with operational status
#ifndef HW_HEAP_DIAG_TICK_INTERVAL_MS
#define HW_HEAP_DIAG_TICK_INTERVAL_MS 30000UL
#endif

// WebSocket Telemetry diagnostics (debug-only, compile-time)
// - Minimal-invasive debug to observe heap + telemetry behavior over time
// - No String usage, no dynamic allocations
// - Recommended to keep OFF in production builds
#ifndef HW_ENABLE_TELEMETRY_DIAG
#define HW_ENABLE_TELEMETRY_DIAG 0
#endif

// Summary interval for telemetry diagnostics (ms)
#ifndef HW_TELEMETRY_DIAG_SUMMARY_MS
#define HW_TELEMETRY_DIAG_SUMMARY_MS 60000UL
#endif

// Print a short frame-name list in the 60s summary (0/1)
#ifndef HW_TELEMETRY_DIAG_PRINT_FRAME_LIST
#define HW_TELEMETRY_DIAG_PRINT_FRAME_LIST 0
#endif

// ============================================================
// Build Configuration Checks
// ============================================================

// Ensure we're on ESP32
#ifndef ESP32
#error "Homewind requires ESP32 platform"
#endif

#endif // HOMEWIND_CONFIG_H

