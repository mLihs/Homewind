// Homewind fan setup prototype (concept FAN_SETUP_MODE_CONCEPT.md, step S0).
// Does one thing: read the fan data from the Xiaomi and the Dyson cloud, with a plain web page.
// No BLE, no fans, no display, nothing is stored. Heap figures go to Serial and to the page.
#include <Arduino.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <time.h>

#include <string>
#include <vector>

#include "proto_crypto.h"
#include "proto_dyson.h"
#include "proto_json.h"
#include "proto_page.h"
#include "proto_xiaomi.h"
#include "secrets.h"

using namespace proto;

static const uint32_t kWorkerStackBytes = 16384;

enum Command { CMD_NONE, CMD_DYSON_CODE, CMD_DYSON_VERIFY, CMD_XIAOMI };

struct DysonRow {
  std::string name, model, serial, mqttType, support;
  size_t credLen;
};
struct XiaomiRow {
  std::string name, model, ip, server, token;  // token is already shortened
  bool online;
};

// Everything the page shows. Guarded by gLock.
static SemaphoreHandle_t gLock;
static bool gBusy = false, gError = false;
static std::string gPhase = "bereit", gMsg, gQrUrl, gLoginUrl, gSelfTest = "?";
static std::vector<DysonRow> gDyson;
static std::vector<XiaomiRow> gXiaomi;
static std::vector<std::string> gLog;

// Input for the worker. Fixed buffers so the secrets can be overwritten afterwards.
static char gEmail[128], gCode[16], gPassword[128], gCountry[4], gCulture[8], gUserAgent[64];
static char gRegion[8] = "auto";  // "auto" = all regions one after the other, else one server code
static volatile Command gCommand = CMD_NONE;
static volatile bool gCancel = false;
static TaskHandle_t gWorker = nullptr;
static DysonSession gDysonSession;  // keeps the challenge between "code" and "verify"

// Lowest values seen since the last heapMark(), sampled from loop().
static volatile uint32_t gPhaseMinFree = UINT32_MAX, gPhaseMinLargest = UINT32_MAX;

static WebServer server(80);

static uint32_t heapFree() { return (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL); }
static uint32_t heapLargest() { return (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL); }
static uint32_t heapMinEver() { return (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL); }

static void sampleHeap() {
  uint32_t f = heapFree(), l = heapLargest();
  if (f < gPhaseMinFree) gPhaseMinFree = f;
  if (l < gPhaseMinLargest) gPhaseMinLargest = l;
}

