/**
 * @file FanController.cpp
 * @brief Fan controller on SmartMiFan 2.0
 */

#include "../app/Config.h"

#if HW_ENABLE_FANS

#include "FanController.h"
#include "../core/DebugLog.h"
#include "../core/HeapDiagnostics.h"
#include "../core/Crc16.h"
#include "../core/FanTypeDecision.h"
#include "../core/FanNamesBlob.h"
#include "../core/TextUtil.h"
#include "../core/SystemState.h"
#include "MaintenanceMode.h"
#if HW_ENABLE_FAN_DYSON
#include "DysonLocator.h"
#endif
#if HW_ENABLE_FAN_SETUP
#include "../fansetup/FsBuf.h"
#endif

#if HW_ENABLE_BLE
#include "../core/FanHRAdapter.h"
extern FanHRAdapter* g_fanHrAdapter;
#endif

#if HOMEWIND_ENABLE_WEBSOCKET
#include "../web/WebSocketTelemetry.h"
#endif

#if HW_ENABLE_DISPLAY
#include "DisplayManager.h"
#endif

#ifndef HW_FAN_HANDSHAKE_TTL_S
#define HW_FAN_HANDSHAKE_TTL_S 60
#endif

static FanController* s_fanControllerSelf = nullptr;

FanController::FanController()
  : initialized(false)
  , _maintenanceStopped(false)
  , _type(FanDriverType::None)
  , _typeResolved(false)
  , _typePending(false)
  , _postConnectSpeed(HW_FAN_POST_CONNECT_SPEED)
  , _handshakeTtlS(HW_FAN_HANDSHAKE_TTL_S)
#if HOMEWIND_ENABLE_WEBSOCKET
  , _telemetry(nullptr)
#endif
  , _fanCount(0)
  , _discoveryIsRecovery(false)
  , _discoveryRecoveryNvsIndex(-1)
  , _connectInProgress(false)
  , _postConnectCompleted(false)
  , _postConnectStep(PostConnectStep::IDLE)
  , _postConnectStepStartTime(0)
  , _postConnectSeq(0)
  , _reqHead(0)
  , _reqCount(0)
#if defined(ARDUINO_ARCH_ESP32)
  , _reqMux(nullptr)
#endif
  , _cleanupIndex(0xFF)
  , _cleanupStartMs(0)
  , _cleanupPending(false)
  , _cleanupSpeedDone(false)
  , _cleanupPowerDone(false)
  , _nvsDirty(false)
{
  memset(_fans, 0, sizeof(_fans));
  memset(_lastControlStateChangeMs, 0, sizeof(_lastControlStateChangeMs));
  memset(_lastRecoveryDiscoveryAttemptMs, 0, sizeof(_lastRecoveryDiscoveryAttemptMs));
  memset(_autoRecoveryAttempts, 0, sizeof(_autoRecoveryAttempts));
  memset(_autoRecoveryExhausted, 0, sizeof(_autoRecoveryExhausted));
  memset(_autoRecoveryActive, 0, sizeof(_autoRecoveryActive));
  memset(_lastAutoRecoveryAttemptMs, 0, sizeof(_lastAutoRecoveryAttemptMs));
  memset(_unhealthyStreak, 0, sizeof(_unhealthyStreak));
  memset(_lastUnhealthyCheckMs, 0, sizeof(_lastUnhealthyCheckMs));
  memset(_softActive, 0, sizeof(_softActive));
  memset(_req, 0, sizeof(_req));
#if HW_ENABLE_FAN_DYSON
  memset(&_dysonAdd, 0, sizeof(_dysonAdd));
#endif
}

FanController::~FanController() {
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) {
    vSemaphoreDelete(_reqMux);
    _reqMux = nullptr;
  }
#endif
  if (s_fanControllerSelf == this) s_fanControllerSelf = nullptr;
}

#if HOMEWIND_ENABLE_WEBSOCKET
bool FanController::begin(WebSocketTelemetry* telemetry) {
#else
bool FanController::begin() {
#endif
  if (initialized) return true;

  HW_DEBUG_PRINTLN("[Fans] Initializing Fan Controller (SmartMiFan 2.0)");
#if HOMEWIND_ENABLE_WEBSOCKET
  _telemetry = telemetry;
#endif
#if defined(ARDUINO_ARCH_ESP32)
  if (!_reqMux) _reqMux = xSemaphoreCreateMutex();
#endif

  _type = resolveFanType();
#if !HW_ENABLE_FAN_DYSON
  if (_type == FanDriverType::None) _type = FanDriverType::Xiaomi;
  if (_type == FanDriverType::Dyson) {
    HW_ERROR_PRINTLN("[Fans] fan_type is Dyson but this build has no Dyson driver");
    _type = FanDriverType::None;
  }
#endif
  _typeResolved = true;
  if (_type == FanDriverType::None) {
    HW_DEBUG_PRINTLN("[Fans] No fan type chosen; fans stay idle");
    initialized = true;
    markTelemetryDirty();
    return true;
  }

  if (!FanBus::select(_type) || !FanBus::begin()) {
    HW_ERROR_PRINTLN("[Fans] FanBus::begin failed");
    return false;
  }
  FanBus::setEventCallback(&FanController::onLibraryEvent);
  s_fanControllerSelf = this;

#if HW_ENABLE_FAN_DYSON
  const bool loaded = (_type == FanDriverType::Dyson) ? loadDysonFromNVS() : loadFansFromNVS();
#else
  const bool loaded = loadFansFromNVS();
#endif
  if (!loaded) {
    HW_DEBUG_PRINTLN("[Fans] No fans in NVS");
    _fanCount = 0;
  }
  loadNames();
  FanBus::setHandshakeTtl(_handshakeTtlS);
  FanBus::clear();
  syncEnabledToLibrary();

  if (_fanCount > 0) startSmartConnect();
  initialized = true;
  markTelemetryDirty();
  return true;
}

void FanController::onLibraryEvent(const EventInfo& ev) {
  if (s_fanControllerSelf) s_fanControllerSelf->handleEvent(ev);
}

void FanController::loop() {
  if (!initialized || _maintenanceStopped) return;
  if (_nvsDirty.exchange(false)) saveFansToNVS();
  drainQueue();
  FanBus::update();
  if (_postConnectStep != PostConnectStep::IDLE) updatePostConnectionControl();
  if (_cleanupPending) {
    const unsigned long elapsed = millis() - _cleanupStartMs;
    if ((_cleanupSpeedDone && _cleanupPowerDone) || elapsed >= 4000) {
      FanBus::remove(_cleanupIndex);
      _cleanupPending = false;
      _cleanupIndex = 0xFF;
    }
  }
  updateAutoRecovery();
#if HW_ENABLE_FAN_DYSON
  if (_type == FanDriverType::Dyson) updateDysonLocate();
#endif
}

void FanController::stopForMaintenance() {
  if (_maintenanceStopped) return;
  _maintenanceStopped = true;
  if (!initialized) return;
  // loop() no longer runs after this: persist the last applied fan change.
  if (_nvsDirty.exchange(false)) saveFansToNVS();
  // No wait for pending commands: the maintenance budget is 15 s in total (§7.4).
  // prepareForSleep() cancels the active waves itself; end() releases the
  // FanCommon arena (maintenance exits via reboot, no warm re-begin).
  FanBus::prepareForSleep(true);
  FanBus::end();
  clearSeqWaiters();
  HW_DEBUG_PRINTLN("[Fans] Stopped for maintenance");
}

void FanController::discardQueue() {
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux && xSemaphoreTake(_reqMux, pdMS_TO_TICKS(10)) != pdTRUE) return;
#endif
  _reqHead = 0;
  _reqCount = 0;
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreGive(_reqMux);
#endif
}

bool FanController::admissionClosed() const {
  return _maintenanceStopped || MaintenanceMode::admissionClosed();
}

void FanController::recountUsed() {
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    if (_fans[i].used) n++;
  }
  _fanCount = n;
}

