/**
 * @file FanController.h
 * @brief Fan controller on SmartMiFan 2.0 (slot index = NVS place)
 */

#ifndef HOMEWIND_FAN_CONTROLLER_H
#define HOMEWIND_FAN_CONTROLLER_H

#include <Arduino.h>
#include <atomic>
#include <strings.h>
#include "../app/Config.h"

#if HW_ENABLE_FANS

#include <Preferences.h>
#include "FanBus.h"
#include "FanNamesBlob.h"
#if HW_ENABLE_FAN_DYSON
#include "DysonFanBlob.h"
#endif

#if defined(ARDUINO_ARCH_ESP32)
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#endif

#if HOMEWIND_ENABLE_WEBSOCKET
class WebSocketTelemetry;
#endif

/** Xiaomi: token = 32-hex token, model = miIO model. Dyson: token = serial,
 *  model = product type; the credential stays in the fans_dys blob. */
struct FanConfig {
  char token[33];
  IPAddress ip;
  char model[24];
  bool enabled;
  bool used;

  FanConfig() : ip(0, 0, 0, 0), enabled(true), used(false) {
    token[0] = '\0';
    model[0] = '\0';
  }

  void setToken(const char* t) {
    if (t) {
      strncpy(token, t, sizeof(token) - 1);
      token[sizeof(token) - 1] = '\0';
    } else {
      token[0] = '\0';
    }
  }

  void setToken(const String& t) { setToken(t.c_str()); }

  bool tokenEquals(const char* other) const {
    if (!other) return token[0] == '\0';
    return strcasecmp(token, other) == 0;
  }

  bool tokenEquals(const String& other) const { return tokenEquals(other.c_str()); }

  void clear() {
    token[0] = '\0';
    model[0] = '\0';
    ip = IPAddress(0, 0, 0, 0);
    enabled = true;
    used = false;
  }
};

class FanHRAdapter;

class FanController {
  friend class FanHRAdapter;

public:
  static const uint8_t MAX_FANS = 4;
  static_assert(MAX_FANS == SMARTMIFAN_MAX_FANS, "FanController slots must match the library");

  FanController();
  ~FanController();

#if HOMEWIND_ENABLE_WEBSOCKET
  bool begin(WebSocketTelemetry* telemetry = nullptr);
#else
  bool begin();
#endif

  void loop();
  bool ready() const { return initialized; }
  /** None until a type is chosen (only possible with HW_ENABLE_FAN_DYSON). */
  FanDriverType fanType() const { return _type; }
  bool fanTypeResolved() const { return _typeResolved; }
#if HW_ENABLE_FAN_DYSON
  /** Writes NVS fan_type once while the type is None; takes effect after a reboot. */
  bool setFanType(FanDriverType type);
  bool fanTypePending() const { return _typePending; }
  /** Fan Reset: erases both fan blobs, then stores newType (hw::kFanType*) or erases
   *  fan_type for kFanTypeNone (loop task, maintenance ACKED). */
  static bool eraseFanStorage(uint8_t newType);
#endif
  /** Stored fan as the fan setup mode sees it; secret is the Xiaomi token or the Dyson credential. */
  struct StoredFan {
    bool used;
    bool enabled;
    char secret[96];
    char ip[16];      // empty when unknown
    char model[24];   // Xiaomi
    char serial[24];  // Dyson
    char product[8];  // Dyson
    char name[33];    // from fan_names, empty when unknown
    char did[24];     // Xiaomi device id from fan_names
  };
  /** Reads fan_type, the matching blob and fan_names without a driver and without writing
   *  (no migration). Fills out[MAX_FANS] and returns the type (hw::kFanType*). */
  static uint8_t readStoredFans(StoredFan* out);
#if HW_ENABLE_FAN_SETUP
  /** Fan setup Save (loop task, no driver running): fan_type if not set yet, then the blob of
   *  `type` (fans[MAX_FANS], unused entries free their slot), then fan_names. */
  static bool writeSetupFans(uint8_t type, const StoredFan* fans);
#endif
  void stopForMaintenance();      // non-blocking, one-way until reboot
  void discardQueue();            // maintenance ACK/FAILED
  bool isStoppedForMaintenance() const { return _maintenanceStopped; }