// One line of measurements; also resets the per-phase minimums.
static void heapMark(const char* label) {
  sampleHeap();
  char line[200];
  snprintf(line, sizeof line, "[heap] %-22s free=%6u largest=%6u phaseMinFree=%6u phaseMinLargest=%6u minEver=%6u psram=%u stackFree=%u t=%lu",
           label, (unsigned)heapFree(), (unsigned)heapLargest(), (unsigned)gPhaseMinFree, (unsigned)gPhaseMinLargest,
           (unsigned)heapMinEver(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           (unsigned)(gWorker ? uxTaskGetStackHighWaterMark(gWorker) : 0), (unsigned long)millis());
  Serial.println(line);
  xSemaphoreTake(gLock, portMAX_DELAY);
  if (gLog.size() >= 40) gLog.erase(gLog.begin());
  gLog.push_back(line);
  xSemaphoreGive(gLock);
  gPhaseMinFree = UINT32_MAX;
  gPhaseMinLargest = UINT32_MAX;
}

static void setStatus(const char* phase, const std::string& msg, bool error = false) {
  xSemaphoreTake(gLock, portMAX_DELAY);
  gPhase = phase;
  gMsg = msg;
  gError = error;
  xSemaphoreGive(gLock);
  Serial.printf("[state] %s%s%s\n", phase, msg.empty() ? "" : ": ", msg.c_str());  // messages never contain secrets
}

static bool timeIsSet() { return time(nullptr) > 1700000000; }

static std::string shortToken(const std::string& t) {
  return t.size() >= 12 ? t.substr(0, 4) + "…" + t.substr(t.size() - 4) : std::string("?");
}

// ---- worker: all cloud calls run here, never in a web handler --------------------------------

static void runDysonCode() {
  setStatus("Dyson", "fordere Code an …");
  heapMark("dyson code: start");
  gDysonSession.country = gCountry;
  gDysonSession.culture = gCulture;
  gDysonSession.userAgent = gUserAgent;
  std::string err;
  uint32_t t0 = millis();
  int status = gDysonSession.requestCode(std::string(gEmail), err);
  heapMark("dyson code: done");
  if (status == 200) {
    setStatus("Dyson", "Code ist unterwegs (" + std::to_string((millis() - t0) / 1000) + " s). Code und Passwort eingeben.");
  } else {
    setStatus("Dyson", err, true);
  }
}

static void runDysonVerify() {
  setStatus("Dyson", "melde an …");
  heapMark("dyson verify: start");
  std::string err;
  uint32_t t0 = millis();
  std::string email(gEmail), code(gCode), password(gPassword);
  secureZero(gPassword, sizeof gPassword);
  secureZero(gCode, sizeof gCode);
  int status = gDysonSession.verify(email, code, password, err);
  wipe(code);
  wipe(password);
  heapMark("dyson verify: done");
  if (status != 200) {
    setStatus("Dyson", err, true);
    return;
  }
  setStatus("Dyson", "hole Geräteliste …");
  std::vector<DysonDevice> devices;
  status = gDysonSession.manifest(devices, err);
  if (status != 200) {  // the code is used up now, so try the list once more before giving up
    devices.clear();
    err.clear();
    delay(1500);
    status = gDysonSession.manifest(devices, err);
  }
  heapMark("dyson manifest: done");
  std::vector<DysonRow> rows;
  for (size_t k = 0; k < devices.size(); k++) {
    DysonRow r;
    r.name = devices[k].name;
    r.model = devices[k].model;
    r.serial = devices[k].serial;
    r.mqttType = devices[k].mqttType;
    r.support = devices[k].support;
    r.credLen = devices[k].credential.size();
    rows.push_back(r);
    wipe(devices[k].credential);  // the page only gets the length
  }
  gDysonSession.wipeSecrets();
  xSemaphoreTake(gLock, portMAX_DELAY);
  gDyson = rows;
  xSemaphoreGive(gLock);
  if (status == 200) {
    setStatus("Dyson", std::to_string(rows.size()) + " Geräte in " + std::to_string((millis() - t0) / 1000) + " s");
  } else {
    setStatus("Dyson", err, true);
  }
}

static void runXiaomi() {
  if (!timeIsSet()) {
    setStatus("Xiaomi", "Uhrzeit fehlt noch (SNTP). Ohne Uhrzeit lehnt Xiaomi die Signatur ab.", true);
    return;
  }
  setStatus("Xiaomi", "hole QR-Code …");
  heapMark("xiaomi: start");
  XiaomiSession x;
  XiaomiQr qr;
  std::string err;
  uint32_t t0 = millis();
  if (!x.start(qr, err)) {
    heapMark("xiaomi qr: failed");
    setStatus("Xiaomi", err, true);
    return;
  }
  heapMark("xiaomi qr: shown");
  xSemaphoreTake(gLock, portMAX_DELAY);
  gQrUrl = qr.qrUrl;
  gLoginUrl = qr.loginUrl;
  xSemaphoreGive(gLock);
  setStatus("Xiaomi", "QR-Code mit Mi Home scannen und bestätigen (" + std::to_string(qr.timeoutS) + " s Zeit)");

  XiaomiSession::PollResult pr = XiaomiSession::POLL_PENDING;
  const uint32_t pollStart = millis();
  int polls = 0;
  while (pr == XiaomiSession::POLL_PENDING && !gCancel && millis() - pollStart < (uint32_t)qr.timeoutS * 1000UL) {
    pr = x.pollLogin(err);
    polls++;
  }
  heapMark("xiaomi poll: end");
  xSemaphoreTake(gLock, portMAX_DELAY);
  gQrUrl.clear();
  gLoginUrl.clear();
  xSemaphoreGive(gLock);
  if (pr != XiaomiSession::POLL_DONE) {
    setStatus("Xiaomi", gCancel ? "abgebrochen" : err.empty() ? "QR-Code abgelaufen" : err, true);
    return;
  }
  setStatus("Xiaomi", "bestätigt nach " + std::to_string(polls) + " Abfragen, hole Zugang …");
  if (!x.fetchServiceToken(err)) {
    heapMark("xiaomi token: failed");
    setStatus("Xiaomi", err, true);
    return;
  }
  heapMark("xiaomi token: done");

  // "auto" walks through all regions, Europe first; a chosen region is a single call (3-7 s instead of ~40 s).
  const bool all = strcmp(gRegion, "auto") == 0;
  const int total = all ? 8 : 1;
  std::vector<XiaomiFan> fans;
  std::vector<XiaomiRow> rows;
  std::string notes;
  int seen = 0, refused = 0, network = 0;
  for (int k = 0; k < total && !gCancel; k++) {
    const char* region = all ? kXiaomiServers[k] : gRegion;
    setStatus("Xiaomi", std::string("Region ") + region + " (" + std::to_string(k + 1) + "/" + std::to_string(total) + ") …");
    std::string regionErr;
    XiaomiSession::RegionResult rr = x.fansOnServer(region, fans, seen, regionErr);
    if (rr == XiaomiSession::REGION_REFUSED) refused++;
    if (rr == XiaomiSession::REGION_NETWORK) network++;
    if (!regionErr.empty()) notes += (notes.empty() ? "" : "; ") + regionErr;
    char label[32];
    snprintf(label, sizeof label, "xiaomi region %s", region);
    heapMark(label);
    // Show what is there so far; the tokens leave this task only shortened.
    for (size_t f = rows.size(); f < fans.size(); f++) {
      XiaomiRow r;
      r.name = fans[f].name;
      r.model = fans[f].model;
      r.ip = fans[f].ip;
      r.server = fans[f].server;
      r.token = shortToken(fans[f].token);
      r.online = fans[f].online;
      rows.push_back(r);
    }
    xSemaphoreTake(gLock, portMAX_DELAY);
    gXiaomi = rows;
    xSemaphoreGive(gLock);
  }
  x.wipeSecrets();
  for (size_t k = 0; k < fans.size(); k++) wipe(fans[k].token);
  std::string summary = std::to_string(rows.size()) + " Lüfter unter " + std::to_string(seen) + " Geräten in " +
                        std::to_string((millis() - t0) / 1000) + " s";
  if (refused == total) summary = all ? "Xiaomi hat die Anmeldung in allen Regionen abgelehnt" : "Xiaomi hat die Anmeldung abgelehnt";
  else if (network == total) summary = "keine Verbindung zu Xiaomi";
  else if (rows.empty() && !all) summary += std::string(" · in Region ") + gRegion + " nichts gefunden, andere Region oder Automatisch wählen";
  if (!notes.empty()) summary += " · " + notes;
  setStatus("Xiaomi", summary, refused == total || network == total);
}

static void workerTask(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    Command cmd = gCommand;
    gCancel = false;
    if (cmd == CMD_DYSON_CODE) runDysonCode();
    else if (cmd == CMD_DYSON_VERIFY) runDysonVerify();
    else if (cmd == CMD_XIAOMI) runXiaomi();
    heapMark("idle after task");
    gCommand = CMD_NONE;
    xSemaphoreTake(gLock, portMAX_DELAY);
    gBusy = false;
    xSemaphoreGive(gLock);
  }
}