int FanController::firstFreePlace() const {
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    if (!_fans[i].used) return static_cast<int>(i);
  }
  return -1;
}

bool FanController::addFan(const String& token) {
  if (admissionClosed() || _type != FanDriverType::Xiaomi) return false;
  if (token.length() != 32) return false;
  if (findFanIndex(token) >= 0) return true;
  if (firstFreePlace() < 0) return false;
  return enqueue(FanReqType::ADD_SLOT, 0, 0, token.c_str());
}

#if HW_ENABLE_FAN_DYSON
// Serial and product type end up in the MQTT topic and the WebUI ids.
static bool fieldFits(const char* s, size_t cap, bool (*allowed)(char)) {
  if (!s || !s[0] || strnlen(s, cap) >= cap) return false;
  for (; *s; ++s) {
    if (!allowed(*s)) return false;
  }
  return true;
}
static bool isAlnum(char c) {
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}
static bool isSerialChar(char c) { return isAlnum(c) || c == '-'; }
static bool isCredChar(char c) { return c > ' ' && c <= '~'; }

FanController::DysonAddResult FanController::addDysonFan(const char* serial, const char* productType,
                                                         const char* credential, const char* ip) {
  if (admissionClosed() || _type != FanDriverType::Dyson) return DysonAddResult::Busy;
  if (!fieldFits(serial, hw::kDysonSerialMax, isSerialChar) ||
      !fieldFits(productType, hw::kDysonProductMax, isAlnum) ||
      !fieldFits(credential, hw::kDysonCredMax, isCredChar)) {
    return DysonAddResult::Invalid;
  }
  IPAddress addr;
  if (!ip || !addr.fromString(ip) || addr == IPAddress(0, 0, 0, 0)) return DysonAddResult::Invalid;
  if (findFanIndex(String(serial)) >= 0) return DysonAddResult::Exists;
  if (firstFreePlace() < 0) return DysonAddResult::Full;

#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux && xSemaphoreTake(_reqMux, pdMS_TO_TICKS(10)) != pdTRUE) return DysonAddResult::Busy;
#endif
  const bool busy = _dysonAdd.pending;
  if (!busy) {
    strcpy(_dysonAdd.serial, serial);
    strcpy(_dysonAdd.product, productType);
    strcpy(_dysonAdd.cred, credential);
    for (uint8_t i = 0; i < 4; ++i) _dysonAdd.ip[i] = addr[i];
    _dysonAdd.pending = true;
  }
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreGive(_reqMux);
#endif
  if (busy) return DysonAddResult::Busy;
  if (enqueue(FanReqType::ADD_DYSON, 0, 0)) return DysonAddResult::Ok;

#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreTake(_reqMux, portMAX_DELAY);
#endif
  memset(&_dysonAdd, 0, sizeof(_dysonAdd));
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreGive(_reqMux);
#endif
  return DysonAddResult::Busy;
}

bool FanController::updateDysonIp(const String& serial, const char* ip) {
  if (admissionClosed() || _type != FanDriverType::Dyson) return false;
  IPAddress addr;
  if (!ip || !addr.fromString(ip) || addr == IPAddress(0, 0, 0, 0)) return false;
  const int index = findFanIndex(serial);
  if (index < 0) return false;
  char text[16];
  ipToBuffer(addr, text, sizeof(text));
  return enqueue(FanReqType::SET_DYSON_IP, static_cast<uint8_t>(index), 0, text);
}

bool FanController::updateDysonCred(const String& serial, const char* credential) {
  if (admissionClosed() || _type != FanDriverType::Dyson) return false;
  if (!fieldFits(credential, hw::kDysonCredMax, isCredChar)) return false;
  const int index = findFanIndex(serial);
  if (index < 0) return false;

#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux && xSemaphoreTake(_reqMux, pdMS_TO_TICKS(10)) != pdTRUE) return false;
#endif
  const bool busy = _dysonAdd.pending;
  if (!busy) {
    memset(&_dysonAdd, 0, sizeof(_dysonAdd));
    strncpy(_dysonAdd.serial, _fans[index].token, sizeof(_dysonAdd.serial) - 1);
    strcpy(_dysonAdd.cred, credential);
    _dysonAdd.pending = true;
  }
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreGive(_reqMux);
#endif
  if (busy) return false;
  if (enqueue(FanReqType::SET_DYSON_CRED, static_cast<uint8_t>(index), 0)) return true;

#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreTake(_reqMux, portMAX_DELAY);
#endif
  memset(&_dysonAdd, 0, sizeof(_dysonAdd));
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreGive(_reqMux);
#endif
  return false;
}
#endif

bool FanController::removeFan(const String& token) {
  return removeFanFast(token);
}

bool FanController::removeFanFast(const String& token) {
  if (admissionClosed()) return false;
  const int index = findFanIndex(token);
  if (index < 0) return false;
  return enqueue(FanReqType::REMOVE_CLEANUP, static_cast<uint8_t>(index), 0, token.c_str());
}

bool FanController::updateFanToken(const String& oldToken, const String& newToken) {
  if (admissionClosed() || _type != FanDriverType::Xiaomi) return false;
  if (newToken.length() != 32) return false;
  const int index = findFanIndex(oldToken);
  if (index < 0) return false;
  if (findFanIndex(newToken) >= 0 && oldToken != newToken) return false;
  return enqueue(FanReqType::UPDATE_SLOT, static_cast<uint8_t>(index), 0, newToken.c_str());
}

bool FanController::setFanControlState(const String& token, bool active) {
  if (admissionClosed()) return false;
  const int nvsIndex = findFanIndex(token);
  if (nvsIndex < 0) return false;
  if (active && _autoRecoveryActive[nvsIndex] && !_autoRecoveryExhausted[nvsIndex]) return false;
  const unsigned long now = millis();
  const unsigned long lastChange = _lastControlStateChangeMs[nvsIndex];
  if (lastChange != 0 && (now - lastChange) < FAN_CONTROL_THROTTLE_MS) return false;
  _lastControlStateChangeMs[nvsIndex] = now;
  return enqueue(FanReqType::SET_ENABLED, static_cast<uint8_t>(nvsIndex), active ? 1 : 0);
}

bool FanController::enqueueSetSpeed(uint8_t index, uint8_t pct) {
  return enqueue(FanReqType::SET_SPEED, index, pct);
}

bool FanController::enqueueSetPower(uint8_t index, bool on) {
  return enqueue(FanReqType::SET_POWER, index, on ? 1 : 0);
}

bool FanController::enqueue(FanReqType type, uint8_t index, uint8_t value, const char* token) {
  if (admissionClosed()) return false;
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux && xSemaphoreTake(_reqMux, pdMS_TO_TICKS(10)) != pdTRUE) return false;
#endif
  bool ok = false;
  if (_reqCount < REQ_DEPTH) {
    const uint8_t tail = static_cast<uint8_t>((_reqHead + _reqCount) % REQ_DEPTH);
    FanReq& r = _req[tail];
    r.type = type;
    r.index = index;
    r.value = value;
    strncpy(r.token, token ? token : "", sizeof(r.token) - 1);
    r.token[sizeof(r.token) - 1] = '\0';
    _reqCount++;
    ok = true;
  }
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreGive(_reqMux);
#endif
  return ok;
}

