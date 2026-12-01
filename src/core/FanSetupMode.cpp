/**
 * @file FanSetupMode.cpp
 * @brief Fan setup mode lifecycle
 */

#include "FanSetupMode.h"
#include "../app/Config.h"

#if HW_ENABLE_FAN_SETUP

#include <Arduino.h>
#include <atomic>
#include <string.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_system.h>
#include "../fansetup/FsBuf.h"
#include "Crc16.h"
#include "DebugLog.h"
#include "FanSetupCheck.h"
#include "FanSetupDraft.h"
#include "FanSetupLogin.h"
#include "MaintenanceMode.h"

namespace FanSetupMode {
namespace {

struct BootRequest {
  uint32_t magic;
  uint8_t token[16];
  uint16_t crc;
  uint8_t fanType;
  uint8_t open;
};
constexpr uint32_t kRequestMagic = 0x48574653;  // "HWFS"

RTC_NOINIT_ATTR BootRequest s_rtcRequest;

// How the mode ended, for the next boot.
struct EndReport {
  uint32_t magic;
  uint8_t result;
  uint8_t inverted;
};
constexpr uint32_t kReportMagic = 0x48574645;  // "HWFE"

RTC_NOINIT_ATTR EndReport s_rtcReport;

Result s_lastResult = RESULT_NONE;
bool s_active = false;
uint8_t s_fanType = 0;
std::atomic<uint8_t> s_open{kOpenNone};
uint8_t s_token[16];
std::atomic<bool> s_tokenValid{false};
uint8_t s_session[16];
std::atomic<bool> s_sessionOpen{false};
std::atomic<bool> s_enterRequested{false};
std::atomic<bool> s_exitRequested{false};
std::atomic<bool> s_saveFailed{false};
bool s_wrote = false;  // loop task
std::atomic<bool> s_ending{false};
std::atomic<uint32_t> s_lastActivityMs{0};
uint32_t s_lastStaMs = 0;

uint16_t requestCrc(const BootRequest& r) {
  uint8_t buf[sizeof(r.magic) + sizeof(r.token) + sizeof(r.fanType) + sizeof(r.open)];
  memcpy(buf, &r.magic, sizeof(r.magic));
  memcpy(buf + sizeof(r.magic), r.token, sizeof(r.token));
  buf[sizeof(buf) - 2] = r.fanType;
  buf[sizeof(buf) - 1] = r.open;
  return Crc16::calcCRC16(buf, sizeof(buf));
}

void toHex(const uint8_t* in, size_t n, char* out) {
  static const char kHex[] = "0123456789abcdef";
  for (size_t i = 0; i < n; ++i) {
    out[2 * i] = kHex[in[i] >> 4];
    out[2 * i + 1] = kHex[in[i] & 0x0f];
  }
  out[2 * n] = '\0';
}

int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Constant time over the full length; false on any malformed input.
bool hexEquals(const char* hex, const uint8_t* bytes, size_t n) {
  if (!hex || strnlen(hex, 2 * n + 1) != 2 * n) return false;
  uint8_t diff = 0;
  bool valid = true;
  for (size_t i = 0; i < n; ++i) {
    const int hi = hexNibble(hex[2 * i]);
    const int lo = hexNibble(hex[2 * i + 1]);
    valid &= hi >= 0 && lo >= 0;
    diff |= static_cast<uint8_t>(((hi << 4) | lo) ^ bytes[i]);
  }
  return valid && diff == 0;
}

// A restart keeps RAM and PSRAM: a cloud request that outlived the close wait, and esp_http_client
// (URL, headers, buffers freed without zeroing), may have left secrets there. Takes every free
// block once, zeroes it and frees it again; only before any other task runs.
void wipeFree(uint32_t caps) {
  void* head = nullptr;
  for (;;) {
    const size_t n = heap_caps_get_largest_free_block(caps);
    if (n < sizeof(void*)) break;
    void* p = heap_caps_malloc(n, caps);
    if (!p) break;
    fansetup::secureZero(p, n);
    *static_cast<void**>(p) = head;
    head = p;
  }
  while (head) {
    void* next = *static_cast<void**>(head);
    heap_caps_free(head);
    head = next;
  }
}

}  // namespace

void captureBoot() {
  // Only a software restart carries the request; a panic or power cycle boots normally.
  const esp_reset_reason_t reason = esp_reset_reason();
  const bool sw = reason == ESP_RST_SW;
  // The report is set when the mode starts, so a crash in the mode also leads to the wipe
  if (reason != ESP_RST_POWERON && s_rtcReport.magic == kReportMagic && s_rtcReport.result == static_cast<uint8_t>(~s_rtcReport.inverted) &&
      s_rtcReport.result <= RESULT_FAILED) {
    s_lastResult = static_cast<Result>(s_rtcReport.result);
  }
  memset(&s_rtcReport, 0, sizeof(s_rtcReport));
  if (s_lastResult != RESULT_NONE) {
    wipeFree(MALLOC_CAP_SPIRAM);
    wipeFree(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  }
  if (sw && s_rtcRequest.magic == kRequestMagic &&
      s_rtcRequest.crc == requestCrc(s_rtcRequest)) {
    memcpy(s_token, s_rtcRequest.token, sizeof(s_token));
    s_fanType = s_rtcRequest.fanType;
    s_open = s_rtcRequest.open;
    s_tokenValid = true;
    s_active = true;
    s_lastActivityMs = millis();
    s_rtcReport = {kReportMagic, static_cast<uint8_t>(RESULT_ENDED), static_cast<uint8_t>(~RESULT_ENDED)};
    HW_DEBUG_PRINTLN("[FanSetup] Boot into fan setup mode");
  }
  memset(&s_rtcRequest, 0, sizeof(s_rtcRequest));
}

bool active() {
  return s_active;
}

Result lastResult() {
  return s_lastResult;
}

uint8_t fanType() {
  return s_fanType;
}

uint8_t takeOpen() {
  return s_open.exchange(kOpenNone);
}

bool arm(char* tokenHex, size_t len, uint8_t type, uint8_t open) {
  if (s_active || !tokenHex || len < kTokenHexLen + 1) return false;
  BootRequest r = {};
  r.magic = kRequestMagic;
  r.fanType = type;
  r.open = open;
  esp_fill_random(r.token, sizeof(r.token));
  r.crc = requestCrc(r);
  s_rtcRequest = r;
  toHex(r.token, sizeof(r.token), tokenHex);
  memset(&r, 0, sizeof(r));
  return true;
}

void disarm() {
  memset(&s_rtcRequest, 0, sizeof(s_rtcRequest));
}

bool requestEnter() {
  return !s_active && !s_enterRequested.exchange(true);
}

bool enterPending() {
  return s_enterRequested;
}

bool openSession(const char* tokenHex, char* sessionHex, size_t len) {
  if (!s_active || !sessionHex || len < kSessionHexLen + 1) return false;
  if (!s_tokenValid || !hexEquals(tokenHex, s_token, sizeof(s_token))) return false;
  s_tokenValid = false;
  memset(s_token, 0, sizeof(s_token));
  esp_fill_random(s_session, sizeof(s_session));
  toHex(s_session, sizeof(s_session), sessionHex);
  s_sessionOpen = true;
  s_lastActivityMs = millis();
  return true;
}

bool sessionMatches(const char* sessionHex) {
  return s_sessionOpen && hexEquals(sessionHex, s_session, sizeof(s_session));
}

void noteActivity() {
  s_lastActivityMs = millis();
}

uint32_t idleLeftMs() {
  // Read the stamp before millis(): a web handler may renew it in between.
  const uint32_t last = s_lastActivityMs;
  const uint32_t idle = millis() - last;
  return idle >= HW_FAN_SETUP_IDLE_MS ? 0 : HW_FAN_SETUP_IDLE_MS - idle;
}

void requestExit() {
  s_exitRequested = true;
}

bool saveFailed() {
  return s_saveFailed;
}

namespace {

// Loop task. The RTC report follows, so a crash after a stored change still reports it.
void commitReady() {
  if (s_saveFailed) return;
  switch (FanSetupDraft::commit()) {
    case FanSetupDraft::SAVE_WRITTEN:
      s_wrote = true;
      s_rtcReport = {kReportMagic, static_cast<uint8_t>(RESULT_SAVED), static_cast<uint8_t>(~RESULT_SAVED)};
      HW_DEBUG_PRINTLN("[FanSetup] Fans stored");
      break;
    case FanSetupDraft::SAVE_FAILED:
      s_saveFailed = true;
      s_rtcReport = {kReportMagic, static_cast<uint8_t>(RESULT_FAILED), static_cast<uint8_t>(~RESULT_FAILED)};
      HW_ERROR_PRINTLN("[FanSetup] Storing the fans failed");
      break;
    default:
      break;
  }
}

}  // namespace

void loop(bool staOnline, bool apActive) {
  if (!s_active) return;
  // Without BLE and fans nothing in loop() blocks. The login task on this core can inherit a
  // high priority through the lwIP lock, but it only gets scheduled when this task yields.
  vTaskDelay(1);
  const uint32_t now = millis();
  if (staOnline) s_lastStaMs = now;
  FanSetupDraft::begin(s_fanType);
  if (!s_ending) {
    FanSetupLogin::loop(staOnline);
    FanSetupCheck::loop(staOnline);
    // No NVS write while a cloud request or a check runs
    if (!FanSetupLogin::busy() && !FanSetupCheck::busy() && FanSetupDraft::commitPending()) commitReady();
  }
  // A QR code waiting for the phone, a running region scan or a fan check is no idle session.
  if (FanSetupLogin::busy() || FanSetupCheck::busy()) noteActivity();
  const char* why = nullptr;
  if (s_exitRequested) {
    why = "done";
  } else if (apActive) {
    why = "access point";
  } else if (!staOnline && now - s_lastStaMs >= HW_FAN_SETUP_WIFI_MS) {
    why = "no WiFi";
  } else if (idleLeftMs() == 0) {
    why = "idle";
  }
  static bool s_done = false;
  if (!why && !s_ending) return;
  if (!s_ending) {
    s_ending = true;
    HW_DEBUG_PRINTF("[FanSetup] End (%s), restarting into normal mode\n", why);
    FanSetupCheck::stop();
    FanSetupDraft::freeze();
  }
  // The last write only once the login task is idle and its secrets are wiped, or its close wait ran out.
  if (s_done || !FanSetupLogin::shutdown()) return;
  s_done = true;
  commitReady();
  const Result result = s_saveFailed ? RESULT_FAILED
                        : s_wrote    ? RESULT_SAVED
                        : s_exitRequested ? RESULT_UNCHANGED
                                          : RESULT_ENDED;
  s_rtcReport = {kReportMagic, static_cast<uint8_t>(result), static_cast<uint8_t>(~result)};
  FanSetupDraft::wipe();
  MaintenanceMode::requestRestart();
}

}  // namespace FanSetupMode

#endif  // HW_ENABLE_FAN_SETUP