// ---- web ---------------------------------------------------------------------------------------

static void copyArg(const char* name, char* out, size_t size) {
  String v = server.arg(name);
  strlcpy(out, v.c_str(), size);
}

// Only requests from our own page: a foreign site cannot set this header without CORS.
static bool allowed() {
  if (server.header("X-Homewind") == "1") return true;
  server.send(403, "text/plain", "X-Homewind fehlt");
  return false;
}

static bool startCommand(Command cmd) {
  xSemaphoreTake(gLock, portMAX_DELAY);
  bool idle = !gBusy;
  if (idle) gBusy = true;
  xSemaphoreGive(gLock);
  if (!idle) {
    server.send(409, "text/plain", "läuft schon");
    return false;
  }
  gCommand = cmd;
  xTaskNotifyGive(gWorker);
  server.send(202, "text/plain", "ok");
  return true;
}

static void handleState() {
  std::string out;
  out.reserve(2048);
  xSemaphoreTake(gLock, portMAX_DELAY);
  out += "{\"busy\":";
  out += gBusy ? "true" : "false";
  out += ",\"error\":";
  out += gError ? "true" : "false";
  out += ",\"phase\":\"" + jsonEscape(gPhase) + "\",\"msg\":\"" + jsonEscape(gMsg) + "\",\"qr\":\"" + jsonEscape(gQrUrl) +
         "\",\"loginUrl\":\"" + jsonEscape(gLoginUrl) + "\",\"selftest\":\"" + jsonEscape(gSelfTest) + "\",\"timeOk\":";
  out += timeIsSet() ? "true" : "false";
  out += ",\"heap\":{\"free\":" + std::to_string(heapFree()) + ",\"largest\":" + std::to_string(heapLargest()) +
         ",\"minEver\":" + std::to_string(heapMinEver()) + "},\"dyson\":[";
  for (size_t k = 0; k < gDyson.size(); k++) {
    const DysonRow& d = gDyson[k];
    if (k) out += ",";
    out += "{\"name\":\"" + jsonEscape(d.name) + "\",\"model\":\"" + jsonEscape(d.model) + "\",\"serial\":\"" +
           jsonEscape(d.serial) + "\",\"mqttType\":\"" + jsonEscape(d.mqttType) + "\",\"support\":\"" + jsonEscape(d.support) +
           "\",\"credLen\":" + std::to_string(d.credLen) + "}";
  }
  out += "],\"xiaomi\":[";
  for (size_t k = 0; k < gXiaomi.size(); k++) {
    const XiaomiRow& f = gXiaomi[k];
    if (k) out += ",";
    out += "{\"name\":\"" + jsonEscape(f.name) + "\",\"model\":\"" + jsonEscape(f.model) + "\",\"ip\":\"" + jsonEscape(f.ip) +
           "\",\"server\":\"" + jsonEscape(f.server) + "\",\"token\":\"" + jsonEscape(f.token) + "\",\"online\":";
    out += f.online ? "true}" : "false}";
  }
  out += "]}";
  xSemaphoreGive(gLock);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out.c_str());
}