void FanController::drainQueue() {
  FanReq local[REQ_DEPTH];
  uint8_t n = 0;
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux && xSemaphoreTake(_reqMux, 0) != pdTRUE) return;
#endif
  while (_reqCount > 0 && n < REQ_DEPTH) {
    local[n++] = _req[_reqHead];
    _reqHead = static_cast<uint8_t>((_reqHead + 1) % REQ_DEPTH);
    _reqCount--;
  }
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreGive(_reqMux);
#endif

  for (uint8_t i = 0; i < n; ++i) {
    const FanReq& r = local[i];
    switch (r.type) {
      case FanReqType::SET_ENABLED:
        if (!_fans[r.index].used) break;
        _fans[r.index].enabled = r.value != 0;
        if (!r.value) {
          _autoRecoveryActive[r.index] = false;
          _autoRecoveryExhausted[r.index] = false;
          _autoRecoveryAttempts[r.index] = 0;
          _lastAutoRecoveryAttemptMs[r.index] = 0;
          _lastRecoveryDiscoveryAttemptMs[r.index] = 0;
          _unhealthyStreak[r.index] = 0;
#if HW_ENABLE_FAN_DYSON
          _locateDone[r.index] = false;
#endif
        }
        _nvsDirty = true;
        markTelemetryDirty();
        FanBus::setEnabled(r.index, r.value != 0);
        if (!r.value) {
          FanBus::setPower(r.index, false);
        } else {
          FanSlotView info;
          if (!FanBus::slot(r.index, info) || !info.ready) {
            if (_autoRecoveryExhausted[r.index]) {
              if (!FanBus::connecting() && !FanBus::discovering()) {
                enqueue(FanReqType::SMART_CONNECT, r.index, 0);
              }
            } else {
              FanBus::handshake(r.index);
            }
          }
        }
        break;
      case FanReqType::SET_SPEED:
        FanBus::setSpeed(r.index, r.value);
        break;
      case FanReqType::SET_POWER:
        FanBus::setPower(r.index, r.value != 0);
        break;
      case FanReqType::REMOVE_CLEANUP:
        if (!_fans[r.index].used || !_fans[r.index].tokenEquals(r.token)) break;
        _fans[r.index] = FanConfig();
        recountUsed();
        _nvsDirty = true;
        markTelemetryDirty();
        _cleanupIndex = r.index;
        _cleanupStartMs = millis();
        _cleanupPending = true;
        _cleanupSpeedDone = false;
        _cleanupPowerDone = false;
        if (_type == FanDriverType::Dyson) {
          _cleanupSpeedDone = true;  // a Dyson speed command also switches the fan on
        } else {
          FanBus::setSpeed(r.index, 1);
        }
        FanBus::setPower(r.index, false);
        break;
      case FanReqType::ADD_SLOT: {
        if (findFanIndex(String(r.token)) >= 0) break;
        const int place = firstFreePlace();
        if (place < 0) {
          HW_ERROR_PRINTLN("[Fans] Add dropped: no free place");
          break;
        }
        FanConfig& fan = _fans[place];
        fan.setToken(r.token);
        fan.ip = IPAddress(0, 0, 0, 0);
        fan.model[0] = '\0';
        fan.enabled = true;
        fan.used = true;
        recountUsed();
        _nvsDirty = true;
        markTelemetryDirty();
        const uint8_t slot = static_cast<uint8_t>(place);
        FanBus::add(slot, "0.0.0.0", fan.token, nullptr);
        FanBus::setEnabled(slot, true);
        startDiscoveryForIndex(slot, false);
        break;
      }
      case FanReqType::UPDATE_SLOT:
        if (!_fans[r.index].used) break;
        _fans[r.index].setToken(r.token);
        _fans[r.index].ip = IPAddress(0, 0, 0, 0);
        _fans[r.index].model[0] = '\0';
        _nvsDirty = true;
        markTelemetryDirty();
        FanBus::remove(r.index);
        FanBus::add(r.index, "0.0.0.0", _fans[r.index].token, nullptr);
        FanBus::setEnabled(r.index, _fans[r.index].enabled);
        startDiscoveryForIndex(r.index, false);
        break;
      case FanReqType::SMART_CONNECT:
        startSmartConnect();
        break;
#if HW_ENABLE_FAN_DYSON
      case FanReqType::SET_DYSON_IP: {
        IPAddress ip;
        if (_fans[r.index].used && ip.fromString(r.token)) applyDysonIp(r.index, ip);
        break;
      }
#endif
#if HW_ENABLE_FAN_DYSON
      case FanReqType::ADD_DYSON:
        applyDysonAdd();
        break;
      case FanReqType::SET_DYSON_CRED:
        applyDysonCred(r.index);
        break;
#endif
    }
  }
}

uint8_t FanController::getConnectedFanCount() const {
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    if (!_fans[i].used) continue;
    FanSlotView info;
    if (FanBus::slot(i, info) && info.ready) n++;
  }
  return n;
}

bool FanController::getFanConfig(uint8_t index, FanConfig& config) const {
  if (index >= MAX_FANS || !_fans[index].used) return false;
  config = _fans[index];
  return true;
}

bool FanController::getFanConfigByToken(const String& token, FanConfig& config) const {
  const int index = findFanIndex(token);
  if (index < 0) return false;
  config = _fans[index];
  return true;
}

size_t FanController::getDiscoveredFans(FanSlotView* fans, size_t cap) const {
  return FanBus::copyUsedSlots(fans, cap);
}

void FanController::markTelemetryDirty() {
#if HOMEWIND_ENABLE_WEBSOCKET
  if (_telemetry) _telemetry->markDirty(TelemetryFrameType::FANS_SNAPSHOT);
#endif
#if HW_ENABLE_DISPLAY
  if (g_displayManager) g_displayManager->markFansDirty();
#endif
}

uint8_t FanController::getFanRecoveryUiState(uint8_t index) const {
  if (index >= MAX_FANS) return 0;
  FanSlotView info;
  if (_fans[index].used && FanBus::slot(index, info) && info.lastError == FanErr::AUTH) return 3;
  if (_autoRecoveryExhausted[index]) return 2;
  if (_autoRecoveryActive[index]) return 1;
  return 0;
}

bool FanController::isFanActiveForHr(uint8_t index) const {
  return (FanBus::participating() & static_cast<FanMask>(1u << index)) != 0;
}

bool FanController::isPostConnectDone() const {
  if (_postConnectStep != PostConnectStep::IDLE) return false;
  return _postConnectCompleted || _postConnectStepStartTime > 0;
}

bool FanController::setPostConnectSpeed(uint8_t speed, bool persist) {
  if (speed < 1) speed = 1;
  if (speed > HW_FAN_MAX_SPEED_PERCENT) speed = HW_FAN_MAX_SPEED_PERCENT;
  _postConnectSpeed = speed;
  return persist ? saveFansToNVS() : true;
}

bool FanController::setHandshakeTtlS(uint32_t seconds, bool persist) {
  if (seconds > 255) seconds = 255;
  _handshakeTtlS = seconds;
  FanBus::setHandshakeTtl(_handshakeTtlS);
  return persist ? saveFansToNVS() : true;
}

FanDriverType FanController::resolveFanType() {
  Preferences prefs;
  bool hasKey = false;
  uint8_t stored = hw::kFanTypeNone;
  bool otherBlob = false;
  if (prefs.begin(NVS_NAMESPACE, true)) {
    hasKey = prefs.isKey(NVS_KEY_TYPE);
    if (hasKey) stored = prefs.getUChar(NVS_KEY_TYPE, hw::kFanTypeNone);
#if HW_ENABLE_FAN_DYSON
    if (hasKey && hw::fanTypeValid(stored)) {
      otherBlob = prefs.isKey(stored == hw::kFanTypeXiaomi ? NVS_KEY_DYSON : NVS_KEY_DATA);
    }
#endif
    prefs.end();
  }
#if HW_ENABLE_FAN_DYSON
  // A blob of the other manufacturer is a leftover (never written next to a valid type).
  if (otherBlob && prefs.begin(NVS_NAMESPACE, false)) {
    prefs.remove(stored == hw::kFanTypeXiaomi ? NVS_KEY_DYSON : NVS_KEY_DATA);
    prefs.end();
    HW_DEBUG_PRINTLN("[Fans] Removed fan blob of the other manufacturer");
  }
#else
  (void)otherBlob;
#endif
  const bool xiaomiFans = !hasKey && loadFansFromNVS() && _fanCount > 0;
  bool persist = false;
  const uint8_t type = hw::fanTypeResolve(hasKey, stored, xiaomiFans, persist);
  if (persist && prefs.begin(NVS_NAMESPACE, false)) {
    prefs.putUChar(NVS_KEY_TYPE, type);
    prefs.end();
    HW_DEBUG_PRINTLN("[Fans] fan_type migrated to Xiaomi");
  }
  return static_cast<FanDriverType>(type);
}

