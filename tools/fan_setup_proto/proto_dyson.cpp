#include "proto_dyson.h"

#include <string.h>

#include "proto_crypto.h"
#include "proto_http.h"
#include "proto_json.h"

namespace proto {

const char* dysonSupport(const std::string& t) {
  if (t.empty()) return "kein MQTT";
  static const char* const ok[] = {"438", "527", "358", "475", "455"};
  static const char* const experimental[] = {"469", "520"};
  for (size_t k = 0; k < 5; k++) {
    if (t.compare(0, 3, ok[k]) == 0) return "ok";
  }
  for (size_t k = 0; k < 2; k++) {
    if (t.compare(0, 3, experimental[k]) == 0) return "experimentell";
  }
  return "nicht unterstuetzt";
}

struct CredentialHandler : JsonHandler {
  std::string hash;
  void value(const std::string& path, const std::string& v, bool isString) override {
    if (isString && path == "apPasswordHash") hash = v;
  }
};

bool dysonDecryptCredential(const std::string& encryptedB64, std::string& credential) {
  std::vector<uint8_t> enc;
  if (!b64decode(encryptedB64, enc) || enc.empty() || enc.size() % 16) return false;
  uint8_t key[32], iv[16];
  for (int k = 0; k < 32; k++) key[k] = (uint8_t)(k + 1);
  memset(iv, 0, sizeof iv);
  std::vector<uint8_t> plain(enc.size());
  if (!aes256cbcDecrypt(key, iv, enc.data(), enc.size(), plain.data())) return false;
  // The first JSON object is what counts; padding bytes or more data behind it are ignored.
  CredentialHandler h;
  JsonSax sax(h, 512);
  sax.feed((const char*)plain.data(), plain.size());
  secureZero(plain.data(), plain.size());
  bool ok = !sax.error() && sax.rootDone() && !h.hash.empty();
  if (ok) credential = h.hash;
  wipe(h.hash);
  return ok;
}

std::string DysonSession::base() const {
  return country == "CN" ? "https://appapi.cp.dyson.cn" : "https://appapi.cp.dyson.com";
}

void DysonSession::wipeSecrets() {
  wipe(token_);
  wipe(challengeId_);
}

struct FieldHandler : JsonHandler {
  explicit FieldHandler(const char* wanted) : key(wanted) {}
  void value(const std::string& path, const std::string& v, bool) override {
    if (path == key) found = v;
  }
  const char* key;
  std::string found;
};

static std::string field(const std::string& body, const char* key) {
  FieldHandler h(key);
  JsonSax sax(h, 2048);
  sax.feed(body.data(), body.size());
  return h.found;
}

static int call(const DysonSession& s, const char* method, const std::string& url, const std::string* jsonBody,
                const std::string* bearer, HttpSink& sink) {
  HttpRequest req;
  req.method = method;
  req.url = url;
  req.timeoutMs = s.timeoutMs;
  req.headers.push_back(std::make_pair("User-Agent", s.userAgent));
  req.headers.push_back(std::make_pair("Accept", "*/*"));
  req.headers.push_back(std::make_pair("Accept-Encoding", "identity"));
  if (bearer) req.headers.push_back(std::make_pair("Authorization", "Bearer " + *bearer));
  if (jsonBody) {
    req.headers.push_back(std::make_pair("Content-Type", "application/json"));
    req.body = *jsonBody;
    req.hasBody = true;
  }
  int status = httpPerform(req, sink);
  wipe(req.body);
  for (size_t k = 0; k < req.headers.size(); k++) wipe(req.headers[k].second);
  return status;
}

static std::string describe(const char* step, int status) {
  std::string m = std::string("Dyson ") + step + ": ";
  if (status == PROTO_HTTP_NO_CONNECTION) return m + "keine Verbindung";
  if (status == PROTO_HTTP_TIMEOUT) return m + "keine Antwort";
  m += "HTTP " + std::to_string(status);
  if (status == 429) m += " (zu viele Versuche oder User-Agent geblockt)";
  if (status == 401) m += " (Code oder Passwort falsch)";
  return m;
}

int DysonSession::requestCode(const std::string& email, std::string& err) {
  wipeSecrets();
  const std::string body = "{\"email\":\"" + jsonEscape(email) + "\"}";
  if (!provisioned_) {
    BodySink sink(256);
    int status = call(*this, "GET", base() + "/v1/provisioningservice/application/Android/version", nullptr, nullptr, sink);
    if (status != 200) {
      err = describe("Provisioning", status);
      return status;
    }
    provisioned_ = true;
  }
  {
    BodySink sink(1024);
    int status = call(*this, "POST", base() + "/v3/userregistration/email/userstatus?country=" + urlEncode(country), &body,
                      nullptr, sink);
    if (status != 200) {
      err = describe("Kontostatus", status);
      return status;
    }
    const std::string account = field(sink.body, "accountStatus");
    if (account != "ACTIVE") {
      err = "Dyson: Konto nicht aktiv (" + account + ")";
      return 0;
    }
  }
  BodySink sink(1024);
  int status = call(*this, "POST",
                    base() + "/v3/userregistration/email/auth?country=" + urlEncode(country) + "&culture=" + urlEncode(culture),
                    &body, nullptr, sink);
  if (status != 200) {
    err = describe("Code anfordern", status);
    return status;
  }
  challengeId_ = field(sink.body, "challengeId");
  if (challengeId_.empty()) {
    err = "Dyson: Antwort ohne challengeId";
    return 0;
  }
  return 200;
}

int DysonSession::verify(const std::string& email, const std::string& code, const std::string& password, std::string& err) {
  if (challengeId_.empty()) {
    err = "Dyson: zuerst Code anfordern";
    return 0;
  }
  std::string body = "{\"challengeId\":\"" + jsonEscape(challengeId_) + "\",\"email\":\"" + jsonEscape(email) +
                     "\",\"otpCode\":\"" + jsonEscape(code) + "\",\"password\":\"" + jsonEscape(password) + "\"}";
  BodySink sink(2048);
  int status = call(*this, "POST",
                    base() + "/v3/userregistration/email/verify?country=" + urlEncode(country) + "&culture=" + urlEncode(culture),
                    &body, nullptr, sink);
  wipe(body);
  if (status != 200) {
    err = describe("Anmeldung", status);
    return status;
  }
  token_ = field(sink.body, "token");
  secureZero(&sink.body[0], sink.body.size());
  if (token_.empty()) {
    err = "Dyson: Antwort ohne Token";
    return 0;
  }
  return 200;
}

struct ManifestHandler : JsonHandler {
  explicit ManifestHandler(std::vector<DysonDevice>& out) : devices(out) {}
  void objectStart(const std::string& path) override {
    if (path == "[]") {
      cur = DysonDevice();
      encrypted.clear();
    }
  }
  void value(const std::string& path, const std::string& v, bool isString) override {
    if (!isString || path.compare(0, 3, "[].") != 0) return;
    const char* key = path.c_str() + 3;
    if (!strcmp(key, "name")) cur.name = v;
    else if (!strcmp(key, "model")) cur.model = v;
    else if (!strcmp(key, "serialNumber")) cur.serial = v;
    else if (!strcmp(key, "type")) cur.type = v;
    else if (!strcmp(key, "variant")) cur.variant = v;
    else if (!strcmp(key, "category")) cur.category = v;
    else if (!strcmp(key, "connectionCategory")) cur.connectionCategory = v;
    else if (!strcmp(key, "connectedConfiguration.mqtt.mqttRootTopicLevel")) cur.mqttType = v;
    else if (!strcmp(key, "connectedConfiguration.mqtt.localBrokerCredentials")) encrypted = v;
  }
  void objectEnd(const std::string& path) override {
    if (path != "[]") return;
    if (cur.name.empty()) cur.name = "Dyson " + cur.serial;
    cur.support = dysonSupport(cur.mqttType);
    if (encrypted.empty()) {
      cur.support = "kein MQTT";
    } else if (!dysonDecryptCredential(encrypted, cur.credential)) {
      cur.support = "Entschluesselung fehlgeschlagen";
    }
    wipe(encrypted);
    devices.push_back(cur);
    wipe(cur.credential);
  }
  std::vector<DysonDevice>& devices;
  DysonDevice cur;
  std::string encrypted;
};

struct ManifestSink : HttpSink {
  explicit ManifestSink(JsonHandler& h) : sax(h, 1024) {}
  void status(int code) override { ok = code == 200; }
  void data(const char* bytes, size_t len) override {
    if (ok) sax.feed(bytes, len);
  }
  JsonSax sax;
  bool ok = false;
};

int DysonSession::manifest(std::vector<DysonDevice>& out, std::string& err) {
  if (token_.empty()) {
    err = "Dyson: nicht angemeldet";
    return 0;
  }
  ManifestHandler handler(out);
  ManifestSink sink(handler);
  int status = call(*this, "GET", base() + "/v3/manifest", nullptr, &token_, sink);
  if (status != 200) {
    err = describe("Geraeteliste", status);
    return status;
  }
  if (sink.sax.error() || !sink.sax.rootDone()) {
    err = "Dyson Geraeteliste: Antwort nicht lesbar";
    return 0;
  }
  return 200;
}

}  // namespace proto
