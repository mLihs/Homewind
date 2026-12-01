/**
 * @file FanSetupLogin.cpp
 * @brief Cloud logins of the fan setup mode
 */

#include "FanSetupLogin.h"
#include "../app/Config.h"

#if HW_ENABLE_FAN_SETUP

#include <Arduino.h>
#include <atomic>
#include <ctype.h>
#include <new>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <mbedtls/platform.h>
#include "DebugLog.h"
#include "../fansetup/FsCrypto.h"
#include "../fansetup/FsDyson.h"
#include "../fansetup/FsXiaomi.h"
namespace FanSetupLogin {
namespace {

using namespace fansetup;

constexpr uint32_t kStackBytes = 16384;
constexpr uint32_t kCodeGapMs = 60000;          // between two Dyson code mails
constexpr uint32_t kLockMs = 30UL * 60UL * 1000UL;  // after a 429 from Dyson
constexpr uint32_t kManifestRetryMs = 1500;
constexpr uint32_t kCloseWaitMs = 20000;  // one request (15 s at most) plus margin, then the secrets are wiped anyway

enum Command : uint8_t { CMD_NONE, CMD_DYSON_CODE, CMD_DYSON_VERIFY, CMD_XIAOMI_START, CMD_XIAOMI_REGION };

// Inputs are written by a web handler only while the task is idle; the rest is guarded by s_lock.
// No pointers inside, so shutdown() can zero it whatever state the task is in.
struct Work {
  char email[128];
  char code[16];
  char password[128];
  char country[4];
  char culture[8];
  char region[8];

  char task[16];
  char msg[256];
  bool error;
  char qrUrl[512];
  char loginUrl[512];
  uint32_t qrStartMs;
  uint32_t qrTimeoutMs;
  char selftest[64];
  bool dysonCodeSent;
  bool codeRequested;
  uint32_t lastCodeMs;
  bool locked;
  uint32_t lockStartMs;