#if HW_ENABLE_FAN_DYSON
bool FanController::setFanType(FanDriverType type) {
  if (_type != FanDriverType::None || admissionClosed()) return false;
  if (type != FanDriverType::Xiaomi && type != FanDriverType::Dyson) return false;
  bool expected = false;
  if (!_typePending.compare_exchange_strong(expected, true)) return false;
  Preferences prefs;
  const bool ok = prefs.begin(NVS_NAMESPACE, false) &&
                  prefs.putUChar(NVS_KEY_TYPE, static_cast<uint8_t>(type)) == 1;
  prefs.end();
  if (!ok) _typePending = false;
  return ok;
}

bool FanController::eraseFanStorage(uint8_t newType) {
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, false)) return false;
  // fan_type last: a failed blob erase must not leave fans behind a fresh type choice.
  bool ok = true;
  for (const char* key : {NVS_KEY_DATA, NVS_KEY_DYSON, NVS_KEY_NAMES}) {
    if (prefs.isKey(key) && !prefs.remove(key)) {
      ok = false;
      break;
    }
  }
  if (ok) {
    ok = hw::fanTypeValid(newType) ? prefs.putUChar(NVS_KEY_TYPE, newType) == 1
                                   : !prefs.isKey(NVS_KEY_TYPE) || prefs.remove(NVS_KEY_TYPE);
  }
  prefs.end();
  return ok;
}
#endif

bool FanController::loadFansFromNVS() {
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, true)) return false;
  NVSFanData data;
  const size_t len = prefs.getBytesLength(NVS_KEY_DATA);
  if (len != sizeof(NVSFanData)) {
    prefs.end();
    _handshakeTtlS = HW_FAN_HANDSHAKE_TTL_S;
    return false;
  }
  prefs.getBytes(NVS_KEY_DATA, &data, sizeof(data));
  prefs.end();

  const uint16_t storedCrc = data.crc16;
  data.crc16 = 0;
  const uint16_t calcedCrc = Crc16::calcCRC16(reinterpret_cast<uint8_t*>(&data),
                                              sizeof(data) - sizeof(data.crc16));
  if (storedCrc != calcedCrc) return false;
  if (data.version != 2 && data.version != NVS_DATA_VERSION) return false;
  if (data.fanCount > MAX_FANS) return false;

  _postConnectSpeed = data.postConnectSpeed;
  if (_postConnectSpeed < 1) _postConnectSpeed = 1;
  if (_postConnectSpeed > HW_FAN_MAX_SPEED_PERCENT) _postConnectSpeed = HW_FAN_MAX_SPEED_PERCENT;
  _handshakeTtlS = (data.version >= 3) ? data.handshakeTtlS : HW_FAN_HANDSHAKE_TTL_S;

  memset(_fans, 0, sizeof(_fans));
  if (data.version == 2) {
    for (uint8_t i = 0; i < data.fanCount; ++i) {
      const NVSFanEntry& entry = data.fans[i];
      FanConfig& cfg = _fans[i];
      cfg.setToken(entry.token);
      cfg.ip = IPAddress(entry.ip[0], entry.ip[1], entry.ip[2], entry.ip[3]);
      strncpy(cfg.model, entry.model, sizeof(cfg.model) - 1);
      cfg.enabled = (entry.enabled != 0);
      cfg.used = (cfg.token[0] != '\0');
    }
    recountUsed();
    saveFansToNVS();
    return true;
  }

  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    const NVSFanEntry& entry = data.fans[i];
    FanConfig& cfg = _fans[i];
    cfg.setToken(entry.token);
    cfg.ip = IPAddress(entry.ip[0], entry.ip[1], entry.ip[2], entry.ip[3]);
    strncpy(cfg.model, entry.model, sizeof(cfg.model) - 1);
    cfg.enabled = (entry.enabled != 0);
    cfg.used = (entry.used != 0) && (cfg.token[0] != '\0');
  }
  recountUsed();
  return true;
}

namespace {
void formatIp(const uint8_t ip[4], char* out, size_t len) {
  if (!ip[0] && !ip[1] && !ip[2] && !ip[3]) {
    out[0] = '\0';
    return;
  }
  snprintf(out, len, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}
}  // namespace

uint8_t FanController::readStoredFans(StoredFan* out) {
  memset(out, 0, sizeof(StoredFan) * MAX_FANS);
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, true)) return hw::kFanTypeNone;
  const bool hasKey = prefs.isKey(NVS_KEY_TYPE);
  const uint8_t stored = hasKey ? prefs.getUChar(NVS_KEY_TYPE, hw::kFanTypeNone) : hw::kFanTypeNone;

  NVSFanData x;
  bool xiaomiOk = prefs.getBytesLength(NVS_KEY_DATA) == sizeof(x) &&
                  prefs.getBytes(NVS_KEY_DATA, &x, sizeof(x)) == sizeof(x) &&
                  x.crc16 == Crc16::calcCRC16(reinterpret_cast<const uint8_t*>(&x), sizeof(x) - sizeof(x.crc16)) &&
                  (x.version == 2 || x.version == NVS_DATA_VERSION) && x.fanCount <= MAX_FANS;
#if HW_ENABLE_FAN_DYSON
  hw::DysonFanNvsData d;
  const bool dysonOk = prefs.getBytesLength(NVS_KEY_DYSON) == sizeof(d) &&
                       prefs.getBytes(NVS_KEY_DYSON, &d, sizeof(d)) == sizeof(d) &&
                       hw::dysonFanValidate(reinterpret_cast<const uint8_t*>(&d), sizeof(d)) == hw::DysonFanLoad::OK;
#endif
  hw::FanNamesData n;
  const bool namesOk = prefs.getBytesLength(NVS_KEY_NAMES) == sizeof(n) &&
                       prefs.getBytes(NVS_KEY_NAMES, &n, sizeof(n)) == sizeof(n) &&
                       hw::fanNamesValid(reinterpret_cast<const uint8_t*>(&n), sizeof(n));
  prefs.end();

  bool xiaomiFans = false;
  for (uint8_t i = 0; xiaomiOk && i < MAX_FANS; ++i) {
    const NVSFanEntry& e = x.fans[i];
    const bool used = e.token[0] && memchr(e.token, '\0', sizeof(e.token)) &&
                      (x.version == 2 ? i < x.fanCount : e.used != 0);
    xiaomiFans |= used;
  }
  bool persist = false;
  const uint8_t type = hw::fanTypeResolve(hasKey, stored, xiaomiFans, persist);

  if (type == hw::kFanTypeXiaomi && xiaomiOk) {
    for (uint8_t i = 0; i < MAX_FANS; ++i) {
      const NVSFanEntry& e = x.fans[i];
      if (!e.token[0] || !memchr(e.token, '\0', sizeof(e.token))) continue;
      if (x.version == 2 ? i >= x.fanCount : !e.used) continue;
      StoredFan& f = out[i];
      f.used = true;
      f.enabled = e.enabled != 0;
      strlcpy(f.secret, e.token, sizeof(f.secret));
      formatIp(e.ip, f.ip, sizeof(f.ip));
      memcpy(f.model, e.model, sizeof(e.model));
      f.model[sizeof(f.model) - 1] = '\0';
    }
  }