// The measurements are fetched only on demand, so the page's own polling stays small.
static void handleLog() {
  std::string out;
  xSemaphoreTake(gLock, portMAX_DELAY);
  for (size_t k = 0; k < gLog.size(); k++) out += gLog[k] + "\n";
  xSemaphoreGive(gLock);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/plain; charset=utf-8", out.c_str());
}

static bool tooLong(const char* name, size_t size) {
  if (server.arg(name).length() < size) return false;
  server.send(400, "text/plain", "Eingabe zu lang");
  return true;
}

static void handleDysonCode() {
  if (!allowed()) return;
  if (server.arg("email").length() < 3) {
    server.send(400, "text/plain", "E-Mail fehlt");
    return;
  }
  if (tooLong("email", sizeof gEmail) || tooLong("country", sizeof gCountry) || tooLong("culture", sizeof gCulture) ||
      tooLong("ua", sizeof gUserAgent))
    return;
  xSemaphoreTake(gLock, portMAX_DELAY);
  bool busy = gBusy;
  xSemaphoreGive(gLock);
  if (!busy) {  // do not touch the worker's input while it runs
    copyArg("email", gEmail, sizeof gEmail);
    copyArg("country", gCountry, sizeof gCountry);
    copyArg("culture", gCulture, sizeof gCulture);
    copyArg("ua", gUserAgent, sizeof gUserAgent);
    if (!gCountry[0]) strlcpy(gCountry, "DE", sizeof gCountry);
    if (!gCulture[0]) strlcpy(gCulture, "de-DE", sizeof gCulture);
    if (!gUserAgent[0]) strlcpy(gUserAgent, "okhttp/4.12.0", sizeof gUserAgent);
  }
  startCommand(CMD_DYSON_CODE);
}

