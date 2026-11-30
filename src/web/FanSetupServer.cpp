/**
 * @file FanSetupServer.cpp
 * @brief HTTP routes of the fan setup mode
 */

#include "FanSetupServer.h"

#if HW_ENABLE_FAN_SETUP

#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <string.h>
#include <strings.h>
#include "../core/DeviceIdentity.h"
#include "../core/FanSetupMode.h"
#include "WebHelpers.h"

namespace FanSetupServer {
namespace {

// Placeholder until U4: status and Cancel only.
const char kPage[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Homewind fan setup</title>
<style>body{font-family:system-ui,sans-serif;max-width:28rem;margin:2rem auto;padding:0 1rem}button{font-size:1rem;padding:.5rem 1rem}</style>
</head><body><h1>Fan setup</h1><p id="m">Loading...</p><pre id="s"></pre><button id="c">Cancel</button>
<script>
const H={"X-Homewind":"1"},m=document.getElementById("m"),s=document.getElementById("s");
async function poll(){let r=null;try{r=await fetch("/setup/state")}catch(e){}
if(r&&r.status==403){m.textContent="Fan setup is running on another device. Cancel ends it without saving.";return}
if(r&&r.ok){m.textContent="Fan setup is running. Fans and sensors are off.";s.textContent=JSON.stringify(await r.json(),null,1)}
setTimeout(poll,5000)}
async function back(){try{const t=await (await fetch("/api/v1/system/info",{cache:"no-store"})).text();
if(!t.includes("mode=fan_setup")){location.href="/";return}}catch(e){}setTimeout(back,2000)}
document.getElementById("c").onclick=async()=>{try{await fetch("/setup/cancel",{method:"POST",headers:H})}catch(e){}
m.textContent="Restarting...";s.textContent="";setTimeout(back,8000)};
poll();
</script></body></html>)HTML";

constexpr char kCookieName[] = "hw_setup=";

void addPrivacyHeaders(AsyncWebServerResponse* res) {
  res->addHeader("Cache-Control", "no-store");
  res->addHeader("Referrer-Policy", "no-referrer");
}

void sendJson(AsyncWebServerRequest* request, int code, const char* json) {
  AsyncWebServerResponse* res = request->beginResponse(code, "application/json", json);
  addPrivacyHeaders(res);
  request->send(res);
}

// DNS rebinding: only the device IP or its own hostname may address it.
bool hostAllowed(AsyncWebServerRequest* request) {
  char host[64];
  strlcpy(host, request->host().c_str(), sizeof(host));
  char* colon = strchr(host, ':');
  if (colon) {
    if (strcmp(colon, ":80") != 0) return false;
    *colon = '\0';
  }
  char ip[16];
  strlcpy(ip, WiFi.localIP().toString().c_str(), sizeof(ip));
  if (strcmp(host, ip) == 0) return true;

  char name[hw::kHostnameMax];
  hw::formatHostname(name, sizeof(name), ESP.getEfuseMac());
  const size_t n = strlen(name);
  if (strncasecmp(host, name, n) != 0) return false;
  const char* rest = host + n;
  if (*rest == '\0') return true;
  static const char* const kSuffixes[] = {".local", ".fritz.box", ".lan", ".home", ".home.arpa"};
  for (const char* s : kSuffixes) {
    if (strcasecmp(rest, s) == 0) return true;
  }
  return false;
}

bool admit(AsyncWebServerRequest* request) {
  if (!hostAllowed(request)) {
    request->send(403, "text/plain", "Forbidden");
    return false;
  }
  return WebHelpers::requireHomewindHeader(request);
}

bool hasSession(AsyncWebServerRequest* request) {
  const AsyncWebHeader* h = request->getHeader("Cookie");
  if (!h) return false;
  const char* v = h->value().c_str();
  for (const char* p = strstr(v, kCookieName); p; p = strstr(p + 1, kCookieName)) {
    if (p != v && p[-1] != ' ' && p[-1] != ';') continue;
    p += sizeof(kCookieName) - 1;
    char id[FanSetupMode::kSessionHexLen + 1];
    size_t i = 0;
    while (i < sizeof(id) - 1 && p[i] && p[i] != ';') {
      id[i] = p[i];
      ++i;
    }
    id[i] = '\0';
    if (p[i] && p[i] != ';') return false;
    return FanSetupMode::sessionMatches(id);
  }
  return false;
}

void handlePage(AsyncWebServerRequest* request) {
  if (!admit(request)) return;
  AsyncWebServerResponse* res = request->beginResponse_P(200, "text/html", kPage);
  addPrivacyHeaders(res);
  request->send(res);
}

// Token only in the form body, never in the URL.
void handleSession(AsyncWebServerRequest* request) {
  if (!admit(request)) return;
  const AsyncWebParameter* p = request->getParam("token", true);
  char session[FanSetupMode::kSessionHexLen + 1];
  if (!p || !FanSetupMode::openSession(p->value().c_str(), session, sizeof(session))) {
    sendJson(request, 403, "{\"ok\":false,\"error\":\"session_rejected\"}");
    return;
  }
  char cookie[96];
  snprintf(cookie, sizeof(cookie), "%s%s; Path=/; HttpOnly; SameSite=Strict", kCookieName, session);
  memset(session, 0, sizeof(session));
  AsyncWebServerResponse* res = request->beginResponse(200, "application/json", "{\"ok\":true}");
  addPrivacyHeaders(res);
  res->addHeader("Set-Cookie", cookie);
  memset(cookie, 0, sizeof(cookie));
  request->send(res);
}

void handleState(AsyncWebServerRequest* request) {
  if (!admit(request)) return;
  if (!hasSession(request)) {
    sendJson(request, 403, "{\"ok\":false,\"error\":\"no_session\"}");
    return;
  }
  char json[224];
  snprintf(json, sizeof(json),
           "{\"ok\":true,\"state\":\"idle\",\"idle_left_s\":%lu,\"heap\":%u,\"heap_min\":%u,"
           "\"block\":%u,\"psram\":%u}",
           static_cast<unsigned long>(FanSetupMode::idleLeftMs() / 1000),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
           static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
           static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
  sendJson(request, 200, json);
}

// No session needed: writes nothing and ends in normal mode.
void handleCancel(AsyncWebServerRequest* request) {
  if (!admit(request)) return;
  FanSetupMode::requestExit();
  sendJson(request, 202, "{\"ok\":true,\"job\":\"restart\"}");
}

void handleNotFound(AsyncWebServerRequest* request) {
  if (strncmp(request->url().c_str(), "/api/", 5) == 0) {
    sendJson(request, 503, "{\"ok\":false,\"error\":\"fan_setup\"}");
    return;
  }
  request->send(404, "text/plain", "Not found");
}

}  // namespace

void registerRoutes(AsyncWebServer* server) {
  if (!server) return;
  server->on("/", HTTP_GET, handlePage);
  server->on("/setup/session", HTTP_POST, handleSession);
  server->on("/setup/state", HTTP_GET, handleState);
  server->on("/setup/cancel", HTTP_POST, handleCancel);
}

void registerNotFound(AsyncWebServer* server) {
  if (server) server->onNotFound(handleNotFound);
}

}  // namespace FanSetupServer

#endif  // HW_ENABLE_FAN_SETUP