#if HW_ENABLE_FAN_DYSON
  if (type == hw::kFanTypeDyson && dysonOk) {
    for (uint8_t i = 0; i < MAX_FANS; ++i) {
      const hw::DysonFanNvsEntry& e = d.fans[i];
      if (!e.used) continue;
      StoredFan& f = out[i];
      f.used = true;
      f.enabled = e.enabled != 0;
      strlcpy(f.secret, e.cred, sizeof(f.secret));
      formatIp(e.ip, f.ip, sizeof(f.ip));
      strlcpy(f.serial, e.serial, sizeof(f.serial));
      strlcpy(f.product, e.product, sizeof(f.product));
    }
  }
  memset(&d, 0, sizeof(d));
#endif
  memset(&x, 0, sizeof(x));
  for (uint8_t i = 0; namesOk && i < MAX_FANS; ++i) {
    StoredFan& f = out[i];
    if (!f.used) continue;
    char key[hw::kFanKeyMax];
    const bool xiaomi = type == hw::kFanTypeXiaomi;
    hw::fanNamesKey(key, xiaomi ? f.secret : f.serial, xiaomi);
    const hw::FanNamesEntry* e = hw::fanNamesFor(n, i, key);
    if (!e) continue;
    strlcpy(f.name, e->name, sizeof(f.name));
    strlcpy(f.did, e->did, sizeof(f.did));
  }
  return type;
}

void FanController::loadNames() {
  hw::FanNamesData n;
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, true)) return;
  const bool ok = prefs.getBytesLength(NVS_KEY_NAMES) == sizeof(n) &&
                  prefs.getBytes(NVS_KEY_NAMES, &n, sizeof(n)) == sizeof(n) &&
                  hw::fanNamesValid(reinterpret_cast<const uint8_t*>(&n), sizeof(n));
  prefs.end();
  if (!ok) return;
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    strlcpy(_nameKeys[i], n.fans[i].key, sizeof(_nameKeys[i]));
    strlcpy(_names[i], n.fans[i].name, sizeof(_names[i]));
  }
}

const char* FanController::fanName(uint8_t index) const {
  if (index >= MAX_FANS || !_fans[index].used || !_names[index][0]) return "";
  char key[hw::kFanKeyMax];
  hw::fanNamesKey(key, _fans[index].token, _type != FanDriverType::Dyson);
  return key[0] && strcasecmp(key, _nameKeys[index]) == 0 ? _names[index] : "";
}

#if HW_ENABLE_FAN_SETUP
namespace {
void parseIp(const char* s, uint8_t out[4]) {
  IPAddress ip(0, 0, 0, 0);
  if (s && s[0] && !ip.fromString(s)) ip = IPAddress(0, 0, 0, 0);
  for (uint8_t k = 0; k < 4; ++k) out[k] = ip[k];
}

// Test builds: a power cut right after NVS write `step`.
void saveStop(uint8_t step) {
#if HW_DIAG_FAN_SAVE_STOP
  if (step == HW_DIAG_FAN_SAVE_STOP) {
    HW_ERROR_PRINTF("[FanSetup] Test stop after save step %u\n", step);
    esp_restart();
  }
#else
  (void)step;
#endif
}
}  // namespace

// Order (concept U6): fan_type first, so a cut before the blob leaves a type with the old or no
// fans, never a new blob that FanTypeDecision ignores. fan_names last; a stale entry is ignored
// by its key.
bool FanController::writeSetupFans(uint8_t type, const StoredFan* fans) {
  if (!hw::fanTypeValid(type) || !fans) return false;
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, false)) return false;
  bool ok = true;
  if (prefs.getUChar(NVS_KEY_TYPE, hw::kFanTypeNone) != type) {
    ok = prefs.putUChar(NVS_KEY_TYPE, type) == 1;
    saveStop(1);
  }

  if (ok && type == hw::kFanTypeXiaomi) {
    NVSFanData old;
    const bool oldOk = prefs.getBytesLength(NVS_KEY_DATA) == sizeof(old) &&
                       prefs.getBytes(NVS_KEY_DATA, &old, sizeof(old)) == sizeof(old) &&
                       old.crc16 == Crc16::calcCRC16(reinterpret_cast<const uint8_t*>(&old),
                                                     sizeof(old) - sizeof(old.crc16));
    NVSFanData data;
    memset(&data, 0, sizeof(data));
    data.version = NVS_DATA_VERSION;
    data.postConnectSpeed = oldOk ? old.postConnectSpeed : HW_FAN_POST_CONNECT_SPEED;
    data.handshakeTtlS = oldOk && old.version >= 3 ? old.handshakeTtlS : HW_FAN_HANDSHAKE_TTL_S;
    fansetup::secureZero(&old, sizeof(old));
    for (uint8_t i = 0; i < MAX_FANS; ++i) {
      const StoredFan& f = fans[i];
      if (!f.used) continue;
      NVSFanEntry& e = data.fans[i];
      strlcpy(e.token, f.secret, sizeof(e.token));
      parseIp(f.ip, e.ip);
      strlcpy(e.model, f.model, sizeof(e.model));
      e.enabled = f.enabled ? 1 : 0;
      e.used = 1;
      data.fanCount++;
    }
    data.crc16 = Crc16::calcCRC16(reinterpret_cast<uint8_t*>(&data), sizeof(data) - sizeof(data.crc16));
    ok = prefs.putBytes(NVS_KEY_DATA, &data, sizeof(data)) == sizeof(data);
    fansetup::secureZero(&data, sizeof(data));
  } else if (ok) {
    hw::DysonFanNvsData old;
    const bool oldOk = prefs.getBytesLength(NVS_KEY_DYSON) == sizeof(old) &&
                       prefs.getBytes(NVS_KEY_DYSON, &old, sizeof(old)) == sizeof(old) &&
                       hw::dysonFanValidate(reinterpret_cast<const uint8_t*>(&old), sizeof(old)) ==
                           hw::DysonFanLoad::OK;
    hw::DysonFanNvsData data;
    memset(&data, 0, sizeof(data));
    data.postConnectSpeed = oldOk ? old.postConnectSpeed : HW_FAN_POST_CONNECT_SPEED;
    fansetup::secureZero(&old, sizeof(old));
    for (uint8_t i = 0; i < MAX_FANS; ++i) {
      const StoredFan& f = fans[i];
      if (!f.used) continue;
      hw::DysonFanNvsEntry& e = data.fans[i];
      strlcpy(e.serial, f.serial, sizeof(e.serial));
      strlcpy(e.product, f.product, sizeof(e.product));
      strlcpy(e.cred, f.secret, sizeof(e.cred));
      parseIp(f.ip, e.ip);
      e.enabled = f.enabled ? 1 : 0;
      e.used = 1;
    }
    hw::dysonFanSeal(data);
    ok = hw::dysonFanValidate(reinterpret_cast<const uint8_t*>(&data), sizeof(data)) == hw::DysonFanLoad::OK &&
         prefs.putBytes(NVS_KEY_DYSON, &data, sizeof(data)) == sizeof(data);
    fansetup::secureZero(&data, sizeof(data));
  }
  if (ok) saveStop(2);

  if (ok) {
    hw::FanNamesData names;
    memset(&names, 0, sizeof(names));
    for (uint8_t i = 0; i < MAX_FANS; ++i) {
      const StoredFan& f = fans[i];
      if (!f.used) continue;
      hw::FanNamesEntry& e = names.fans[i];
      const bool xiaomi = type == hw::kFanTypeXiaomi;
      hw::fanNamesKey(e.key, xiaomi ? f.secret : f.serial, xiaomi);
      strlcpy(e.did, xiaomi ? f.did : "", sizeof(e.did));
      strlcpy(e.name, f.name, sizeof(e.name));
    }
    hw::fanNamesSeal(names);
    ok = prefs.putBytes(NVS_KEY_NAMES, &names, sizeof(names)) == sizeof(names);
    if (ok) saveStop(3);
  }
  prefs.end();
  return ok;
}
#endif

