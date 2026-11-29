#include "proto_xiaomi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "proto_crypto.h"
#include "proto_json.h"

namespace proto {

const char* const kXiaomiServers[8] = {"de", "i2", "us", "sg", "ru", "in", "tw", "cn"};

bool xiaomiModelSupported(const std::string& model) {
  if (model == "dmaker.fan.1c") return false;  // switched off in the extractor's catalog
  static const char* const prefixes[] = {"dmaker.fan.", "zhimi.fan.", "xiaomi.fan."};
  for (size_t k = 0; k < 3; k++) {
    if (model.compare(0, strlen(prefixes[k]), prefixes[k]) == 0) return true;
  }
  return false;
}

bool xiaomiTokenValid(const std::string& t) {
  if (t.size() != 32) return false;
  for (size_t k = 0; k < 32; k++) {
    char c = t[k];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
  }
  return true;
}

static bool digitsOnly(const std::string& s) {
  if (s.empty() || s.size() > 20) return false;
  for (size_t k = 0; k < s.size(); k++) {
    if (s[k] < '0' || s[k] > '9') return false;
  }
  return true;
}

std::string xiaomiSignedNonce(const std::string& ssecurity, const std::string& nonce) {
  std::vector<uint8_t> a, b;
  b64decode(ssecurity, a);
  b64decode(nonce, b);
  a.insert(a.end(), b.begin(), b.end());
  uint8_t h[32];
  sha256(a.data(), a.size(), h);
  secureZero(a.data(), a.size());
  return b64encode(h, 32);
}

std::string xiaomiSignature(const std::string& method, const std::string& path, const std::string& signedNonce,
                            const std::vector<std::pair<std::string, std::string>>& params) {
  std::string s = method + "&" + path;
  for (size_t k = 0; k < params.size(); k++) s += "&" + params[k].first + "=" + params[k].second;
  s += "&" + signedNonce;
  uint8_t h[20];
  sha1((const uint8_t*)s.data(), s.size(), h);
  return b64encode(h, 20);
}

static void rc4Init(Rc4& rc4, const std::string& signedNonce) {
  std::vector<uint8_t> key;
  b64decode(signedNonce, key);
  rc4.init(key.data(), key.size());
  rc4.skip(1024);
  if (!key.empty()) secureZero(key.data(), key.size());
}

std::string xiaomiRc4(const std::string& signedNonce, const std::string& plain) {
  Rc4 rc4;
  rc4Init(rc4, signedNonce);
  std::vector<uint8_t> out(plain.size());
  rc4.process((const uint8_t*)plain.data(), out.data(), plain.size());
  return b64encode(out.data(), out.size());
}

static const char* const kAcceptIdentity = "identity";
// The extractor's QR login runs with the plain requests agent; only the API calls use the Mi Home one.
static const char* const kLoginAgent = "python-requests/2.32.3";

XiaomiSession::XiaomiSession() {
  // Same shape as the Mi Home app agent the extractor sends.
  uint8_t r[31];
  randomBytes(r, sizeof r);
  std::string id, text;
  for (int k = 0; k < 13; k++) id += (char)('A' + r[k] % 5);
  for (int k = 0; k < 18; k++) text += (char)('a' + r[13 + k] % 26);
  agent_ = text + "-" + id + " APP/com.xiaomi.mihome APPV/10.5.201";
}

void XiaomiSession::wipeSecrets() {
  wipe(ssecurity_);
  wipe(serviceToken_);
  wipe(location_);
  wipe(lpUrl_);
  wipe(userId_);
  jar_.clear();
}

// Login answers start with "&&&START&&&" and are small.
struct LoginFields : JsonHandler {
  std::string qr, loginUrl, lp, timeout, userId, ssecurity, location, code, desc;
  void value(const std::string& path, const std::string& v, bool) override {
    if (path == "qr") qr = v;
    else if (path == "loginUrl") loginUrl = v;
    else if (path == "lp") lp = v;
    else if (path == "timeout") timeout = v;
    else if (path == "userId") userId = v;
    else if (path == "ssecurity") ssecurity = v;
    else if (path == "location") location = v;
    else if (path == "code") code = v;
    else if (path == "desc" || path == "description") desc = v;
  }
};

enum LoginParse { LOGIN_OK, LOGIN_INCOMPLETE, LOGIN_TOO_LONG };

static LoginParse parseLogin(const BodySink& sink, LoginFields& f) {
  static const char marker[] = "&&&START&&&";
  const std::string& body = sink.body;
  size_t start = body.compare(0, sizeof(marker) - 1, marker) == 0 ? sizeof(marker) - 1 : 0;
  JsonSax sax(f, 4096);
  sax.feed(body.data() + start, body.size() - start);
  if (sink.truncated || sax.truncated()) return LOGIN_TOO_LONG;  // never work with a cut URL or key
  return !sax.error() && sax.rootDone() ? LOGIN_OK : LOGIN_INCOMPLETE;
}

bool XiaomiSession::start(XiaomiQr& qr, std::string& err) {
  wipeSecrets();
  char dc[24];
  snprintf(dc, sizeof dc, "%llu", (unsigned long long)nowMillis());
  HttpRequest req;
  req.url = std::string("https://account.xiaomi.com/longPolling/loginUrl") +
            "?_qrsize=480&qs=" + urlEncode("%3Fsid%3Dxiaomiio%26_json%3Dtrue") +
            "&callback=" + urlEncode("https://sts.api.io.mi.com/sts") +
            "&_hasLogo=false&sid=xiaomiio&serviceParam=&_locale=en_GB&_dc=" + dc;
  req.headers.push_back(std::make_pair("User-Agent", kLoginAgent));
  req.headers.push_back(std::make_pair("Accept-Encoding", kAcceptIdentity));
  BodySink sink(8192, &jar_, "account.xiaomi.com");
  int status = httpPerform(req, sink);
  if (status != 200) {
    err = status < 0 ? "Xiaomi loginUrl: keine Verbindung" : "Xiaomi loginUrl: HTTP " + std::to_string(status);
    return false;
  }
  LoginFields f;
  std::string host, rest;
  if (parseLogin(sink, f) != LOGIN_OK || f.qr.empty() || f.lp.empty() || !splitUrl(f.lp, host, rest) ||
      f.qr.compare(0, 8, "https://") != 0 || f.lp.compare(0, 8, "https://") != 0) {
    err = "Xiaomi loginUrl: Antwort ohne brauchbaren QR";
    return false;
  }
  qr.qrUrl = f.qr;
  qr.loginUrl = f.loginUrl;
  qr.timeoutS = f.timeout.empty() ? 120 : atoi(f.timeout.c_str());
  if (qr.timeoutS <= 0 || qr.timeoutS > 600) qr.timeoutS = 120;
  lpUrl_ = f.lp;
  return true;
}

XiaomiSession::PollResult XiaomiSession::pollLogin(std::string& err) {
  if (lpUrl_.empty()) {
    err = "kein Login gestartet";
    return POLL_FAILED;
  }
  std::string host, rest;
  splitUrl(lpUrl_, host, rest);
  HttpRequest req;
  req.url = lpUrl_;
  req.timeoutMs = pollTimeoutMs;
  req.headers.push_back(std::make_pair("User-Agent", kLoginAgent));
  req.headers.push_back(std::make_pair("Accept-Encoding", kAcceptIdentity));
  std::string cookie = jar_.headerFor(host, {});
  if (!cookie.empty()) req.headers.push_back(std::make_pair("Cookie", cookie));
  BodySink sink(8192, &jar_, host);
  int status = httpPerform(req, sink);
  if (status == PROTO_HTTP_TIMEOUT) return POLL_PENDING;  // not scanned yet
  if (status == PROTO_HTTP_NO_CONNECTION) {
    err = "Xiaomi Long-Poll: keine Verbindung";
    return POLL_FAILED;
  }
  if (status != 200) return POLL_PENDING;  // the extractor keeps polling on any other status
  LoginFields f;
  LoginParse parsed = parseLogin(sink, f);
  if (!sink.body.empty()) secureZero(&sink.body[0], sink.body.size());
  if (parsed == LOGIN_INCOMPLETE) {
    wipe(f.ssecurity);
    return POLL_PENDING;  // headers came, the body did not: Xiaomi is still waiting for the scan
  }
  bool ok = parsed == LOGIN_OK && digitsOnly(f.userId) && !f.ssecurity.empty() && f.location.compare(0, 8, "https://") == 0;
  if (!ok) {
    err = parsed == LOGIN_TOO_LONG ? "Xiaomi Long-Poll: Antwort zu lang" : "Xiaomi Long-Poll: Antwort unvollstaendig";
    if (!f.code.empty()) err += " (code " + f.code + ")";
    wipe(f.ssecurity);
    wipe(f.location);
    return POLL_FAILED;
  }
  userId_ = f.userId;
  ssecurity_ = f.ssecurity;
  location_ = f.location;
  wipe(f.ssecurity);
  wipe(f.location);
  return POLL_DONE;
}

bool XiaomiSession::fetchServiceToken(std::string& err) {
  std::string url = location_;
  for (int hop = 0; hop < 6; hop++) {
    std::string host, rest;
    if (!splitUrl(url, host, rest) || url.compare(0, 8, "https://") != 0) {
      wipe(url);
      err = "Xiaomi serviceToken: unbrauchbare Adresse";
      return false;
    }
    HttpRequest req;
    req.url = url;
    req.headers.push_back(std::make_pair("User-Agent", kLoginAgent));
    req.headers.push_back(std::make_pair("Accept-Encoding", kAcceptIdentity));
    req.headers.push_back(std::make_pair("Content-Type", "application/x-www-form-urlencoded"));
    std::string cookie = jar_.headerFor(host, {});
    if (!cookie.empty()) req.headers.push_back(std::make_pair("Cookie", cookie));
    BodySink sink(256, &jar_, host);
    int status = httpPerform(req, sink);
    if (status >= 300 && status < 400 && !sink.location.empty()) {
      url = resolveUrl(url, sink.location);
      continue;
    }
    wipe(url);
    if (status != 200) {
      err = status < 0 ? "Xiaomi serviceToken: keine Verbindung" : "Xiaomi serviceToken: HTTP " + std::to_string(status);
      return false;
    }
    if (!jar_.get("serviceToken", serviceToken_) || serviceToken_.empty()) {
      err = "Xiaomi serviceToken: Cookie fehlt";
      return false;
    }
    return true;
  }
  wipe(url);
  err = "Xiaomi serviceToken: zu viele Weiterleitungen";
  return false;
}

// Body of an API answer: base64 text -> RC4 -> JSON, piece by piece.
struct ApiSink : HttpSink {
  ApiSink(const std::string& signedNonce, JsonHandler& handler, CookieJar& jar, const std::string& host)
      : sax(handler, 256), cookies(jar), requestHost(host) {
    rc4Init(rc4, signedNonce);
  }
  void header(const char* name, const char* value) override {
    if (equalsIgnoreCase(name, "Set-Cookie")) cookies.setFromHeader(requestHost, value);
  }
  void status(int code) override { ok = code == 200; }
  void data(const char* bytes, size_t len) override {
    if (!ok) return;
    uint8_t buf[192];
    while (len) {
      size_t take = len < sizeof buf ? len : sizeof buf;
      size_t n = b64.feed(bytes, take, buf);
      rc4.process(buf, buf, n);
      sax.feed((const char*)buf, n);
      bytes += take;
      len -= take;
    }
  }
  Rc4 rc4;
  B64Stream b64;
  JsonSax sax;
  CookieJar& cookies;
  std::string requestHost;
  bool ok = false;
};

// Wraps the caller's handler to also pick up the API's own code and message.
struct ApiEnvelope : JsonHandler {
  ApiEnvelope(JsonHandler& inner, std::string& code, std::string& message) : in(inner), c(code), m(message) {}
  void objectStart(const std::string& p) override { in.objectStart(p); }
  void objectEnd(const std::string& p) override { in.objectEnd(p); }
  void value(const std::string& p, const std::string& v, bool s) override {
    if (p == "code") c = v;
    else if (p == "message") m = v;
    in.value(p, v, s);
  }
  JsonHandler& in;
  std::string& c;
  std::string& m;
};

int XiaomiSession::apiCall(const char* server, const char* path, const std::string& dataJson, JsonHandler& handler,
                           std::string& apiCode, std::string& apiMessage) {
  const std::string host = (strcmp(server, "cn") == 0 ? std::string() : std::string(server) + ".") + "api.io.mi.com";

  uint8_t nonceRaw[12];
  randomBytes(nonceRaw, 8);
  uint32_t minutes = (uint32_t)(nowMillis() / 60000ULL);
  nonceRaw[8] = (uint8_t)(minutes >> 24);
  nonceRaw[9] = (uint8_t)(minutes >> 16);
  nonceRaw[10] = (uint8_t)(minutes >> 8);
  nonceRaw[11] = (uint8_t)minutes;
  const std::string nonce = b64encode(nonceRaw, 12);
  std::string signedNonce = xiaomiSignedNonce(ssecurity_, nonce);

  // The signature covers the path without "/app".
  std::vector<std::pair<std::string, std::string>> params;
  params.push_back(std::make_pair("data", dataJson));
  params.push_back(std::make_pair("rc4_hash__", xiaomiSignature("POST", path, signedNonce, params)));
  for (size_t k = 0; k < params.size(); k++) params[k].second = xiaomiRc4(signedNonce, params[k].second);
  params.push_back(std::make_pair("signature", xiaomiSignature("POST", path, signedNonce, params)));
  params.push_back(std::make_pair("ssecurity", ssecurity_));
  params.push_back(std::make_pair("_nonce", nonce));

  HttpRequest req;
  req.method = "POST";
  req.timeoutMs = apiTimeoutMs;
  req.hasBody = true;  // empty body, everything travels in the query like in the extractor
  req.url = "https://" + host + "/app" + path + "?";
  for (size_t k = 0; k < params.size(); k++) {
    if (k) req.url += "&";
    req.url += params[k].first + "=" + urlEncode(params[k].second);
  }
  req.headers.push_back(std::make_pair("Accept-Encoding", kAcceptIdentity));
  req.headers.push_back(std::make_pair("User-Agent", agent_));
  req.headers.push_back(std::make_pair("Content-Type", "application/x-www-form-urlencoded"));
  req.headers.push_back(std::make_pair("x-xiaomi-protocal-flag-cli", "PROTOCAL-HTTP2"));
  req.headers.push_back(std::make_pair("MIOT-ENCRYPT-ALGORITHM", "ENCRYPT-RC4"));
  std::vector<std::pair<std::string, std::string>> extra;
  extra.push_back(std::make_pair("userId", userId_));
  extra.push_back(std::make_pair("yetAnotherServiceToken", serviceToken_));
  extra.push_back(std::make_pair("serviceToken", serviceToken_));
  extra.push_back(std::make_pair("locale", "en_GB"));
  extra.push_back(std::make_pair("timezone", "GMT+02:00"));
  extra.push_back(std::make_pair("is_daylight", "1"));
  extra.push_back(std::make_pair("dst_offset", "3600000"));
  extra.push_back(std::make_pair("channel", "MI_APP_STORE"));
  req.headers.push_back(std::make_pair("Cookie", jar_.headerFor(host, extra)));

  ApiEnvelope envelope(handler, apiCode, apiMessage);
  ApiSink sink(signedNonce, envelope, jar_, host);
  int status = httpPerform(req, sink);

  wipe(signedNonce);
  wipe(req.url);
  for (size_t k = 0; k < req.headers.size(); k++) wipe(req.headers[k].second);
  for (size_t k = 0; k < extra.size(); k++) wipe(extra[k].second);
  for (size_t k = 0; k < params.size(); k++) wipe(params[k].second);
  if (status == 200 && (sink.sax.error() || sink.b64.bad || !sink.sax.rootDone())) return -3;
  return status;
}

struct Home {
  std::string id, owner;
};

struct HomesHandler : JsonHandler {
  HomesHandler(std::vector<Home>& out, const std::string& owner) : homes(out), userId(owner) {}
  void value(const std::string& path, const std::string& v, bool) override {
    if (path == "result.homelist[].id" && digitsOnly(v)) {
      Home h;
      h.id = v;
      h.owner = userId;
      homes.push_back(h);
    }
  }
  std::vector<Home>& homes;
  std::string userId;
};

struct SharedHomesHandler : JsonHandler {
  explicit SharedHomesHandler(std::vector<Home>& out) : homes(out) {}
  void objectStart(const std::string& path) override {
    if (path == "result.share.share_family[]") cur = Home();
  }
  void value(const std::string& path, const std::string& v, bool) override {
    if (path == "result.share.share_family[].home_id") cur.id = v;
    else if (path == "result.share.share_family[].home_owner") cur.owner = v;
  }
  void objectEnd(const std::string& path) override {
    if (path == "result.share.share_family[]" && digitsOnly(cur.id) && digitsOnly(cur.owner)) homes.push_back(cur);
  }
  std::vector<Home>& homes;
  Home cur;
};

struct DevicesHandler : JsonHandler {
  DevicesHandler(std::vector<XiaomiFan>& out, const char* srv, int& seen) : fans(out), server(srv), devicesSeen(seen) {}
  void objectStart(const std::string& path) override {
    if (path == "result.device_info[]") cur = XiaomiFan();
  }
  void value(const std::string& path, const std::string& v, bool) override {
    static const char prefix[] = "result.device_info[].";
    if (path.compare(0, sizeof(prefix) - 1, prefix) != 0) return;
    const char* key = path.c_str() + sizeof(prefix) - 1;
    if (!strcmp(key, "did")) cur.did = v;
    else if (!strcmp(key, "name")) cur.name = v;
    else if (!strcmp(key, "model")) cur.model = v;
    else if (!strcmp(key, "token")) cur.token = v;
    else if (!strcmp(key, "localip")) cur.ip = v;
    else if (!strcmp(key, "isOnline")) cur.online = v == "true";
  }
  void objectEnd(const std::string& path) override {
    if (path != "result.device_info[]") return;
    devicesSeen++;
    if (xiaomiModelSupported(cur.model) && xiaomiTokenValid(cur.token)) {
      cur.server = server;
      for (size_t k = 0; k < cur.token.size(); k++) {
        if (cur.token[k] >= 'A' && cur.token[k] <= 'F') cur.token[k] = (char)(cur.token[k] + 32);
      }
      for (size_t k = 0; k < fans.size(); k++) {
        if (!cur.did.empty() ? fans[k].did == cur.did : fans[k].token == cur.token) return;  // same fan, other home or region
      }
      if (cur.name.empty()) cur.name = cur.model;
      fans.push_back(cur);
    }
    wipe(cur.token);
  }
  std::vector<XiaomiFan>& fans;
  const char* server;
  int& devicesSeen;
  XiaomiFan cur;
};

XiaomiSession::RegionResult XiaomiSession::fansOnServer(const char* server, std::vector<XiaomiFan>& out, int& devicesSeen,
                                                        std::string& err) {
  if (serviceToken_.empty() || ssecurity_.empty() || userId_.empty()) {
    err = "nicht angemeldet";
    return REGION_REFUSED;
  }
  std::vector<Home> homes;
  std::string code, message;

  HomesHandler hh(homes, userId_);
  int status = apiCall(server, "/v2/homeroom/gethome",
                       "{\"fg\": true, \"fetch_share\": true, \"fetch_share_dev\": true, \"limit\": 300, \"app_ver\": 7}", hh,
                       code, message);
  if (status == -3) {
    err = std::string(server) + ": Antwort nicht lesbar";
    return REGION_NETWORK;
  }
  if (status < 0) {
    err = std::string(server) + ": keine Verbindung";
    return REGION_NETWORK;
  }
  if (status != 200) {
    err = std::string(server) + ": HTTP " + std::to_string(status);
    return REGION_REFUSED;
  }
  if (!code.empty() && code != "0") err = std::string(server) + ": Xiaomi meldet code " + code + " " + message;

  // Shared homes. A failure here is not fatal, the extractor treats it the same way.
  SharedHomesHandler sh(homes);
  apiCall(server, "/v2/user/get_device_cnt", "{ \"fetch_own\": true, \"fetch_share\": true}", sh, code, message);

  for (size_t k = 0; k < homes.size(); k++) {
    DevicesHandler dh(out, server, devicesSeen);
    const std::string data = "{\"home_owner\": " + homes[k].owner + ",\"home_id\": " + homes[k].id +
                             ",  \"limit\": 200,  \"get_split_device\": true, \"support_smart_home\": true}";
    apiCall(server, "/v2/home/home_device_list", data, dh, code, message);
  }
  return REGION_OK;
}

}  // namespace proto