  XiaomiFanList xiaomi;
  size_t xiaomiShown;  // items below this index are complete
  DysonDeviceList dyson;
  size_t dysonShown;
};

Work* s_work = nullptr;
SemaphoreHandle_t s_lock = nullptr;
TaskHandle_t s_task = nullptr;
std::atomic<bool> s_busy{false};
std::atomic<bool> s_cancel{false};
std::atomic<bool> s_xiaomiLoggedIn{false};
volatile Command s_cmd = CMD_NONE;
uint32_t s_seq = 0;  // under s_lock; counts submitted commands so the page can tell its result from an older one
bool s_started = false;
bool s_closing = false;  // set under s_lock; no command is accepted afterwards
bool s_paused = false;   // set under s_lock once started; no command is accepted meanwhile
bool s_wiped = false;
uint32_t s_closeStartMs = 0;

// Login task only.
XiaomiSession* s_xiaomi = nullptr;
DysonSession* s_dyson = nullptr;

struct Lock {
  Lock() { xSemaphoreTake(s_lock, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(s_lock); }
};

void* allocLarge(size_t n) {
  void* p = psramFound() ? heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : nullptr;
  return p ? p : heap_caps_calloc(1, n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

template <typename T>
T* create() {
  void* p = allocLarge(sizeof(T));
  return p ? new (p) T() : nullptr;
}

template <typename T>
void destroy(T*& p) {
  if (!p) return;
  p->~T();
  heap_caps_free(p);
  p = nullptr;
}

void* psramCalloc(size_t n, size_t size) {
  void* p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

bool cancelled() {
  return s_cancel;
}

bool timeOk() {
  return time(nullptr) > 1700000000;
}

// Messages never contain secrets, so they may go to the log.
void setMsg(const char* task, bool error, const char* fmt, ...) {
  {
    Lock l;
    copyText(s_work->task, sizeof(s_work->task), task);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_work->msg, sizeof(s_work->msg), fmt, ap);
    va_end(ap);
    s_work->error = error;
  }
  HW_DEBUG_PRINTF("[FanSetup] %s: %s\n", task, s_work->msg);
}

uint32_t secondsSince(uint32_t t0) {
  return (millis() - t0) / 1000;
}

void runDysonCode() {
  if (!s_dyson) s_dyson = create<DysonSession>();
  if (!s_dyson) {
    setMsg("dyson_code", true, "Homewind is out of memory. Tap Done, then open Fan Setup again.");
    return;
  }
  s_dyson->stopRequested = cancelled;
  copyText(s_dyson->country, sizeof(s_dyson->country), s_work->country);
  copyText(s_dyson->culture, sizeof(s_dyson->culture), s_work->culture);
  setMsg("dyson_code", false, "Requesting code…");
  Fixed<192> err;
  const uint32_t t0 = millis();
  const int status = s_dyson->requestCode(s_work->email, err);
  {
    Lock l;
    s_work->codeRequested = true;
    s_work->lastCodeMs = millis();
    s_work->dysonCodeSent = status == 200;
    if (status == 429) {
      s_work->locked = true;
      s_work->lockStartMs = millis();
    }
  }
  if (status == 200) {
    setMsg("dyson_code", false, "Code sent by email (%lu s). Enter the code and your Dyson password.",
           static_cast<unsigned long>(secondsSince(t0)));
  } else {
    if (status == 429) setMsg("dyson_code", true, "Too many attempts. Try again in 30 minutes.");
    else setMsg("dyson_code", true, "%s", err.c_str());
  }
}

void runDysonVerify() {
  if (!s_dyson) {
    secureZero(s_work->password, sizeof(s_work->password));
    secureZero(s_work->code, sizeof(s_work->code));
    setMsg("dyson_login", true, "Request a code first");
    return;
  }
  setMsg("dyson_login", false, "Logging in…");
  Fixed<192> err;
  const uint32_t t0 = millis();
  int status = s_dyson->verify(s_work->email, s_work->code, s_work->password, err);
  secureZero(s_work->password, sizeof(s_work->password));
  secureZero(s_work->code, sizeof(s_work->code));
  if (status != 200) {
    setMsg("dyson_login", true, "%s", err.c_str());
    return;
  }
  setMsg("dyson_login", false, "Getting the device list…");
  {
    Lock l;
    s_work->dysonShown = 0;
    s_work->dyson.wipe();
  }
  if (s_cancel) {
    destroy(s_dyson);
    setMsg("dyson_login", true, "Login cancelled.");
    return;
  }
  status = s_dyson->manifest(s_work->dyson, err);
  if (status != 200 && !s_cancel) {  // the code is used up now, so try the list once more before giving up
    {
      Lock l;
      s_work->dyson.wipe();
    }
    err.clear();
    vTaskDelay(pdMS_TO_TICKS(kManifestRetryMs));
    status = s_dyson->manifest(s_work->dyson, err);
  }
  destroy(s_dyson);  // wipes the token
  size_t count;
  {
    Lock l;
    s_work->dysonShown = s_work->dyson.count;
    s_work->dysonCodeSent = false;
    count = s_work->dyson.count;
  }
  if (status == 200) {
    setMsg("dyson_login", false, "%u devices in %lu s", static_cast<unsigned>(count),
           static_cast<unsigned long>(secondsSince(t0)));
  } else {
    setMsg("dyson_login", true, "%s", err.c_str());
  }
}

void scanXiaomi(const char* region) {
  const bool all = strcmp(region, "auto") == 0;
  const int total = all ? 8 : 1;
  Fixed<192> notes;
  int seen = 0, refused = 0, network = 0;
  for (int k = 0; k < total && !s_cancel; k++) {
    const char* server = all ? kXiaomiServers[k] : region;
    setMsg("xiaomi_scan", false, "Searching region %d of %d…", k + 1, total);
    Fixed<192> regionErr;
    const XiaomiSession::RegionResult rr = s_xiaomi->fansOnServer(server, s_work->xiaomi, seen, regionErr);
    if (rr == XiaomiSession::REGION_REFUSED) refused++;
    if (rr == XiaomiSession::REGION_NETWORK) network++;
    if (!regionErr.empty()) {
      if (!notes.empty()) notes.add("; ");
      notes.add(regionErr);
    }
    Lock l;
    s_work->xiaomiShown = s_work->xiaomi.count;
  }
  size_t count;
  {
    Lock l;
    count = s_work->xiaomiShown;
  }
  if (refused == total) {
    destroy(s_xiaomi);
    s_xiaomiLoggedIn = false;
    setMsg("xiaomi_scan", true, all ? "Xiaomi rejected the login in all regions. Try again." : "Xiaomi rejected the login. Try again.");
    return;
  }
  if (network == total) {
    setMsg("xiaomi_scan", true, "Xiaomi is not reachable. Check the internet connection.");
    return;
  }
  Fixed<256> summary;
  summary.add("Found ").addUInt(count).add(count == 1 ? " fan (" : " fans (").addUInt(static_cast<unsigned>(seen)).add(" devices checked)");
  if (s_cancel) summary.add(". Search cancelled");
  if (count == 0 && !all) summary.add(". Nothing found in region ").add(region).add(", choose another region");
  if (!notes.empty()) summary.add(". ").add(notes);
  summary.add(".");
  setMsg("xiaomi_scan", false, "%s", summary.c_str());
}

void runXiaomiStart() {
  destroy(s_xiaomi);
  s_xiaomiLoggedIn = false;
  if (!timeOk()) {
    setMsg("xiaomi_qr", true, "Homewind's clock is not set yet. Try again in a moment.");
    return;
  }
  s_xiaomi = create<XiaomiSession>();
  XiaomiQr* qr = create<XiaomiQr>();
  if (!s_xiaomi || !qr) {
    destroy(s_xiaomi);
    destroy(qr);
    setMsg("xiaomi_qr", true, "Homewind is out of memory. Tap Done, then open Fan Setup again.");
    return;
  }
  s_xiaomi->stopRequested = cancelled;
  setMsg("xiaomi_qr", false, "Getting QR code…");
  Fixed<192> err;
  if (!s_xiaomi->start(*qr, err)) {
    destroy(s_xiaomi);
    destroy(qr);
    setMsg("xiaomi_qr", true, "%s", err.c_str());
    return;
  }
  const uint32_t timeoutMs = static_cast<uint32_t>(qr->timeoutS) * 1000UL;
  {
    Lock l;
    copyText(s_work->qrUrl, sizeof(s_work->qrUrl), qr->qrUrl);
    copyText(s_work->loginUrl, sizeof(s_work->loginUrl), qr->loginUrl);
    s_work->qrStartMs = millis();
    s_work->qrTimeoutMs = timeoutMs;
  }
  destroy(qr);
  setMsg("xiaomi_qr", false, "Scan the QR code with Mi Home and confirm.");

  XiaomiSession::PollResult pr = XiaomiSession::POLL_PENDING;
  const uint32_t pollStart = millis();
  while (pr == XiaomiSession::POLL_PENDING && !s_cancel && millis() - pollStart < timeoutMs) {
    const uint32_t t0 = millis();
    pr = s_xiaomi->pollLogin(err);
    // A long poll normally waits; a fast error answer must not turn into back-to-back TLS requests
    if (pr == XiaomiSession::POLL_PENDING && millis() - t0 < 1000) vTaskDelay(pdMS_TO_TICKS(1000));
  }
  {
    Lock l;
    s_work->qrUrl[0] = '\0';
    s_work->loginUrl[0] = '\0';
  }
  if (pr != XiaomiSession::POLL_DONE) {
    destroy(s_xiaomi);
    setMsg("xiaomi_qr", true, "%s", s_cancel ? "Login cancelled." : err.empty() ? "The QR code expired. Get a new one." : err.c_str());
    return;
  }
  setMsg("xiaomi_login", false, "Login confirmed. Getting access…");
  if (!s_xiaomi->fetchServiceToken(err)) {
    destroy(s_xiaomi);
    setMsg("xiaomi_login", true, "%s", err.c_str());
    return;
  }
  s_xiaomiLoggedIn = true;
  {
    Lock l;
    s_work->xiaomiShown = 0;
    s_work->xiaomi.wipe();
  }
  scanXiaomi(s_work->region);
}

void runXiaomiRegion() {
  if (!s_xiaomi) {
    setMsg("xiaomi_scan", true, "Log in to Xiaomi first");
    return;
  }
  scanXiaomi(s_work->region);
}

void taskMain(void*) {
  Fixed<64> selftest;
  cryptoSelfTest(selftest);
  {
    Lock l;
    copyText(s_work->selftest, sizeof(s_work->selftest), selftest.c_str());
  }
  HW_DEBUG_PRINTF("[FanSetup] Crypto self-test: %s\n", selftest.c_str());
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    switch (s_cmd) {
      case CMD_DYSON_CODE: runDysonCode(); break;
      case CMD_DYSON_VERIFY: runDysonVerify(); break;
      case CMD_XIAOMI_START: runXiaomiStart(); break;
      case CMD_XIAOMI_REGION: runXiaomiRegion(); break;
      default: break;
    }
    s_cmd = CMD_NONE;
    bool closing;
    {
      Lock l;
      s_work->task[0] = '\0';
      closing = s_closing;
    }
    // A command that outlived the close wait of shutdown() wipes what it brought in itself.
    if (closing) {
      destroy(s_xiaomi);
      destroy(s_dyson);
      s_xiaomiLoggedIn = false;
      Lock l;
      secureZero(s_work, sizeof(Work));
    }
    s_busy = false;
  }
}

void start() {
  s_started = true;
  s_lock = xSemaphoreCreateMutex();
  s_work = create<Work>();
  if (!s_lock || !s_work) {
    HW_DEBUG_PRINTLN("[FanSetup] Login: out of memory");
    return;
  }
  // TLS buffers to PSRAM; only here, normal mode keeps the internal allocator.
  if (psramFound()) mbedtls_platform_set_calloc_free(psramCalloc, heap_caps_free);
  BaseType_t ok;
  if (psramFound()) {
    ok = xTaskCreatePinnedToCoreWithCaps(taskMain, "fs_login", kStackBytes, nullptr, 1, &s_task, 1,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  } else {
    ok = xTaskCreatePinnedToCore(taskMain, "fs_login", kStackBytes, nullptr, 1, &s_task, 1);
  }
  if (ok != pdPASS) {
    s_task = nullptr;
    HW_DEBUG_PRINTLN("[FanSetup] Login: task not started");
    return;
  }
  configTime(0, 0, "pool.ntp.org", "time.cloudflare.com");
}

bool ready() {
  return s_task && s_work && !s_closing;
}

// Caller holds s_lock and has copied the inputs.
Result submit(Command cmd) {
  s_cmd = cmd;
  s_cancel = false;
  s_busy = true;
  ++s_seq;
  xTaskNotifyGive(s_task);
  return OK;
}

bool validText(const char* s, size_t minLen, size_t maxLen) {
  const size_t n = strnlen(s, maxLen + 1);
  if (n < minLen || n > maxLen) return false;
  for (size_t i = 0; i < n; ++i) {
    if (static_cast<unsigned char>(s[i]) < 0x20) return false;
  }
  return true;
}

bool validRegion(const char* r) {
  return strcmp(r, "auto") == 0 || xiaomiServerKnown(r);
}

uint32_t leftS(uint32_t startMs, uint32_t periodMs) {
  const uint32_t passed = millis() - startMs;
  return passed >= periodMs ? 0 : (periodMs - passed + 999) / 1000;
}

}  // namespace

void addJsonString(String& o, const char* s) {
  o += '"';
  for (; *s; ++s) {
    const unsigned char c = static_cast<unsigned char>(*s);
    if (c == '"' || c == '\\') {
      o += '\\';
      o += static_cast<char>(c);
    } else if (c < 0x20) {
      char esc[7];
      snprintf(esc, sizeof(esc), "\\u%04x", c);
      o += esc;
    } else {
      o += static_cast<char>(c);
    }
  }
  o += '"';
}

void loop(bool staOnline) {
  if (!s_started && staOnline) start();
}

bool shutdown() {
  if (!s_work || !s_lock || s_wiped) return true;
  if (!s_closing) {
    Lock l;
    s_closing = true;
    s_cancel = true;
    s_closeStartMs = millis();
  }
  // Every step of the task ends within its HTTP timeout and checks s_cancel in between.
  if (s_busy && millis() - s_closeStartMs < kCloseWaitMs) return false;
  // The sessions belong to a still running task; it wipes them itself when its command ends.
  if (!s_busy) {
    if (s_xiaomi) s_xiaomi->wipeSecrets();
    if (s_dyson) s_dyson->wipeSecrets();
  }
  Lock l;
  secureZero(s_work, sizeof(Work));
  s_wiped = true;
  return true;
}

Result dysonCode(const char* email, const char* country, const char* culture, uint32_t& waitS) {
  waitS = 0;
  if (!ready()) return NOT_READY;
  if (!validText(email, 3, sizeof(Work::email) - 1) || !strchr(email, '@')) return BAD_INPUT;
  if (*country && (strlen(country) != 2 || !isupper(country[0]) || !isupper(country[1]))) return BAD_INPUT;
  if (*culture && (strlen(culture) != 5 || culture[2] != '-' || !validText(culture, 5, 5))) return BAD_INPUT;
  Lock l;
  if (s_closing) return NOT_READY;
  if (s_busy) return BUSY;
  if (s_paused) return PAUSED;
  if (s_work->locked) {
    waitS = leftS(s_work->lockStartMs, kLockMs);
    if (waitS) return WAIT;
    s_work->locked = false;
  }
  if (s_work->codeRequested) {
    waitS = leftS(s_work->lastCodeMs, kCodeGapMs);
    if (waitS) return WAIT;
  }
  copyText(s_work->email, sizeof(s_work->email), email);
  copyText(s_work->country, sizeof(s_work->country), *country ? country : "DE");
  copyText(s_work->culture, sizeof(s_work->culture), *culture ? culture : "de-DE");
  return submit(CMD_DYSON_CODE);
}

Result dysonVerify(const char* code, const char* password) {
  if (!ready()) return NOT_READY;
  if (!validText(code, 4, sizeof(Work::code) - 1) || !validText(password, 1, sizeof(Work::password) - 1)) return BAD_INPUT;
  Lock l;
  if (s_closing) return NOT_READY;
  if (s_busy) return BUSY;
  if (s_paused) return PAUSED;
  if (!s_work->dysonCodeSent) return NOT_READY;
  copyText(s_work->code, sizeof(s_work->code), code);
  copyText(s_work->password, sizeof(s_work->password), password);
  return submit(CMD_DYSON_VERIFY);
}

Result xiaomiStart(const char* region) {
  if (!ready()) return NOT_READY;
  if (!validRegion(region)) return BAD_INPUT;
  if (!timeOk()) return NOT_READY;
  Lock l;
  if (s_closing) return NOT_READY;
  if (s_busy) return BUSY;
  if (s_paused) return PAUSED;
  copyText(s_work->region, sizeof(s_work->region), region);
  return submit(CMD_XIAOMI_START);
}

Result xiaomiRegion(const char* region) {
  if (!ready()) return NOT_READY;
  if (!validRegion(region)) return BAD_INPUT;
  Lock l;
  if (s_closing) return NOT_READY;
  if (s_busy) return BUSY;
  if (s_paused) return PAUSED;
  if (!s_xiaomiLoggedIn) return NOT_READY;
  copyText(s_work->region, sizeof(s_work->region), region);
  return submit(CMD_XIAOMI_REGION);
}

void cancel() {
  s_cancel = true;
}

bool busy() {
  return s_busy;
}

bool pause() {
  if (!s_lock) {
    s_paused = true;  // the task is not started yet; start() runs in this task too
    return true;
  }
  Lock l;
  if (s_busy) return false;
  s_paused = true;
  return true;
}

void resume() {
  if (!s_lock) {
    s_paused = false;
    return;
  }
  Lock l;
  s_paused = false;
}

bool copyXiaomi(size_t i, const char* did, XiaomiFan& out) {
  if (!ready()) return false;
  Lock l;
  if (i >= s_work->xiaomiShown || (did && strcmp(s_work->xiaomi.items[i].did, did) != 0)) return false;
  out = s_work->xiaomi.items[i];
  return true;
}

bool copyDyson(size_t i, const char* serial, DysonDevice& out) {
  if (!ready()) return false;
  Lock l;
  if (i >= s_work->dysonShown || (serial && strcmp(s_work->dyson.items[i].serial, serial) != 0)) return false;
  out = s_work->dyson.items[i];
  return true;
}

void appendState(String& o) {
  if (!ready()) {
    o += "{\"ready\":false,\"time_ok\":";
    o += timeOk() ? "true}" : "false}";
    return;
  }
  Lock l;
  const Work& w = *s_work;
  o += "{\"ready\":true,\"busy\":";
  o += s_busy ? "true" : "false";
  o += ",\"seq\":";
  o += static_cast<unsigned>(s_seq);
  o += ",\"task\":";
  addJsonString(o, w.task);
  o += ",\"msg\":";
  addJsonString(o, w.msg);
  o += ",\"error\":";
  o += w.error ? "true" : "false";
  o += ",\"time_ok\":";
  o += timeOk() ? "true" : "false";
  o += ",\"selftest\":";
  addJsonString(o, w.selftest);
  o += ",\"stack_free\":";
  o += static_cast<unsigned>(uxTaskGetStackHighWaterMark(s_task));
  if (w.qrUrl[0]) {
    o += ",\"qr\":";
    addJsonString(o, w.qrUrl);
    o += ",\"login_url\":";
    addJsonString(o, w.loginUrl);
    o += ",\"qr_left_s\":";
    o += leftS(w.qrStartMs, w.qrTimeoutMs);
  }
  uint32_t wait = w.locked ? leftS(w.lockStartMs, kLockMs) : 0;
  if (!wait && w.codeRequested) wait = leftS(w.lastCodeMs, kCodeGapMs);
  o += ",\"dyson_code_sent\":";
  o += w.dysonCodeSent ? "true" : "false";
  o += ",\"dyson_wait_s\":";
  o += wait;
  o += ",\"xiaomi_logged_in\":";
  o += s_xiaomiLoggedIn ? "true" : "false";
  o += ",\"dyson\":[";
  for (size_t i = 0; i < w.dysonShown; ++i) {
    const DysonDevice& d = w.dyson.items[i];
    if (i) o += ',';
    o += "{\"i\":";
    o += static_cast<unsigned>(i);
    o += ",\"name\":";
    addJsonString(o, d.name);
    o += ",\"model\":";
    addJsonString(o, d.model);
    o += ",\"serial\":";
    addJsonString(o, d.serial);
    o += ",\"mqtt_type\":";
    addJsonString(o, d.mqttType);
    o += ",\"support\":\"";
    o += dysonSupportName(d.support);
    o += "\",\"cred_len\":";
    o += static_cast<unsigned>(strlen(d.credential));
    o += '}';
  }
  o += "],\"xiaomi\":[";
  for (size_t i = 0; i < w.xiaomiShown; ++i) {
    const XiaomiFan& f = w.xiaomi.items[i];
    if (i) o += ',';
    o += "{\"i\":";
    o += static_cast<unsigned>(i);
    o += ",\"did\":";
    addJsonString(o, f.did);
    o += ",\"name\":";
    addJsonString(o, f.name);
    o += ",\"model\":";
    addJsonString(o, f.model);
    o += ",\"ip\":";
    addJsonString(o, f.ip);
    o += ",\"server\":";
    addJsonString(o, f.server);
    o += ",\"online\":";
    o += f.online ? "true}" : "false}";
  }
  o += "],\"xiaomi_full\":";
  o += w.xiaomi.full ? "true}" : "false}";
}

}  // namespace FanSetupLogin

#endif  // HW_ENABLE_FAN_SETUP