bool FanController::saveFansToNVS() {
#if HW_ENABLE_FAN_DYSON
  if (_type == FanDriverType::Dyson) return saveDysonToNVS();
#endif
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, false)) return false;
  NVSFanData data;
  memset(&data, 0, sizeof(data));
  data.version = NVS_DATA_VERSION;
  data.fanCount = _fanCount;
  data.postConnectSpeed = _postConnectSpeed;
  data.handshakeTtlS = static_cast<uint8_t>(_handshakeTtlS);
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    const FanConfig& cfg = _fans[i];
    NVSFanEntry& entry = data.fans[i];
    strncpy(entry.token, cfg.token, sizeof(entry.token) - 1);
    entry.ip[0] = cfg.ip[0];
    entry.ip[1] = cfg.ip[1];
    entry.ip[2] = cfg.ip[2];
    entry.ip[3] = cfg.ip[3];
    strncpy(entry.model, cfg.model, sizeof(entry.model) - 1);
    entry.enabled = cfg.enabled ? 1 : 0;
    entry.used = cfg.used ? 1 : 0;
  }
  data.crc16 = Crc16::calcCRC16(reinterpret_cast<uint8_t*>(&data),
                                sizeof(data) - sizeof(data.crc16));
  const size_t written = prefs.putBytes(NVS_KEY_DATA, &data, sizeof(data));
  prefs.end();
  return written == sizeof(data);
}

int FanController::findFanIndex(const String& token) const {
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    if (_fans[i].used && _fans[i].tokenEquals(token)) return static_cast<int>(i);
  }
  return -1;
}

void FanController::syncEnabledToLibrary() {
#if HW_ENABLE_FAN_DYSON
  if (_type == FanDriverType::Dyson) {
    syncDysonToLibrary();
    return;
  }
#endif
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    if (!_fans[i].used) continue;
    char ipBuf[16];
    ipToBuffer(_fans[i].ip, ipBuf, sizeof(ipBuf));
    FanBus::add(i, ipBuf, _fans[i].token, _fans[i].model[0] ? _fans[i].model : nullptr);
    FanBus::setEnabled(i, _fans[i].enabled);
    FanBus::setSoftActive(i, _softActive[i]);
  }
}

#if HW_ENABLE_FAN_DYSON
bool FanController::readDysonBlob(hw::DysonFanNvsData& data) const {
  Preferences prefs;
  bool ok = false;
  if (prefs.begin(NVS_NAMESPACE, true)) {
    ok = prefs.getBytesLength(NVS_KEY_DYSON) == sizeof(data) &&
         prefs.getBytes(NVS_KEY_DYSON, &data, sizeof(data)) == sizeof(data);
    prefs.end();
  }
  ok = ok && hw::dysonFanValidate(reinterpret_cast<const uint8_t*>(&data), sizeof(data)) ==
                 hw::DysonFanLoad::OK;
  if (!ok) memset(&data, 0, sizeof(data));
  return ok;
}

bool FanController::loadDysonFromNVS() {
  hw::DysonFanNvsData data;
  if (!readDysonBlob(data)) return false;
  _postConnectSpeed = data.postConnectSpeed;
  if (_postConnectSpeed < 1) _postConnectSpeed = 1;
  if (_postConnectSpeed > HW_FAN_MAX_SPEED_PERCENT) _postConnectSpeed = HW_FAN_MAX_SPEED_PERCENT;
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    const hw::DysonFanNvsEntry& e = data.fans[i];
    FanConfig& cfg = _fans[i];
    cfg.clear();
    if (!e.used) continue;
    cfg.setToken(e.serial);
    cfg.ip = IPAddress(e.ip[0], e.ip[1], e.ip[2], e.ip[3]);
    strncpy(cfg.model, e.product, sizeof(cfg.model) - 1);
    cfg.enabled = e.enabled != 0;
    cfg.used = true;
  }
  memset(&data, 0, sizeof(data));
  recountUsed();
  return true;
}

// Rebuilds the blob from _fans and keeps the stored credentials; `cred` sets a
// new one for `credSlot`. Free slots are wiped, so a removed fan's credential
// leaves NVS on the next save.
bool FanController::saveDysonToNVS(int credSlot, const char* cred) {
  hw::DysonFanNvsData data;
  readDysonBlob(data);
  data.postConnectSpeed = _postConnectSpeed;
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    hw::DysonFanNvsEntry& e = data.fans[i];
    const FanConfig& cfg = _fans[i];
    if (!cfg.used) {
      memset(&e, 0, sizeof(e));
      continue;
    }
    if (static_cast<int>(i) == credSlot && cred) {
      memset(e.cred, 0, sizeof(e.cred));
      strncpy(e.cred, cred, sizeof(e.cred) - 1);
    }
    if (!e.cred[0]) {  // a used entry without credential would invalidate the whole blob
      memset(&e, 0, sizeof(e));
      continue;
    }
    memset(e.serial, 0, sizeof(e.serial));
    strncpy(e.serial, cfg.token, sizeof(e.serial) - 1);
    memset(e.product, 0, sizeof(e.product));
    strncpy(e.product, cfg.model, sizeof(e.product) - 1);
    for (uint8_t k = 0; k < 4; ++k) e.ip[k] = cfg.ip[k];
    e.enabled = cfg.enabled ? 1 : 0;
    e.used = 1;
  }
  hw::dysonFanSeal(data);
  bool ok = false;
  Preferences prefs;
  if (prefs.begin(NVS_NAMESPACE, false)) {
    ok = prefs.putBytes(NVS_KEY_DYSON, &data, sizeof(data)) == sizeof(data);
    prefs.end();
  }
  memset(&data, 0, sizeof(data));
  return ok;
}

void FanController::syncDysonToLibrary() {
  hw::DysonFanNvsData data;
  readDysonBlob(data);
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    if (!_fans[i].used) continue;
    const hw::DysonFanNvsEntry& e = data.fans[i];
    if (!e.used || !_fans[i].tokenEquals(e.serial)) {
      HW_ERROR_PRINTF("[Fans] Dyson slot %u has no credential in NVS\n", i);
      continue;
    }
    char ipBuf[16];
    ipToBuffer(_fans[i].ip, ipBuf, sizeof(ipBuf));
    FanBus::addDyson(i, ipBuf, _fans[i].token, _fans[i].model, e.cred);
    FanBus::setEnabled(i, _fans[i].enabled);
    FanBus::setSoftActive(i, _softActive[i]);
  }
  memset(&data, 0, sizeof(data));
}

void FanController::applyDysonAdd() {
  DysonAdd add;
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreTake(_reqMux, portMAX_DELAY);
#endif
  add = _dysonAdd;
  memset(&_dysonAdd, 0, sizeof(_dysonAdd));
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreGive(_reqMux);
#endif
  const int place = (add.pending && findFanIndex(String(add.serial)) < 0) ? firstFreePlace() : -1;
  if (add.pending && place < 0) HW_ERROR_PRINTLN("[Fans] Dyson add dropped: duplicate or no free place");
  if (place >= 0) {
    const uint8_t slot = static_cast<uint8_t>(place);
    FanConfig& fan = _fans[slot];
    fan.setToken(add.serial);
    fan.ip = IPAddress(add.ip[0], add.ip[1], add.ip[2], add.ip[3]);
    strncpy(fan.model, add.product, sizeof(fan.model) - 1);
    fan.model[sizeof(fan.model) - 1] = '\0';
    fan.enabled = true;
    fan.used = true;
    if (!saveDysonToNVS(place, add.cred)) {
      HW_ERROR_PRINTLN("[Fans] Dyson add: NVS write failed");
      fan.clear();
    } else {
      recountUsed();
      markTelemetryDirty();
      char ipBuf[16];
      ipToBuffer(fan.ip, ipBuf, sizeof(ipBuf));
      FanBus::addDyson(slot, ipBuf, fan.token, fan.model, add.cred);
      FanBus::setEnabled(slot, true);
      _locateDone[slot] = false;
      startDiscoveryForIndex(slot, false);
    }
  }
  memset(&add, 0, sizeof(add));
}