  bool addFan(const String& token);
#if HW_ENABLE_FAN_DYSON
  enum class DysonAddResult : uint8_t { Ok, Invalid, Exists, Full, Busy };
  /** Queues a Dyson fan; the credential goes to NVS and the library only. */
  DysonAddResult addDysonFan(const char* serial, const char* productType, const char* credential,
                             const char* ip);
  /** Queues a new IP for a stored Dyson (credential kept) and reconnects it. */
  bool updateDysonIp(const String& serial, const char* ip);
  /** Queues a new credential for a stored Dyson (NVS and library) and reconnects it. */
  bool updateDysonCred(const String& serial, const char* credential);
#endif
  bool removeFan(const String& token);
  bool removeFanFast(const String& token);
  bool updateFanToken(const String& oldToken, const String& newToken);
  bool setFanControlState(const String& token, bool active);

  uint8_t getFanCount() const { return _fanCount; }
  uint8_t getConnectedFanCount() const;
  bool isUsed(uint8_t index) const { return index < MAX_FANS && _fans[index].used; }
  bool getFanConfig(uint8_t index, FanConfig& config) const;
  bool getFanConfigByToken(const String& token, FanConfig& config) const;
  /** Name from fan_names (Mi Home / Dyson app, else model) while slot index holds that fan, else "". */
  const char* fanName(uint8_t index) const;
  /** Used library slots as neutral views (no SmartMiFanInfo leak). */
  size_t getDiscoveredFans(FanSlotView* fans, size_t cap) const;

  void markTelemetryDirty();
  uint8_t getFanRecoveryUiState(uint8_t index) const;
  uint8_t getPostConnectSpeed() const { return _postConnectSpeed; }
  bool isFanActiveForHr(uint8_t index) const;
  bool setPostConnectSpeed(uint8_t speed, bool persist = true);
  bool isPostConnectDone() const;
  uint32_t getHandshakeTtlS() const { return _handshakeTtlS; }
  bool setHandshakeTtlS(uint32_t seconds, bool persist = true);

  bool enqueueSetSpeed(uint8_t index, uint8_t pct);
  bool enqueueSetPower(uint8_t index, bool on);

private:
  static constexpr unsigned long FAN_AUTO_RECOVERY_RETRY_INTERVAL_MS = HW_FAN_AUTO_RECOVERY_RETRY_INTERVAL_MS;
  static constexpr const char* NVS_NAMESPACE = "homewind";
  static constexpr const char* NVS_KEY_DATA = "fans_data";
  static constexpr const char* NVS_KEY_TYPE = "fan_type";
  static constexpr const char* NVS_KEY_NAMES = "fan_names";
#if HW_ENABLE_FAN_DYSON
  static constexpr const char* NVS_KEY_DYSON = "fans_dys";
  static_assert(MAX_FANS == hw::kDysonNvsSlots, "fans_dys slots must match FanController");
#endif

  #pragma pack(push, 1)
  struct NVSFanEntry {
    char token[33];
    uint8_t ip[4];
    char model[24];
    uint8_t enabled;
    uint8_t used;
  };

  struct NVSFanData {
    uint8_t version;
    uint8_t fanCount;
    uint8_t postConnectSpeed;
    uint8_t handshakeTtlS;
    NVSFanEntry fans[MAX_FANS];
    uint16_t crc16;
  };
  #pragma pack(pop)

  static_assert(sizeof(NVSFanEntry) == 63, "NVSFanEntry size mismatch");
  static_assert(sizeof(NVSFanData) == 258, "NVSFanData size mismatch");
  static constexpr uint8_t NVS_DATA_VERSION = 3;

  enum class FanReqType : uint8_t {
    SET_ENABLED,
    SET_SPEED,
    SET_POWER,
    REMOVE_CLEANUP,
    ADD_SLOT,
    UPDATE_SLOT,
    SMART_CONNECT,
#if HW_ENABLE_FAN_DYSON
    ADD_DYSON,
    SET_DYSON_IP,     // token: the new IP as text
    SET_DYSON_CRED,   // the credential waits in _dysonAdd
#endif
  };
  struct FanReq {
    FanReqType type;
    uint8_t index;
    uint8_t value;
    char token[33];   // ADD_SLOT / UPDATE_SLOT: new token; REMOVE_CLEANUP: expected token
  };

  enum class PostConnectStep : uint8_t {
    IDLE,
    POWER_ON,
    WAIT_STABILIZE,
    SET_SPEED,
    WAIT_RUN,
    POWER_OFF,
    DONE
  };

