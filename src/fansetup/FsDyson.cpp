#include "FsDyson.h"

#include <string.h>

#include "FsCrypto.h"
#include "FsJson.h"

namespace fansetup {

static const int kTooLong = -4;  // a request did not fit into its buffer; nothing was sent

const char* dysonSupportName(DysonSupport s) {
  switch (s) {
    case DYSON_OK: return "ok";
    case DYSON_EXPERIMENTAL: return "experimental";
    case DYSON_UNSUPPORTED: return "unsupported";
    case DYSON_NO_MQTT: return "no_mqtt";
    default: return "decrypt_failed";
  }
}

DysonSupport dysonSupport(const char* t) {
  if (!t[0]) return DYSON_NO_MQTT;
  // 475/455 (Pure Cool Link, Pure Hot+Cool Link) switch with fmod, not the fpwr DysonFanAsync sends.
  static const char* const ok[] = {"438", "527", "358"};
  static const char* const experimental[] = {"469", "520"};
  for (size_t k = 0; k < 3; k++) {
    if (!strncmp(t, ok[k], 3)) return DYSON_OK;
  }
  for (size_t k = 0; k < 2; k++) {
    if (!strncmp(t, experimental[k], 3)) return DYSON_EXPERIMENTAL;
  }
  return DYSON_UNSUPPORTED;
}

static void utf8Copy(char* out, size_t outSize, const char* s, size_t len) {
  if (len >= outSize) {
    len = outSize - 1;
    while (len > 0 && ((unsigned char)s[len] & 0xC0) == 0x80) len--;
  }
  memcpy(out, s, len);
  out[len] = '\0';
}

struct CredentialHandler : JsonHandler {
  Fixed<128> hash;
  void value(const char* path, const Buf& v, bool isString) override {
    if (isString && !strcmp(path, "apPasswordHash")) hash.set(v.c_str(), v.size());
  }
};

bool dysonDecryptCredential(const char* encryptedB64, char* credential, size_t credentialSize) {
  credential[0] = '\0';
  uint8_t enc[384];
  size_t n = 0;
  if (!b64decode(encryptedB64, strlen(encryptedB64), enc, sizeof enc, n) || n == 0 || n % 16) return false;
  uint8_t key[32], iv[16];
  for (int k = 0; k < 32; k++) key[k] = (uint8_t)(k + 1);
  memset(iv, 0, sizeof iv);
  uint8_t plain[384];
  bool ok = aes256cbcDecrypt(key, iv, enc, n, plain);
  // The first JSON object is what counts; padding bytes or more data behind it are ignored.
  CredentialHandler h;
  Fixed<512> str;
  if (ok) {
    JsonSax sax(h, str);
    sax.feed((const char*)plain, n);
    ok = !sax.error() && sax.rootDone() && !h.hash.empty() && !h.hash.overflow() && !sax.truncated() &&
         copyText(credential, credentialSize, h.hash.c_str(), h.hash.size());
  }
  secureZero(plain, sizeof plain);
  secureZero(enc, sizeof enc);  // the AES key is fixed, so the ciphertext is as good as the credential
  h.hash.wipe();
  str.wipe();
  return ok;
}

DysonSession::DysonSession() {
  copyText(country, sizeof country, "DE");
  copyText(culture, sizeof culture, "de-DE");
  copyText(userAgent, sizeof userAgent, "okhttp/4.12.0");
}

void DysonSession::wipeSecrets() {
  token_.wipe();
  challengeId_.wipe();
  body_.wipe();
  str_.wipe();
  json_.wipe();
  auth_.wipe();
}

struct FieldHandler : JsonHandler {
  FieldHandler(const char* wanted, Buf& out) : key(wanted), found(out) { found.clear(); }
  void value(const char* path, const Buf& v, bool) override {
    if (!strcmp(path, key)) found.set(v.c_str(), v.size());
  }
  const char* key;
  Buf& found;
};

bool DysonSession::field(const char* key, Buf& out) {
  FieldHandler h(key, out);
  JsonSax sax(h, str_);
  sax.feed(body_.c_str(), body_.size());
  str_.wipe();
  return !out.empty() && !out.overflow() && !sax.truncated();
}

int DysonSession::call(const char* method, const char* path, const char* query, bool withBody, bool withBearer,
                       HttpSink& sink) {
  url_.set(!strcmp(country, "CN") ? "https://appapi.cp.dyson.cn" : "https://appapi.cp.dyson.com").add(path).add(query);
  if (withBearer) auth_.set("Bearer ").add(token_);
  int status = kTooLong;
  if (!url_.overflow() && !auth_.overflow() && !json_.overflow()) {
    HttpRequest req;
    req.method = method;
    req.url = url_.c_str();
    req.timeoutMs = timeoutMs;
    req.addHeader("User-Agent", userAgent);
    req.addHeader("Accept", "*/*");
    req.addHeader("Accept-Encoding", "identity");
    if (withBearer) req.addHeader("Authorization", auth_.c_str());
    if (withBody) {
      req.addHeader("Content-Type", "application/json");
      req.body = json_.c_str();
      req.bodyLen = json_.size();
      req.hasBody = true;
    }
    status = httpPerform(req, sink);
  }
  json_.wipe();
  auth_.wipe();
  return status;
}

static void describe(Buf& err, const char* step, int status) {
  err.set("Dyson ").add(step).add(": ");
  if (status == HTTP_NO_CONNECTION) err.add("no connection");
  else if (status == HTTP_TIMEOUT) err.add("no answer");
  else if (status == kTooLong) err.add("input too long");
  else err.add("HTTP ").addUInt((unsigned)status);
  if (status == 429) err.add(" (too many attempts or user agent blocked)");
  if (status == 401) err.add(" (code or password wrong)");
}

int DysonSession::requestCode(const char* email, Buf& err) {
  wipeSecrets();
  Fixed<64> query;
  if (!provisioned_) {
    BodySink sink(body_, loc_);
    int status = call("GET", "/v1/provisioningservice/application/Android/version", "", false, false, sink);
    if (status != 200) {
      describe(err, "provisioning", status);
      return status;
    }
    provisioned_ = true;
  }
  if (stopRequested && stopRequested()) {
    err.set("Cancelled");
    return 0;
  }
  {
    json_.set("{\"email\":\"");
    jsonEscape(json_, email);
    json_.add("\"}");
    query.set("?country=");
    urlEncode(query, country);
    BodySink sink(body_, loc_);
    int status = call("POST", "/v3/userregistration/email/userstatus", query.c_str(), true, false, sink);
    if (status != 200) {
      describe(err, "account status", status);
      return status;
    }
    Fixed<32> account;
    field("accountStatus", account);
    if (!account.equals("ACTIVE")) {
      err.set("Dyson: account not active (").add(account).add(')');
      return 0;
    }
  }
  if (stopRequested && stopRequested()) {
    err.set("Cancelled");
    return 0;
  }
  json_.set("{\"email\":\"");
  jsonEscape(json_, email);
  json_.add("\"}");
  query.set("?country=");
  urlEncode(query, country);
  query.add("&culture=");
  urlEncode(query, culture);
  BodySink sink(body_, loc_);
  int status = call("POST", "/v3/userregistration/email/auth", query.c_str(), true, false, sink);
  if (status != 200) {
    describe(err, "request code", status);
    return status;
  }
  if (!field("challengeId", challengeId_)) {
    challengeId_.wipe();
    err.set("Dyson: answer without challengeId");
    return 0;
  }
  return 200;
}

int DysonSession::verify(const char* email, const char* code, const char* password, Buf& err) {
  if (challengeId_.empty()) {
    err.set("Dyson: request a code first");
    return 0;
  }
  json_.set("{\"challengeId\":\"");
  jsonEscape(json_, challengeId_.c_str());
  json_.add("\",\"email\":\"");
  jsonEscape(json_, email);
  json_.add("\",\"otpCode\":\"");
  jsonEscape(json_, code);
  json_.add("\",\"password\":\"");
  jsonEscape(json_, password);
  json_.add("\"}");
  Fixed<64> query;
  query.set("?country=");
  urlEncode(query, country);
  query.add("&culture=");
  urlEncode(query, culture);
  BodySink sink(body_, loc_);
  int status = call("POST", "/v3/userregistration/email/verify", query.c_str(), true, false, sink);
  if (status != 200) {
    body_.wipe();
    describe(err, "login", status);
    return status;
  }
  const bool ok = field("token", token_);
  body_.wipe();
  if (!ok) {
    token_.wipe();
    err.set("Dyson: answer without token");
    return 0;
  }
  return 200;
}

struct ManifestHandler : JsonHandler {
  explicit ManifestHandler(DysonDeviceList& out) : devices(out) {}
  ~ManifestHandler() {
    secureZero(&cur, sizeof cur);
    encrypted.wipe();
  }
  void objectStart(const char* path) override {
    if (!strcmp(path, "[]")) {
      secureZero(&cur, sizeof cur);
      encrypted.clear();
    }
  }
  void value(const char* path, const Buf& v, bool isString) override {
    if (!isString || strncmp(path, "[].", 3) != 0) return;
    const char* key = path + 3;
    if (!strcmp(key, "name")) utf8Copy(cur.name, sizeof cur.name, v.c_str(), v.size());
    else if (!strcmp(key, "model")) copyText(cur.model, sizeof cur.model, v.c_str(), v.size());
    else if (!strcmp(key, "serialNumber")) copyText(cur.serial, sizeof cur.serial, v.c_str(), v.size());
    else if (!strcmp(key, "type")) copyText(cur.type, sizeof cur.type, v.c_str(), v.size());
    else if (!strcmp(key, "connectedConfiguration.mqtt.mqttRootTopicLevel")) copyText(cur.mqttType, sizeof cur.mqttType, v.c_str(), v.size());
    else if (!strcmp(key, "connectedConfiguration.mqtt.localBrokerCredentials")) encrypted.set(v.c_str(), v.size());
  }
  void objectEnd(const char* path) override {
    if (strcmp(path, "[]") != 0) return;
    if (!cur.serial[0]) {  // nothing to address the device by
      secureZero(&cur, sizeof cur);
      encrypted.wipe();
      return;
    }
    if (!cur.name[0]) {
      Fixed<sizeof cur.name> n;
      n.add("Dyson ").add(cur.serial);
      copyText(cur.name, sizeof cur.name, n.c_str());
    }
    cur.support = dysonSupport(cur.mqttType);
    if (encrypted.empty()) {
      cur.support = DYSON_NO_MQTT;
    } else if (encrypted.overflow() || !dysonDecryptCredential(encrypted.c_str(), cur.credential, sizeof cur.credential)) {
      cur.support = DYSON_DECRYPT_FAILED;
    }
    encrypted.wipe();
    if (devices.count < DysonDeviceList::kMax) memcpy(&devices.items[devices.count++], &cur, sizeof cur);
    else devices.full = true;
    secureZero(&cur, sizeof cur);
  }
  DysonDeviceList& devices;
  DysonDevice cur;
  Fixed<512> encrypted;
};

struct ManifestSink : HttpSink {
  ManifestSink(JsonHandler& h, Buf& str) : sax(h, str) {}
  void status(int code) override { ok = code == 200; }
  void data(const char* bytes, size_t len) override {
    if (ok) sax.feed(bytes, len);
  }
  JsonSax sax;
  bool ok = false;
};

int DysonSession::manifest(DysonDeviceList& out, Buf& err) {
  if (token_.empty()) {
    err.set("Dyson: not logged in");
    return 0;
  }
  ManifestHandler handler(out);
  ManifestSink sink(handler, str_);
  int status = call("GET", "/v3/manifest", "", false, true, sink);
  str_.wipe();
  if (status != 200) {
    describe(err, "device list", status);
    return status;
  }
  if (sink.sax.error() || !sink.sax.rootDone()) {
    err.set("Dyson device list: answer unreadable");
    return 0;
  }
  return 200;
}

}  // namespace fansetup
