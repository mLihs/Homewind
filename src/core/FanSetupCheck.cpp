/**
 * @file FanSetupCheck.cpp
 * @brief Connection check of new and changed fans in the fan setup mode
 */

#include "FanSetupCheck.h"
#include "../app/Config.h"

#if HW_ENABLE_FAN_SETUP

#include <Arduino.h>
#include <string.h>
#include "DebugLog.h"
#include "DysonLocator.h"
#include "FanBus.h"
#include "FanSetupDraft.h"
#include "FanSetupLogin.h"
#include "FanTypeDecision.h"
#include "../fansetup/FsBuf.h"

namespace FanSetupCheck {
namespace {

using fansetup::secureZero;
using namespace FanSetupDraft;

constexpr uint32_t kConnectMs = 15000;  // above the timeouts of both drivers
constexpr uint8_t kSlot = 0;            // the driver holds only the fan under check

enum Phase : uint8_t { IDLE, LOCATE, CONNECT };

CheckJob s_job;
Phase s_phase = IDLE;
uint32_t s_startMs = 0;
bool s_retried = false;
bool s_driverOn = false;
// Written by onEvent, which runs inside FanBus::update() in the loop task.
bool s_helloOk = false;
bool s_done = false;
bool s_connectDone = false;
Check s_result = CHECK_UNREACHABLE;

bool isDyson() {
  return s_job.type == hw::kFanTypeDyson;
}

void onEvent(const EventInfo& ev) {
  if (s_done) return;
  if (ev.type == EventType::CONNECT_DONE) {
    s_connectDone = true;
    s_done = true;
    return;
  }
  if (ev.fanIndex != kSlot) return;
  if (ev.type == EventType::FAN_READY) {
    s_helloOk = true;
    return;
  }
  if (isDyson()) {
    if (ev.type != EventType::CMD_DONE || ev.kind != CmdKind::HANDSHAKE) return;
    s_result = ev.ok ? CHECK_OK : ev.error == FanErr::AUTH ? CHECK_REJECTED : CHECK_UNREACHABLE;
    s_done = true;
    return;
  }
  // A Xiaomi answers the hello without the token; only the encrypted miIO.info proves the token.
  if (ev.type == EventType::FAN_INFO) {
    s_result = CHECK_OK;
    s_done = true;
  } else if (ev.type == EventType::FAN_ERROR) {
    s_result = s_helloOk ? CHECK_REJECTED : CHECK_UNREACHABLE;
    s_done = true;
  }
}

// The drivers' cancel() and clear() need a started driver.
void endDriver() {
  if (!s_driverOn) return;
  FanBus::cancel();
  FanBus::clear();  // zeroes the slot with the key
  FanBus::end();
  s_driverOn = false;
}

bool startConnect() {
  s_helloOk = s_done = s_connectDone = false;
  s_result = CHECK_UNREACHABLE;
  s_startMs = millis();
  s_phase = CONNECT;
  if (!FanBus::select(isDyson() ? FanDriverType::Dyson : FanDriverType::Xiaomi) || !FanBus::begin()) return false;
  s_driverOn = true;
  FanBus::setEventCallback(onEvent);
  FanBus::update();  // the Dyson driver takes its clock from update(); a connect before would time out at once
  if (isDyson()) {
    return FanBus::addDyson(kSlot, s_job.ip, s_job.id, s_job.product, s_job.secret) &&
           FanBus::handshake(kSlot) != CmdResult::REJECTED;
  }
  // Without a model the driver always asks miIO.info.
  return FanBus::add(kSlot, s_job.ip, s_job.secret) && FanBus::connect(1000);
}

const char* resultName(Check r) {
  switch (r) {
    case CHECK_OK: return "ok";
    case CHECK_REJECTED: return "key rejected";
    case CHECK_NO_IP: return "no IP found";
    default: return "unreachable";
  }
}

void finish(Check r) {
  endDriver();
  finishCheck(s_job, r);
  HW_DEBUG_PRINTF("[FanSetup] Check slot %u: %s\n", static_cast<unsigned>(s_job.slot) + 1, resultName(r));
  secureZero(&s_job, sizeof(s_job));
  s_phase = IDLE;
  FanSetupLogin::resume();
}

void connectOrFinish() {
  if (!startConnect()) finish(CHECK_UNREACHABLE);
}

Check connectResult() {
  if (s_connectDone) {
    // Ended without an event for the slot: a model means miIO.info was answered, so the token fits.
    FanSlotView v;
    if (FanBus::slot(kSlot, v) && v.model[0]) return CHECK_OK;
    return s_helloOk ? CHECK_REJECTED : CHECK_UNREACHABLE;
  }
  if (s_done) return s_result;
  return s_helloOk && !isDyson() ? CHECK_REJECTED : CHECK_UNREACHABLE;
}

}  // namespace

void loop(bool staOnline) {
  switch (s_phase) {
    case IDLE:
      if (!staOnline || !FanSetupDraft::checkPending() || !FanSetupLogin::pause()) return;
      if (!takeCheck(s_job)) {
        FanSetupLogin::resume();
        return;
      }
      s_retried = false;
      if (isDyson() && !s_job.ip[0]) {
        if (!DysonLocator::start(s_job.id)) return finish(CHECK_NO_IP);
        s_phase = LOCATE;
        return;
      }
      return connectOrFinish();

    case LOCATE: {
      IPAddress ip;
      const DysonLocator::Result r = DysonLocator::poll(ip);
      if (r == DysonLocator::Result::BUSY) return;
      if (r == DysonLocator::Result::NOT_FOUND) return finish(CHECK_NO_IP);
      strlcpy(s_job.ip, ip.toString().c_str(), sizeof(s_job.ip));
      setCheckIp(s_job);
      return connectOrFinish();
    }

    case CONNECT: {
      FanBus::update();
      if (!s_done && millis() - s_startMs < kConnectMs) return;
      const Check r = connectResult();
      // One lost UDP packet must not reject a Xiaomi token.
      if (r == CHECK_REJECTED && !isDyson() && !s_retried) {
        s_retried = true;
        endDriver();
        return connectOrFinish();
      }
      return finish(r);
    }
  }
}

bool busy() {
  return s_phase != IDLE;
}

void stop() {
  endDriver();
  // The slot does not stay "running"; unreachable is not stored without an accept.
  if (s_phase != IDLE) finishCheck(s_job, CHECK_UNREACHABLE);
  secureZero(&s_job, sizeof(s_job));
  s_phase = IDLE;
  FanSetupLogin::resume();
}

}  // namespace FanSetupCheck

#endif  // HW_ENABLE_FAN_SETUP