// New address for a stored Dyson: saved in fans_dys, fresh recovery round.
bool FanController::applyDysonIp(uint8_t index, const IPAddress& ip) {
  FanConfig& fan = _fans[index];
  if (ip == fan.ip) return true;
  char ipBuf[16];
  ipToBuffer(ip, ipBuf, sizeof(ipBuf));
  if (!FanBus::setIp(index, ipBuf)) return false;
  HW_DEBUG_PRINTF("[Fans] Dyson slot %u: new IP %s\n", index, ipBuf);
  fan.ip = ip;
  _nvsDirty = true;
  markTelemetryDirty();
  _locateDone[index] = false;
  restartRecovery(index);
  return true;
}

// New credential for a stored Dyson: saved in fans_dys, the library slot is
// rebuilt with it (clears an AUTH rejection), fresh recovery round.
void FanController::applyDysonCred(uint8_t index) {
  DysonAdd req;
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreTake(_reqMux, portMAX_DELAY);
#endif
  req = _dysonAdd;
  memset(&_dysonAdd, 0, sizeof(_dysonAdd));
#if defined(ARDUINO_ARCH_ESP32)
  if (_reqMux) xSemaphoreGive(_reqMux);
#endif
  FanConfig& fan = _fans[index];
  if (req.pending && fan.used && fan.tokenEquals(req.serial)) {
    if (!saveDysonToNVS(index, req.cred)) {
      HW_ERROR_PRINTLN("[Fans] Dyson credential: NVS write failed");
    } else {
      char ipBuf[16];
      ipToBuffer(fan.ip, ipBuf, sizeof(ipBuf));
      FanBus::addDyson(index, ipBuf, fan.token, fan.model, req.cred);
      FanBus::setEnabled(index, fan.enabled);
      FanBus::setSoftActive(index, _softActive[index]);
      HW_DEBUG_PRINTF("[Fans] Dyson slot %u: new credential\n", index);
      markTelemetryDirty();
      _locateDone[index] = false;
      restartRecovery(index);
    }
  }
  memset(&req, 0, sizeof(req));
}

void FanController::restartRecovery(uint8_t index) {
  _autoRecoveryExhausted[index] = false;
  _autoRecoveryAttempts[index] = 0;
  _lastAutoRecoveryAttemptMs[index] = millis();
  if (_fans[index].enabled) startDiscoveryForIndex(index, true);
}

// After the retries on the stored IP are exhausted: look the serial up once
// (mDNS, then router DNS) until the fan is ready again. A new address gets a
// fresh recovery round; the same address one more round, because a Dyson
// refuses a new session for up to ~70 s after Homewind lost power.
void FanController::updateDysonLocate() {
  if (_locateIndex >= 0) {
    IPAddress ip;
    const DysonLocator::Result r = DysonLocator::poll(ip);
    if (r == DysonLocator::Result::BUSY) return;
    const uint8_t idx = static_cast<uint8_t>(_locateIndex);
    _locateIndex = -1;
    FanConfig& fan = _fans[idx];
    if (r == DysonLocator::Result::FOUND && fan.used && fan.tokenEquals(_locateSerial)) {
      if (ip != fan.ip) applyDysonIp(idx, ip);
      else restartRecovery(idx);
    }
    return;
  }
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    // No IP yet (the fan setup mode gets none from the Dyson cloud): look it up at once.
    const bool noIp = _fans[i].ip == IPAddress(0, 0, 0, 0) && SystemState::isStationOnline();
    if ((!_autoRecoveryExhausted[i] && !noIp) || _locateDone[i] || !_fans[i].used || !_fans[i].enabled) continue;
    FanSlotView info;
    if (!FanBus::slot(i, info) || info.lastError == FanErr::AUTH) continue;
    if (!DysonLocator::start(_fans[i].token)) return;
    _locateDone[i] = true;
    _locateIndex = i;
    strncpy(_locateSerial, _fans[i].token, sizeof(_locateSerial) - 1);
    _locateSerial[sizeof(_locateSerial) - 1] = '\0';
    return;
  }
}
#endif

void FanController::startDiscoveryForIndex(uint8_t index, bool recovery) {
  if (index >= MAX_FANS || !_fans[index].used) return;
  if (FanBus::connecting()) return;
  _discoveryIsRecovery = recovery;
  _discoveryRecoveryNvsIndex = recovery ? static_cast<int>(index) : -1;
  FanBus::discover(static_cast<FanMask>(1u << index), HW_FAN_DISCOVERY_TIMEOUT_MS);
}

void FanController::startSmartConnect() {
  if (_fanCount == 0) return;
  if (FanBus::commandPending()) FanBus::cancel();
  FanBus::clear();
  syncEnabledToLibrary();
  _connectInProgress = FanBus::connect(HW_FAN_SMART_CONNECT_TIMEOUT_MS);
}

void FanController::startPostConnectionControl() {
  if (_postConnectStep != PostConnectStep::IDLE) return;
  _postConnectStep = PostConnectStep::POWER_ON;
  _postConnectStepStartTime = millis();
  _postConnectSeq = 0;
}

void FanController::updatePostConnectionControl() {
  if (_postConnectStep == PostConnectStep::IDLE) return;
  const unsigned long elapsed = millis() - _postConnectStepStartTime;
  switch (_postConnectStep) {
    case PostConnectStep::POWER_ON: {
      const CmdAccept acc = FanBus::setPowerAll(true, Scope::ALL);
      if (acc.result == CmdResult::REJECTED) {
        _postConnectStep = PostConnectStep::DONE;
        break;
      }
      _postConnectSeq = acc.seq;
      _postConnectStep = PostConnectStep::WAIT_STABILIZE;
      break;
    }
    case PostConnectStep::WAIT_STABILIZE:
      if (_postConnectSeq == 0 && elapsed >= 500) _postConnectStep = PostConnectStep::SET_SPEED;
      break;
    case PostConnectStep::SET_SPEED: {
      const CmdAccept acc = FanBus::setSpeedAll(_postConnectSpeed, Scope::ALL);
      _postConnectSeq = (acc.result == CmdResult::REJECTED) ? 0 : acc.seq;
      _postConnectStep = PostConnectStep::WAIT_RUN;
      _postConnectStepStartTime = millis();
      break;
    }
    case PostConnectStep::WAIT_RUN:
      if (_postConnectSeq == 0 && elapsed >= 3000) _postConnectStep = PostConnectStep::POWER_OFF;
      break;
    case PostConnectStep::POWER_OFF: {
      if (_postConnectSeq != 0) break;
      const CmdAccept acc = FanBus::setPowerAll(false, Scope::ALL);
      if (acc.result == CmdResult::REJECTED) {
        _postConnectStep = PostConnectStep::DONE;
        break;
      }
      _postConnectSeq = acc.seq;
      break;
    }
    case PostConnectStep::DONE:
      HeapDiagnostics::hwHeapDiagCapturePostCtrlDone();
      markTelemetryDirty();
#if HW_ENABLE_BLE
      if (g_fanHrAdapter) g_fanHrAdapter->onPostConnectControlComplete();
#endif
      _postConnectCompleted = true;
      _postConnectStep = PostConnectStep::IDLE;
      _postConnectSeq = 0;
      break;
    case PostConnectStep::IDLE:
      break;
  }
}

void FanController::clearSeqWaiters() {
  _postConnectSeq = 0;
#if HW_ENABLE_BLE
  if (g_fanHrAdapter) g_fanHrAdapter->clearCommandWaiters();
#endif
  _cleanupPending = false;
}