  bool initialized;
  bool _maintenanceStopped;
  FanDriverType _type;
  bool _typeResolved;
  std::atomic<bool> _typePending;
  uint8_t _postConnectSpeed;
  uint32_t _handshakeTtlS;

#if HOMEWIND_ENABLE_WEBSOCKET
  WebSocketTelemetry* _telemetry;
#endif

  FanConfig _fans[MAX_FANS];
  uint8_t _fanCount;
  char _nameKeys[MAX_FANS][hw::kFanKeyMax] = {};  // fan_names entry per slot, read once at boot
  char _names[MAX_FANS][hw::kFanNameMax] = {};

  bool _discoveryIsRecovery;
  int _discoveryRecoveryNvsIndex;
  bool _connectInProgress;
  bool _postConnectCompleted;
  FanMask _bootOffMask = 0;   // fans switched off by the boot sequence (or after it)
  PostConnectStep _postConnectStep;
  unsigned long _postConnectStepStartTime;
  uint8_t _postConnectSeq;

  static constexpr unsigned long FAN_CONTROL_THROTTLE_MS = 500;
  unsigned long _lastControlStateChangeMs[MAX_FANS];
  static constexpr unsigned long FAN_RECOVERY_DISCOVERY_THROTTLE_MS = 5000;
  unsigned long _lastRecoveryDiscoveryAttemptMs[MAX_FANS];

  uint8_t _autoRecoveryAttempts[MAX_FANS];
  bool _autoRecoveryExhausted[MAX_FANS];
  bool _autoRecoveryActive[MAX_FANS];
  unsigned long _lastAutoRecoveryAttemptMs[MAX_FANS];
  uint8_t _unhealthyStreak[MAX_FANS];
  unsigned long _lastUnhealthyCheckMs[MAX_FANS];
  bool _softActive[MAX_FANS];
  bool _stationWasOnline = false;

  static constexpr uint8_t REQ_DEPTH = 8;
  FanReq _req[REQ_DEPTH];
  uint8_t _reqHead;
  uint8_t _reqCount;
#if defined(ARDUINO_ARCH_ESP32)
  SemaphoreHandle_t _reqMux;
#endif

  uint8_t _cleanupIndex;
  uint32_t _cleanupStartMs;
  bool _cleanupPending;
  bool _cleanupSpeedDone;
  bool _cleanupPowerDone;
  std::atomic<bool> _nvsDirty;   // mutators mark, loop() saves

#if HW_ENABLE_FAN_DYSON
  struct DysonAdd {               // one pending ADD_DYSON or SET_DYSON_CRED, guarded by _reqMux
    char serial[hw::kDysonSerialMax];
    char product[hw::kDysonProductMax];
    char cred[hw::kDysonCredMax];
    uint8_t ip[4];
    bool pending;
  };
  DysonAdd _dysonAdd;
  int _locateIndex = -1;                         // fan whose IP DysonLocator is looking up
  char _locateSerial[hw::kDysonSerialMax] = {};
  bool _locateDone[MAX_FANS] = {};               // one lookup until ready, disabled or new IP
#endif

  bool admissionClosed() const;
  FanDriverType resolveFanType();
  bool loadFansFromNVS();
  bool saveFansToNVS();
  void loadNames();
#if HW_ENABLE_FAN_DYSON
  bool readDysonBlob(hw::DysonFanNvsData& data) const;
  bool loadDysonFromNVS();
  bool saveDysonToNVS(int credSlot = -1, const char* cred = nullptr);
  void syncDysonToLibrary();
  void applyDysonAdd();
  void updateDysonLocate();
  bool applyDysonIp(uint8_t index, const IPAddress& ip);
  void applyDysonCred(uint8_t index);
  void restartRecovery(uint8_t index);
#endif
  int findFanIndex(const String& token) const;
  int firstFreePlace() const;
  void recountUsed();
  void startDiscoveryForIndex(uint8_t index, bool recovery);
  void startSmartConnect();
  void startPostConnectionControl();
  void updatePostConnectionControl();
  void updateAutoRecovery();
  void handleEvent(const EventInfo& ev);
  void onConnectOrDiscoveryDone(const EventInfo& ev);
  void syncEnabledToLibrary();
  bool enqueue(FanReqType type, uint8_t index, uint8_t value, const char* token = nullptr);
  void drainQueue();
  void clearSeqWaiters();
  static void onLibraryEvent(const EventInfo& ev);
};

#endif // HW_ENABLE_FANS

#endif // HOMEWIND_FAN_CONTROLLER_H
