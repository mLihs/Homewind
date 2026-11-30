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
#include "../core/FanSetupLogin.h"
#include "../core/FanSetupMode.h"
#include "../fansetup/FsBuf.h"
#include "WebHelpers.h"

namespace FanSetupServer {
namespace {

// Test page until U4: cloud logins, found devices, Cancel.
const char kPage[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Homewind fan setup</title>
<style>body{font-family:system-ui,sans-serif;max-width:40rem;margin:2rem auto;padding:0 1rem}button,input,select{font-size:1rem;padding:.4rem .6rem;margin:.2rem 0}
#e{color:#b00}table{border-collapse:collapse}td{border:1px solid #ccc;padding:.2rem .4rem}img{max-width:14rem}</style>
</head><body><h1>Fan setup</h1><p id="m">Loading...</p><p id="e"></p>
<div id="ui" hidden>
<h2>Dyson</h2><input id="email" type="email" placeholder="E-mail" autocomplete="username">
<input id="country" value="DE" size="2" title="Country"><input id="culture" value="de-DE" size="5" title="Language">
<button id="bcode">Request code</button><br>
<input id="code" placeholder="Code from the e-mail" inputmode="numeric" autocomplete="one-time-code">
<input id="pw" type="password" placeholder="Dyson password" autocomplete="current-password">
<button id="bverify">Log in</button><table id="td"></table>
<h2>Xiaomi</h2><select id="region"><option value="auto">Automatic (all regions)</option><option>de</option><option>us</option>
<option>sg</option><option>ru</option><option>i2</option><option>in</option><option>tw</option><option>cn</option></select>
<button id="bqr">Show QR code</button><button id="bregion">Look in this region</button><button id="bstop">Stop</button>
<div id="qr"></div><table id="tx"></table></div>
<pre id="s"></pre><button id="c">Cancel fan setup</button>
<script>
const H={"X-Homewind":"1"},$=i=>document.getElementById(i);let lastQr="";
async function post(p,d){const r=await fetch(p,{method:"POST",headers:H,body:new URLSearchParams(d||{})});
if(!r.ok)$("e").textContent=p+": "+r.status+" "+await r.text();else $("e").textContent=""}
function table(t,rows){t.textContent="";rows.forEach(r=>{const tr=t.insertRow();r.forEach(c=>{tr.insertCell().textContent=c})})}
async function poll(){let r=null;try{r=await fetch("/setup/state")}catch(e){}
if(r&&r.status==403){$("m").textContent="Fan setup is running on another device. Cancel ends it without saving.";return}
if(r&&r.ok){const s=await r.json(),l=s.login||{};$("ui").hidden=false;
$("m").textContent=(l.busy?"Working: ":"")+(l.msg||(l.ready?"Ready.":"Waiting for WiFi..."));$("m").style.color=l.error?"#b00":"";
["bcode","bverify","bqr","bregion"].forEach(b=>$(b).disabled=!!l.busy);
table($("td"),(l.dyson||[]).map(d=>[d.name,d.model,d.serial,d.mqtt_type,d.support,d.cred_len?"credential "+d.cred_len+" chars":"-"]));
table($("tx"),(l.xiaomi||[]).map(f=>[f.name,f.model,f.ip,f.server,f.online?"online":"offline"]));
if((l.qr||"")!=lastQr){lastQr=l.qr||"";$("qr").textContent="";if(lastQr){const i=document.createElement("img");i.src=lastQr;i.alt="QR";
const a=document.createElement("a");a.href=l.login_url;a.textContent="Or open this link on the phone";a.target="_blank";a.rel="noreferrer";
$("qr").append(i,document.createElement("br"),a)}}
const v=Object.assign({},s);delete v.login;["dyson","xiaomi","msg","qr","login_url"].forEach(k=>delete l[k]);v.login=l;
$("s").textContent=JSON.stringify(v,null,1)}
setTimeout(poll,1500)}
async function back(){try{const t=await (await fetch("/api/v1/system/info",{cache:"no-store"})).text();
if(!t.includes("mode=fan_setup")){location.href="/";return}}catch(e){}setTimeout(back,2000)}
$("bcode").onclick=()=>post("/setup/dyson/code",{email:$("email").value,country:$("country").value,culture:$("culture").value});
$("bverify").onclick=()=>{post("/setup/dyson/verify",{code:$("code").value,password:$("pw").value});$("pw").value="";$("code").value=""};
$("bqr").onclick=()=>post("/setup/xiaomi/start",{region:$("region").value});
$("bregion").onclick=()=>post("/setup/xiaomi/region",{region:$("region").value});
$("bstop").onclick=()=>post("/setup/login/cancel");
$("c").onclick=async()=>{try{await fetch("/setup/cancel",{method:"POST",headers:H})}catch(e){}
$("m").textContent="Restarting...";$("s").textContent="";$("ui").hidden=true;setTimeout(back,8000)};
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
  char head[192];
  snprintf(head, sizeof(head),
           "{\"ok\":true,\"idle_left_s\":%lu,\"heap\":%u,\"heap_min\":%u,\"block\":%u,\"psram\":%u,\"login\":",
           static_cast<unsigned long>(FanSetupMode::idleLeftMs() / 1000),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
           static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
           static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
  String json(head);
  FanSetupLogin::appendState(json);
  json += '}';
  AsyncWebServerResponse* res = request->beginResponse(200, "application/json", json);
  addPrivacyHeaders(res);
  request->send(res);
}

const char* param(AsyncWebServerRequest* request, const char* name) {
  const AsyncWebParameter* p = request->getParam(name, true);
  return p ? p->value().c_str() : "";
}

// Cloud calls run in the login task; these only queue a command.
void sendResult(AsyncWebServerRequest* request, FanSetupLogin::Result r, uint32_t waitS = 0) {
  switch (r) {
    case FanSetupLogin::OK:
      FanSetupMode::noteActivity();
      sendJson(request, 202, "{\"ok\":true}");
      break;
    case FanSetupLogin::BUSY: sendJson(request, 409, "{\"ok\":false,\"error\":\"busy\"}"); break;
    case FanSetupLogin::BAD_INPUT: sendJson(request, 400, "{\"ok\":false,\"error\":\"bad_input\"}"); break;
    case FanSetupLogin::WAIT: {
      char json[64];
      snprintf(json, sizeof(json), "{\"ok\":false,\"error\":\"wait\",\"wait_s\":%lu}", static_cast<unsigned long>(waitS));
      sendJson(request, 429, json);
      break;
    }
    default: sendJson(request, 503, "{\"ok\":false,\"error\":\"not_ready\"}"); break;
  }
}

bool admitSession(AsyncWebServerRequest* request) {
  if (!admit(request)) return false;
  if (hasSession(request)) return true;
  sendJson(request, 403, "{\"ok\":false,\"error\":\"no_session\"}");
  return false;
}

void handleDysonCode(AsyncWebServerRequest* request) {
  if (!admitSession(request)) return;
  uint32_t waitS = 0;
  const FanSetupLogin::Result r =
      FanSetupLogin::dysonCode(param(request, "email"), param(request, "country"), param(request, "culture"), waitS);
  sendResult(request, r, waitS);
}

// The library hands out the form values read-only and frees them without clearing.
void wipeParam(AsyncWebServerRequest* request, const char* name) {
  const AsyncWebParameter* p = request->getParam(name, true);
  if (!p) return;
  String& v = const_cast<String&>(p->value());
  if (v.length()) fansetup::secureZero(v.begin(), v.length());
}

void handleDysonVerify(AsyncWebServerRequest* request) {
  if (!admitSession(request)) {
    wipeParam(request, "password");
    wipeParam(request, "code");
    return;
  }
  const FanSetupLogin::Result r = FanSetupLogin::dysonVerify(param(request, "code"), param(request, "password"));
  wipeParam(request, "password");
  wipeParam(request, "code");
  sendResult(request, r);
}

void handleXiaomiStart(AsyncWebServerRequest* request) {
  if (!admitSession(request)) return;
  sendResult(request, FanSetupLogin::xiaomiStart(param(request, "region")));
}

void handleXiaomiRegion(AsyncWebServerRequest* request) {
  if (!admitSession(request)) return;
  sendResult(request, FanSetupLogin::xiaomiRegion(param(request, "region")));
}

void handleLoginCancel(AsyncWebServerRequest* request) {
  if (!admitSession(request)) return;
  FanSetupLogin::cancel();
  sendJson(request, 202, "{\"ok\":true}");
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
  server->on("/setup/dyson/code", HTTP_POST, handleDysonCode);
  server->on("/setup/dyson/verify", HTTP_POST, handleDysonVerify);
  server->on("/setup/xiaomi/start", HTTP_POST, handleXiaomiStart);
  server->on("/setup/xiaomi/region", HTTP_POST, handleXiaomiRegion);
  server->on("/setup/login/cancel", HTTP_POST, handleLoginCancel);
}

void registerNotFound(AsyncWebServer* server) {
  if (server) server->onNotFound(handleNotFound);
}

}  // namespace FanSetupServer

#endif  // HW_ENABLE_FAN_SETUP
