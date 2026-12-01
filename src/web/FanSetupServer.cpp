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
#include "../core/FanSetupDraft.h"
#include "../core/FanSetupLogin.h"
#include "../core/FanSetupMode.h"
#include "../fansetup/FsBuf.h"
#include "../generated/webui_setup_html.h"
#include "WebHelpers.h"

namespace FanSetupServer {
namespace {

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

}  // namespace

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

namespace {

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
  AsyncWebServerResponse* res = request->beginResponse_P(200, "text/html", webui_setup_html_data, webui_setup_html_len);
  res->addHeader("Content-Encoding", "gzip");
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
  fansetup::secureZero(session, sizeof(session));
  AsyncWebServerResponse* res = request->beginResponse(200, "application/json", "{\"ok\":true}");
  addPrivacyHeaders(res);
  res->addHeader("Set-Cookie", cookie);
  fansetup::secureZero(cookie, sizeof(cookie));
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
  String json;
  json.reserve(6144);  // one allocation (PSRAM above 4 KB) instead of growing per character every 1.5 s
  json += head;
  FanSetupLogin::appendState(json);
  json += ",\"draft\":";
  FanSetupDraft::appendState(json);
  const uint8_t open = FanSetupMode::takeOpen();
  if (open == FanSetupMode::kOpenAdd) {
    json += ",\"open\":\"add\"";
  } else if (open != FanSetupMode::kOpenNone) {
    json += ",\"open\":";
    json += open;
  }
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
    case FanSetupLogin::PAUSED: sendJson(request, 409, "{\"ok\":false,\"error\":\"checking\"}"); break;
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

// Missing slot = first free one; anything but -1..3 fails in the draft.
int slotParam(AsyncWebServerRequest* request) {
  const char* s = param(request, "slot");
  if (!*s) return -1;
  char* end = nullptr;
  const long v = strtol(s, &end, 10);
  return (*end || v < -1 || v > 3) ? -2 : static_cast<int>(v);
}

void sendDraftResult(AsyncWebServerRequest* request, FanSetupDraft::Result r) {
  switch (r) {
    case FanSetupDraft::OK:
      FanSetupMode::noteActivity();
      sendJson(request, 200, "{\"ok\":true}");
      break;
    case FanSetupDraft::BAD_INPUT: sendJson(request, 400, "{\"ok\":false,\"error\":\"bad_input\"}"); break;
    case FanSetupDraft::UNSUPPORTED: sendJson(request, 400, "{\"ok\":false,\"error\":\"unsupported\"}"); break;
    case FanSetupDraft::NOT_FOUND: sendJson(request, 409, "{\"ok\":false,\"error\":\"list_changed\"}"); break;
    case FanSetupDraft::FULL: sendJson(request, 409, "{\"ok\":false,\"error\":\"full\"}"); break;
    case FanSetupDraft::IN_OTHER_SLOT: sendJson(request, 409, "{\"ok\":false,\"error\":\"in_other_slot\"}"); break;
    case FanSetupDraft::SECRET_REQUIRED: sendJson(request, 400, "{\"ok\":false,\"error\":\"secret_required\"}"); break;
    case FanSetupDraft::ENDING: sendJson(request, 409, "{\"ok\":false,\"error\":\"ending\"}"); break;
    default: sendJson(request, 503, "{\"ok\":false,\"error\":\"not_ready\"}"); break;
  }
}

void handleDraftAdd(AsyncWebServerRequest* request) {
  if (!admitSession(request)) return;
  const char* i = param(request, "i");
  char* end = nullptr;
  const unsigned long index = strtoul(i, &end, 10);
  if (!*i || *end) {
    sendDraftResult(request, FanSetupDraft::BAD_INPUT);
    return;
  }
  sendDraftResult(request, FanSetupDraft::addFromList(index, param(request, "id"), slotParam(request)));
}

void handleDraftRemove(AsyncWebServerRequest* request) {
  if (!admitSession(request)) return;
  sendDraftResult(request, FanSetupDraft::remove(slotParam(request)));
}

void handleDraftUndo(AsyncWebServerRequest* request) {
  if (!admitSession(request)) return;
  sendDraftResult(request, FanSetupDraft::undo(slotParam(request)));
}

void handleDraftManual(AsyncWebServerRequest* request) {
  if (!admitSession(request)) {
    wipeParam(request, "secret");
    return;
  }
  const FanSetupDraft::Result r =
      FanSetupDraft::manual(slotParam(request), param(request, "ip"), param(request, "secret"),
                            param(request, "serial"), param(request, "product"), param(request, "model"));
  wipeParam(request, "secret");
  sendDraftResult(request, r);
}

void handleSave(AsyncWebServerRequest* request) {
  if (!admitSession(request)) return;
  if (!FanSetupDraft::ready()) {
    sendJson(request, 503, "{\"ok\":false,\"error\":\"not_ready\"}");
    return;
  }
  if (FanSetupLogin::busy()) {
    sendJson(request, 409, "{\"ok\":false,\"error\":\"busy\"}");
    return;
  }
  switch (FanSetupDraft::freezeForSave()) {
    case FanSetupDraft::SAVE_CHECKING: sendJson(request, 409, "{\"ok\":false,\"error\":\"checking\"}"); return;
    case FanSetupDraft::SAVE_REJECTED: sendJson(request, 409, "{\"ok\":false,\"error\":\"rejected\"}"); return;
    default: break;
  }
  // loop() writes after the login task has ended, then restarts into normal mode.
  if (!FanSetupMode::requestSave()) {
    sendJson(request, 409, "{\"ok\":false,\"error\":\"ending\"}");
    return;
  }
  sendJson(request, 202, "{\"ok\":true,\"job\":\"save\"}");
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
  server->on("/setup/draft/add", HTTP_POST, handleDraftAdd);
  server->on("/setup/draft/remove", HTTP_POST, handleDraftRemove);
  server->on("/setup/draft/undo", HTTP_POST, handleDraftUndo);
  server->on("/setup/draft/manual", HTTP_POST, handleDraftManual);
  server->on("/setup/save", HTTP_POST, handleSave);
}

void registerNotFound(AsyncWebServer* server) {
  if (server) server->onNotFound(handleNotFound);
}

}  // namespace FanSetupServer

#endif  // HW_ENABLE_FAN_SETUP