static void handleDysonVerify() {
  if (!allowed()) return;
  if (!server.arg("code").length() || !server.arg("password").length()) {
    server.send(400, "text/plain", "Code oder Passwort fehlt");
    return;
  }
  if (tooLong("code", sizeof gCode) || tooLong("password", sizeof gPassword)) return;
  xSemaphoreTake(gLock, portMAX_DELAY);
  bool busy = gBusy;
  xSemaphoreGive(gLock);
  if (!busy) {
    copyArg("code", gCode, sizeof gCode);
    copyArg("password", gPassword, sizeof gPassword);
  }
  startCommand(CMD_DYSON_VERIFY);
}

static void handleXiaomi() {
  if (!allowed()) return;
  String region = server.arg("region");
  bool known = region.length() == 0 || region == "auto";
  for (int k = 0; k < 8 && !known; k++) known = region == kXiaomiServers[k];
  if (!known) {
    server.send(400, "text/plain", "Region unbekannt");
    return;
  }
  xSemaphoreTake(gLock, portMAX_DELAY);
  bool busy = gBusy;
  xSemaphoreGive(gLock);
  if (!busy) strlcpy(gRegion, region.length() ? region.c_str() : "auto", sizeof gRegion);
  startCommand(CMD_XIAOMI);
}

static void handleCancel() {
  if (!allowed()) return;
  gCancel = true;
  server.send(202, "text/plain", "ok");
}

static void handleClear() {
  if (!allowed()) return;
  xSemaphoreTake(gLock, portMAX_DELAY);
  gDyson.clear();
  gXiaomi.clear();
  xSemaphoreGive(gLock);
  server.send(200, "text/plain", "ok");
}

static void handleRoot() { server.send_P(200, "text/html; charset=utf-8", kPage); }

void setup() {
  Serial.begin(115200);
  delay(300);
  gLock = xSemaphoreCreateMutex();
  Serial.println("\n== Homewind fan setup prototype ==");
  heapMark("boot");

  std::string detail;
  cryptoSelfTest(detail);
  gSelfTest = detail;
  Serial.printf("[selftest] %s\n", detail.c_str());

  WiFi.mode(WIFI_STA);
  WiFi.setHostname("fanproto");
  WiFi.begin(PROTO_WIFI_SSID, PROTO_WIFI_PASSWORD);
  Serial.print("[wifi] connecting");
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
  }
  Serial.printf("\n[wifi] http://%s/  or  http://fanproto.local/\n", WiFi.localIP().toString().c_str());
  heapMark("wifi up");

  configTime(0, 0, "pool.ntp.org", "time.cloudflare.com");
  MDNS.begin("fanproto");
  MDNS.addService("http", "tcp", 80);

  static const char* kHeaders[] = {"X-Homewind"};
  server.collectHeaders(kHeaders, 1);
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/log", HTTP_GET, handleLog);
  server.on("/api/dyson/code", HTTP_POST, handleDysonCode);
  server.on("/api/dyson/verify", HTTP_POST, handleDysonVerify);
  server.on("/api/xiaomi/start", HTTP_POST, handleXiaomi);
  server.on("/api/cancel", HTTP_POST, handleCancel);
  server.on("/api/clear", HTTP_POST, handleClear);
  server.begin();

  xTaskCreatePinnedToCore(workerTask, "cloud", kWorkerStackBytes, nullptr, 1, &gWorker, 1);
  heapMark("ready (server+worker)");
}

void loop() {
  server.handleClient();
  sampleHeap();
  static bool timeLogged = false;
  if (!timeLogged && timeIsSet()) {
    timeLogged = true;
    Serial.println("[time] set by SNTP");
  }
  delay(5);
}
