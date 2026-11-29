#include "../app/Config.h"

#if HW_ENABLE_FANS

#include "FanBus.h"
#include <WiFiUdp.h>
#include <string.h>

#if HW_ENABLE_FAN_DYSON
#include <DysonFanAsync.h>
#include "DeviceIdentity.h"
#endif

namespace {

FanDriverType gType = FanDriverType::None;
WiFiUDP gUdp;
bool gBegun = false;

bool isXiaomi() {
  return gType == FanDriverType::Xiaomi;
}

#if HW_ENABLE_FAN_DYSON
bool isDyson() {
  return gType == FanDriverType::Dyson;
}
#else
constexpr bool isDyson() {
  return false;
}
#endif

}  // namespace

// DYSON(...) arguments must not contain top-level commas.
#if HW_ENABLE_FAN_DYSON
#define DYSON(stmt) stmt
#else
#define DYSON(stmt)
#endif

namespace FanBus {

bool select(FanDriverType type) {
  if (gBegun) return false;
  if (type == FanDriverType::Dyson && !HW_ENABLE_FAN_DYSON) return false;
  gType = type;
  return true;
}

FanDriverType selected() {
  return gType;
}

bool begin() {
  if (gBegun) return true;
  if (isXiaomi()) {
    if (!SmartMiFan::begin(gUdp)) return false;
  } else if (isDyson()) {
    DYSON({
      char prefix[3 + hw::kDeviceIdMax];
      memcpy(prefix, "hw-", 3);
      hw::formatDeviceId(prefix + 3, sizeof(prefix) - 3, ESP.getEfuseMac());
      if (!DysonFan::begin(prefix)) return false;
    })
  } else {
    return false;
  }
  gBegun = true;
  return true;
}

void end() {
  if (!gBegun) return;
  if (isXiaomi()) SmartMiFan::end();
  DYSON(if (isDyson()) DysonFan::end();)
  gBegun = false;
}

void update() {
  if (!gBegun) return;
  if (isXiaomi()) SmartMiFan::update();
  DYSON(if (isDyson()) DysonFan::update();)
}

void clear() {
  if (isXiaomi()) SmartMiFan::clear();
  DYSON(if (isDyson()) DysonFan::clear();)
}

void prepareForSleep(bool closeSocket) {
  if (isXiaomi()) SmartMiFan::prepareForSleep(closeSocket);
  DYSON(if (isDyson()) DysonFan::prepareForSleep(closeSocket);)
}

void setEventCallback(FanEventCallback cb) {
  if (isXiaomi()) SmartMiFan::setEventCallback(cb);
  DYSON(if (isDyson()) DysonFan::setEventCallback(cb);)
}

void setHandshakeTtl(uint32_t seconds) {
  if (isXiaomi()) SmartMiFan::setHandshakeTtl(seconds);
}

bool add(uint8_t index, const char* ipStr, const char* tokenHex, const char* model) {
  return isXiaomi() && SmartMiFan::add(index, ipStr, tokenHex, model);
}

#if HW_ENABLE_FAN_DYSON
bool addDyson(uint8_t index, const char* ipStr, const char* serial, const char* productType,
              const char* credential) {
  return isDyson() && DysonFan::add(index, ipStr, serial, productType, credential);
}

bool setIp(uint8_t index, const char* ipStr) {
  return isDyson() && DysonFan::setIp(index, ipStr);
}
#endif

bool remove(uint8_t index) {
  if (isXiaomi()) return SmartMiFan::remove(index);
  DYSON(if (isDyson()) return DysonFan::remove(index);)
  return false;
}

FanMask used() {
  if (isXiaomi()) return SmartMiFan::used();
  DYSON(if (isDyson()) return DysonFan::used();)
  return 0;
}

FanMask participating() {
  if (isXiaomi()) return SmartMiFan::participating();
  DYSON(if (isDyson()) return DysonFan::participating();)
  return 0;
}

bool slot(uint8_t index, FanSlotView& out) {
  if (isXiaomi()) {
    SmartMiFanInfo info;
    if (!SmartMiFan::info(index, info)) return false;
    out.ip = info.ip;
    strncpy(out.model, info.model, sizeof(out.model) - 1);
    out.model[sizeof(out.model) - 1] = '\0';
    out.ready = info.ready;
    out.used = info.used;
    out.lastError = miioToFanErr(info.lastError);
    out.participation = info.participation;
    return true;
  }
  DYSON(if (isDyson()) {
    DysonFanInfo info;
    if (!DysonFan::info(index, info) || !info.used) return false;
    out.ip = info.ip;
    strncpy(out.model, info.product, sizeof(out.model) - 1);
    out.model[sizeof(out.model) - 1] = '\0';
    out.ready = info.ready;
    out.used = info.used;
    out.lastError = info.lastError;
    out.participation = info.participation;
    return true;
  })
  return false;
}

size_t copyUsedSlots(FanSlotView* out, size_t cap) {
  if (!out || cap == 0) return 0;
  size_t n = 0;
  for (uint8_t i = 0; i < FAN_MAX_SLOTS && n < cap; ++i) {
    FanSlotView v;
    if (!slot(i, v) || !v.used) continue;
    out[n++] = v;
  }
  return n;
}

FanParticipationState participation(uint8_t index) {
  if (isXiaomi()) return SmartMiFan::participation(index);
  DYSON(if (isDyson()) return DysonFan::participation(index);)
  return FanParticipationState::INACTIVE;
}

bool connect(uint32_t discoveryMs) {
  if (isXiaomi()) return SmartMiFan::connect(discoveryMs);
  DYSON(if (isDyson()) return DysonFan::connect(discoveryMs);)
  return false;
}

bool discover(FanMask slots, uint32_t durationMs) {
  if (isXiaomi()) return SmartMiFan::discover(slots, durationMs);
  DYSON(if (isDyson()) return DysonFan::discover(slots, durationMs);)
  return false;
}

bool connecting() {
  if (isXiaomi()) return SmartMiFan::connecting();
  DYSON(if (isDyson()) return DysonFan::connecting();)
  return false;
}

bool discovering() {
  if (isXiaomi()) return SmartMiFan::discovering();
  DYSON(if (isDyson()) return DysonFan::discovering();)
  return false;
}

void cancel() {
  if (isXiaomi()) SmartMiFan::cancel();
  DYSON(if (isDyson()) DysonFan::cancel();)
}

void setEnabled(uint8_t index, bool enabled) {
  if (isXiaomi()) SmartMiFan::setEnabled(index, enabled);
  DYSON(if (isDyson()) DysonFan::setEnabled(index, enabled);)
}

void setSoftActive(uint8_t index, bool soft) {
  if (isXiaomi()) SmartMiFan::setSoftActive(index, soft);
  DYSON(if (isDyson()) DysonFan::setSoftActive(index, soft);)
}

CmdResult setPower(uint8_t index, bool on) {
  if (isXiaomi()) return SmartMiFan::setPower(index, on);
  DYSON(if (isDyson()) return DysonFan::setPower(index, on);)
  return CmdResult::REJECTED;
}

CmdResult setSpeed(uint8_t index, uint8_t pct) {
  if (isXiaomi()) return SmartMiFan::setSpeed(index, pct);
  DYSON(if (isDyson()) return DysonFan::setSpeed(index, pct);)
  return CmdResult::REJECTED;
}

CmdResult handshake(uint8_t index) {
  if (isXiaomi()) return SmartMiFan::handshake(index);
  DYSON(if (isDyson()) return DysonFan::handshake(index);)
  return CmdResult::REJECTED;
}

CmdAccept setPowerAll(bool on, Scope scope) {
  if (isXiaomi()) return SmartMiFan::setPowerAll(on, scope);
  DYSON(if (isDyson()) return DysonFan::setPowerAll(on, scope);)
  return CmdAccept{CmdResult::REJECTED, 0};
}

CmdAccept setSpeedAll(uint8_t pct, Scope scope) {
  if (isXiaomi()) return SmartMiFan::setSpeedAll(pct, scope);
  DYSON(if (isDyson()) return DysonFan::setSpeedAll(pct, scope);)
  return CmdAccept{CmdResult::REJECTED, 0};
}

bool commandPending() {
  if (isXiaomi()) return SmartMiFan::commandPending();
  DYSON(if (isDyson()) return DysonFan::commandPending();)
  return false;
}

bool commandPending(CmdKind kind) {
  if (isXiaomi()) return SmartMiFan::commandPending(kind);
  DYSON(if (isDyson()) return DysonFan::commandPending(kind);)
  return false;
}

}  // namespace FanBus

#undef DYSON

#endif  // HW_ENABLE_FANS