void FanController::handleEvent(const EventInfo& ev) {
  switch (ev.type) {
    case EventType::CONNECT_DONE:
      _connectInProgress = false;
      onConnectOrDiscoveryDone(ev);
      if (!_discoveryIsRecovery) startPostConnectionControl();
      else {
#if HW_ENABLE_BLE
        if (g_fanHrAdapter) g_fanHrAdapter->onPostConnectControlComplete();
#endif
      }
      markTelemetryDirty();
      break;
    case EventType::DISCOVERY_DONE:
      if (ev.restarted) break;
      onConnectOrDiscoveryDone(ev);
      if (_connectInProgress) break;
      if (ev.anyOk && !_discoveryIsRecovery) startPostConnectionControl();
      if (_discoveryIsRecovery && _discoveryRecoveryNvsIndex >= 0) {
        const int idx = _discoveryRecoveryNvsIndex;
        if (ev.okMask & static_cast<FanMask>(1u << idx)) {
          const FanMask bit = static_cast<FanMask>(1u << idx);
          // Missed the boot sequence (late connect): give it the sequence's final OFF once.
          if (_postConnectCompleted && !(_bootOffMask & bit)) {
            FanBus::setPower(static_cast<uint8_t>(idx), false);
            _bootOffMask |= bit;
          }
#if HW_ENABLE_BLE
          if (g_fanHrAdapter) g_fanHrAdapter->onFansReconnected(bit);
#endif
          _autoRecoveryActive[idx] = false;
          _autoRecoveryExhausted[idx] = false;
          _autoRecoveryAttempts[idx] = 0;
          _unhealthyStreak[idx] = 0;
        } else {
          _autoRecoveryActive[idx] = true;
          if (_autoRecoveryAttempts[idx] >= HW_FAN_AUTO_RECOVERY_MAX_ATTEMPTS) {
            _autoRecoveryExhausted[idx] = true;
            _autoRecoveryActive[idx] = false;
          }
        }
      }
      _discoveryIsRecovery = false;
      _discoveryRecoveryNvsIndex = -1;
      markTelemetryDirty();
      break;
    case EventType::FAN_READY:
      if (ev.fanIndex >= 0 && ev.fanIndex < MAX_FANS) {
        _autoRecoveryActive[ev.fanIndex] = false;
        _autoRecoveryExhausted[ev.fanIndex] = false;
        _autoRecoveryAttempts[ev.fanIndex] = 0;
        _unhealthyStreak[ev.fanIndex] = 0;
        _softActive[ev.fanIndex] = false;
        FanBus::setSoftActive(static_cast<uint8_t>(ev.fanIndex), false);
#if HW_ENABLE_FAN_DYSON
        _locateDone[ev.fanIndex] = false;
#endif
      }
      markTelemetryDirty();
      break;
    case EventType::FAN_ERROR:
      markTelemetryDirty();
      break;
    case EventType::FAN_INFO:
      if (ev.fanIndex >= 0 && ev.fanIndex < MAX_FANS) {
        FanSlotView info;
        if (FanBus::slot(static_cast<uint8_t>(ev.fanIndex), info)) {
          _fans[ev.fanIndex].ip = info.ip;
          strncpy(_fans[ev.fanIndex].model, info.model, sizeof(_fans[ev.fanIndex].model) - 1);
          saveFansToNVS();
        }
      }
      markTelemetryDirty();
      break;
    case EventType::CMD_DONE:
      if (_cleanupPending && ev.fanIndex == static_cast<int8_t>(_cleanupIndex)) {
        if (ev.kind == CmdKind::SPEED) _cleanupSpeedDone = true;
        if (ev.kind == CmdKind::POWER) _cleanupPowerDone = true;
      }
      break;
    case EventType::GROUP_DONE:
      if (_postConnectSeq != 0 && ev.seq == _postConnectSeq) {
        if (!ev.allOk && (_postConnectStep == PostConnectStep::WAIT_STABILIZE ||
                          _postConnectStep == PostConnectStep::POWER_ON)) {
          // Fans that did switch on must not stay on.
          _postConnectStep = ev.okMask ? PostConnectStep::POWER_OFF : PostConnectStep::DONE;
          _postConnectSeq = 0;
          break;
        }
        _postConnectSeq = 0;
        if (_postConnectStep == PostConnectStep::WAIT_STABILIZE) {
          _postConnectStepStartTime = millis();
        } else if (_postConnectStep == PostConnectStep::WAIT_RUN) {
          /* keep waiting for 3s from start */
        } else if (_postConnectStep == PostConnectStep::POWER_OFF) {
          _bootOffMask |= ev.okMask;
          _postConnectStep = PostConnectStep::DONE;
        }
      }
#if HW_ENABLE_BLE
      if (g_fanHrAdapter) g_fanHrAdapter->onGroupDone(ev);
#endif
      break;
    case EventType::CANCELLED:
      clearSeqWaiters();
      _connectInProgress = false;
      break;
    default:
      break;
  }
}

void FanController::onConnectOrDiscoveryDone(const EventInfo& ev) {
  bool dirty = false;
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    if ((ev.okMask & static_cast<FanMask>(1u << i)) == 0) continue;
    FanSlotView info;
    if (!FanBus::slot(i, info) || !_fans[i].used) continue;
    if (_fans[i].ip != info.ip || strcmp(_fans[i].model, info.model) != 0) {
      _fans[i].ip = info.ip;
      strncpy(_fans[i].model, info.model, sizeof(_fans[i].model) - 1);
      dirty = true;
    }
    FanBus::setEnabled(i, _fans[i].enabled);
  }
  if (dirty) saveFansToNVS();
}

void FanController::updateAutoRecovery() {
  const unsigned long now = millis();
  // Attempts made while the router was gone say nothing about the fan.
  const bool online = SystemState::isStationOnline();
  const bool regained = online && !_stationWasOnline;
  _stationWasOnline = online;
  for (uint8_t i = 0; i < MAX_FANS; ++i) {
    if (!_fans[i].used || !_fans[i].enabled) continue;
    if (regained) {
      _autoRecoveryAttempts[i] = 0;
      _autoRecoveryExhausted[i] = false;
      _lastAutoRecoveryAttemptMs[i] = 0;
#if HW_ENABLE_FAN_DYSON
      _locateDone[i] = false;
#endif
    }
    FanSlotView info;
    if (!FanBus::slot(i, info)) continue;
    const bool unhealthy = !info.ready || info.lastError != FanErr::OK;
    if (!unhealthy) {
      _unhealthyStreak[i] = 0;
      _softActive[i] = false;
      FanBus::setSoftActive(i, false);
      continue;
    }
    // A rejected credential does not heal by retrying; next try at boot or after re-adding.
    if (info.lastError == FanErr::AUTH) continue;
    if (_lastUnhealthyCheckMs[i] != 0 &&
        now - _lastUnhealthyCheckMs[i] < HW_FAN_AUTO_RECOVERY_CHECK_INTERVAL_MS) {
      continue;
    }
    _lastUnhealthyCheckMs[i] = now;
    if (_unhealthyStreak[i] < 255) _unhealthyStreak[i]++;
    if (_unhealthyStreak[i] >= 1 && _unhealthyStreak[i] < HW_FAN_AUTO_RECOVERY_UNHEALTHY_CHECKS) {
      _softActive[i] = true;
      FanBus::setSoftActive(i, true);
    }
    if (_unhealthyStreak[i] < HW_FAN_AUTO_RECOVERY_UNHEALTHY_CHECKS) continue;
    if (_autoRecoveryExhausted[i]) continue;
    if (_lastAutoRecoveryAttemptMs[i] != 0 &&
        now - _lastAutoRecoveryAttemptMs[i] < FAN_AUTO_RECOVERY_RETRY_INTERVAL_MS) {
      continue;
    }
    if (_autoRecoveryAttempts[i] >= HW_FAN_AUTO_RECOVERY_MAX_ATTEMPTS) {
      _autoRecoveryExhausted[i] = true;
      _autoRecoveryActive[i] = false;
      continue;
    }
    if (FanBus::connecting()) continue;
    _lastAutoRecoveryAttemptMs[i] = now;
    _autoRecoveryAttempts[i]++;
    _autoRecoveryActive[i] = true;
    startDiscoveryForIndex(i, true);
  }
}

#endif // HW_ENABLE_FANS
