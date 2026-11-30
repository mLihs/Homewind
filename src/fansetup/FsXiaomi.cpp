#include "FsXiaomi.h"

#include <stdlib.h>
#include <string.h>

#include "FsCrypto.h"

namespace fansetup {

static const int kTooLong = -4;  // a request did not fit into its buffer; nothing was sent

const char* const kXiaomiServers[8] = {"de", "i2", "us", "sg", "ru", "in", "tw", "cn"};

bool xiaomiServerKnown(const char* server) {
  for (size_t k = 0; k < 8; k++) {
    if (!strcmp(server, kXiaomiServers[k])) return true;
  }
  return false;
}

bool xiaomiModelSupported(const char* model) {
  if (!strcmp(model, "dmaker.fan.1c")) return false;  // switched off in the extractor's catalog
  static const char* const prefixes[] = {"dmaker.fan.", "zhimi.fan.", "xiaomi.fan."};
  for (size_t k = 0; k < 3; k++) {
    if (!strncmp(model, prefixes[k], strlen(prefixes[k]))) return true;
  }
  return false;
}

bool xiaomiTokenValid(const char* t, size_t len) {
  if (len != 32) return false;
  for (size_t k = 0; k < 32; k++) {
    char c = t[k];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
  }
  return true;
}

static bool digitsOnly(const char* s, size_t len) {
  if (len == 0 || len > 20) return false;
  for (size_t k = 0; k < len; k++) {
    if (s[k] < '0' || s[k] > '9') return false;
  }
  return true;
}

// Copies at most outSize-1 bytes without splitting a UTF-8 sequence.
static void utf8Copy(char* out, size_t outSize, const char* s, size_t len) {
  if (len >= outSize) {
    len = outSize - 1;
    while (len > 0 && ((unsigned char)s[len] & 0xC0) == 0x80) len--;
  }
  memcpy(out, s, len);
  out[len] = '\0';
}

void xiaomiSignedNonce(const char* ssecurity, const char* nonce, Buf& out) {
  out.clear();
  uint8_t a[96];
  size_t na = 0, nb = 0;
  if (b64decode(ssecurity, strlen(ssecurity), a, 48, na) && b64decode(nonce, strlen(nonce), a + na, sizeof a - na, nb)) {
    uint8_t h[32];
    sha256(a, na + nb, h);
    b64encode(out, h, 32);
    secureZero(h, sizeof h);
  }
  secureZero(a, sizeof a);
}

void xiaomiSignature(const char* method, const char* path, const char* signedNonce, const XiaomiParam* params, size_t count,
                     Buf& out) {
  out.clear();
  Fixed<1024> s;
  s.add(method).add('&').add(path);
  for (size_t k = 0; k < count; k++) s.add('&').add(params[k].name).add('=').add(params[k].value);
  s.add('&').add(signedNonce);
  if (!s.overflow()) {
    uint8_t h[20];
    sha1((const uint8_t*)s.c_str(), s.size(), h);
    b64encode(out, h, 20);
  }
  s.wipe();
}

static void rc4Init(Rc4& rc4, const char* signedNonce) {
  uint8_t key[48];
  size_t n = 0;
  if (!b64decode(signedNonce, strlen(signedNonce), key, sizeof key, n)) n = 0;
  rc4.init(key, n);
  rc4.skip(1024);
  secureZero(key, sizeof key);
}

void xiaomiRc4(const char* signedNonce, const char* plain, size_t len, Buf& out) {
  out.clear();
  Rc4 rc4;
  rc4Init(rc4, signedNonce);
  uint8_t chunk[48];  // a multiple of 3, so the base64 pieces join up
  while (len) {
    size_t n = len < sizeof chunk ? len : sizeof chunk;
    rc4.process((const uint8_t*)plain, chunk, n);
    b64encode(out, chunk, n);
    plain += n;
    len -= n;
  }
  secureZero(chunk, sizeof chunk);
  secureZero(&rc4, sizeof rc4);
}

static const char* const kAcceptIdentity = "identity";
// The extractor's QR login runs with the plain requests agent; only the API calls use the Mi Home one.
static const char* const kLoginAgent = "python-requests/2.32.3";

XiaomiSession::XiaomiSession() {
  // Same shape as the Mi Home app agent the extractor sends.
  uint8_t r[31];
  randomBytes(r, sizeof r);
  size_t n = 0;
  for (int k = 0; k < 18; k++) agent_[n++] = (char)('a' + r[13 + k] % 26);
  agent_[n++] = '-';
  for (int k = 0; k < 13; k++) agent_[n++] = (char)('A' + r[k] % 5);
  copyText(agent_ + n, sizeof agent_ - n, " APP/com.xiaomi.mihome APPV/10.5.201");
}

void XiaomiSession::wipeSecrets() {
  ssecurity_.wipe();
  serviceToken_.wipe();
  location_.wipe();
  lpUrl_.wipe();
  userId_.wipe();
  jar_.clear();
  login_.reset();
  body_.wipe();
  loc_.wipe();
  url_.wipe();
  cookie_.wipe();
  str_.wipe();
  apiStr_.wipe();
  data_.wipe();
  hash_.wipe();
  sig_.wipe();
  signedNonce_.wipe();
}

void XiaomiSession::LoginFields::reset() {
  qr.wipe();
  loginUrl.wipe();
  lp.wipe();
  timeout.wipe();
  code.wipe();
  userId.wipe();
  ssecurity.wipe();
  location.wipe();
  tooLong = false;
}

void XiaomiSession::LoginFields::value(const char* path, const Buf& v, bool) {
  Buf* f = nullptr;
  if (!strcmp(path, "qr")) f = &qr;
  else if (!strcmp(path, "loginUrl")) f = &loginUrl;
  else if (!strcmp(path, "lp")) f = &lp;
  else if (!strcmp(path, "timeout")) f = &timeout;
  else if (!strcmp(path, "userId")) f = &userId;
  else if (!strcmp(path, "ssecurity")) f = &ssecurity;
  else if (!strcmp(path, "location")) f = &location;
  else if (!strcmp(path, "code")) f = &code;
  if (!f) return;
  f->set(v.c_str(), v.size());
  if (f->overflow()) tooLong = true;
}

// Login answers start with "&&&START&&&" and are small.
XiaomiSession::LoginParse XiaomiSession::parseLogin(const BodySink& sink) {
  static const char marker[] = "&&&START&&&";
  login_.reset();
  const size_t start = sink.body.startsWith(marker) ? sizeof(marker) - 1 : 0;
  JsonSax sax(login_, str_);
  sax.feed(sink.body.c_str() + start, sink.body.size() - start);
  str_.wipe();
  if (sink.truncated || sax.truncated() || login_.tooLong) return LOGIN_TOO_LONG;  // never work with a cut URL or key
  return !sax.error() && sax.rootDone() ? LOGIN_OK : LOGIN_INCOMPLETE;
}

static void httpError(Buf& err, const char* step, int status) {
  err.set("Xiaomi ").add(step).add(": ");
  if (status < 0) err.add("no connection");
  else err.add("HTTP ").addUInt((unsigned)status);
}

bool XiaomiSession::start(XiaomiQr& qr, Buf& err) {
  wipeSecrets();
  url_.set("https://account.xiaomi.com/longPolling/loginUrl?_qrsize=480&qs=");
  urlEncode(url_, "%3Fsid%3Dxiaomiio%26_json%3Dtrue");
  url_.add("&callback=");
  urlEncode(url_, "https://sts.api.io.mi.com/sts");
  url_.add("&_hasLogo=false&sid=xiaomiio&serviceParam=&_locale=en_GB&_dc=").addUInt(nowMillis());
  HttpRequest req;
  req.url = url_.c_str();
  req.addHeader("User-Agent", kLoginAgent);
  req.addHeader("Accept-Encoding", kAcceptIdentity);
  BodySink sink(body_, loc_, &jar_, "account.xiaomi.com");
  int status = httpPerform(req, sink);
  if (status != 200) {
    httpError(err, "loginUrl", status);
    return false;
  }
  const bool parsed = parseLogin(sink) == LOGIN_OK;
  if (!parsed || login_.qr.empty() || login_.lp.empty() || !urlHost(login_.lp.c_str(), host_) ||
      !login_.qr.startsWith("https://") || !login_.lp.startsWith("https://") ||
      !copyText(qr.qrUrl, sizeof qr.qrUrl, login_.qr.c_str()) ||
      !copyText(qr.loginUrl, sizeof qr.loginUrl, login_.loginUrl.c_str())) {
    err.set("Xiaomi loginUrl: answer without a usable QR code");
    return false;
  }
  qr.timeoutS = login_.timeout.empty() ? 120 : atoi(login_.timeout.c_str());
  if (qr.timeoutS <= 0 || qr.timeoutS > 600) qr.timeoutS = 120;
  lpUrl_.set(login_.lp.c_str());
  login_.reset();
  return true;
}

XiaomiSession::PollResult XiaomiSession::pollLogin(Buf& err) {
  if (lpUrl_.empty() || !urlHost(lpUrl_.c_str(), host_)) {
    err.set("no login started");
    return POLL_FAILED;
  }
  HttpRequest req;
  req.url = lpUrl_.c_str();
  req.timeoutMs = pollTimeoutMs;
  req.addHeader("User-Agent", kLoginAgent);
  req.addHeader("Accept-Encoding", kAcceptIdentity);
  jar_.headerFor(host_.c_str(), nullptr, 0, cookie_);
  if (cookie_.overflow()) {
    err.set("Xiaomi long poll: cookies too long");
    return POLL_FAILED;
  }
  if (!cookie_.empty()) req.addHeader("Cookie", cookie_.c_str());
  BodySink sink(body_, loc_, &jar_, host_.c_str());
  int status = httpPerform(req, sink);
  cookie_.wipe();
  if (status == HTTP_TIMEOUT) return POLL_PENDING;  // not scanned yet
  if (status == HTTP_NO_CONNECTION) {
    err.set("Xiaomi long poll: no connection");
    return POLL_FAILED;
  }
  if (status != 200) return POLL_PENDING;  // the extractor keeps polling on any other status
  LoginParse parsed = parseLogin(sink);
  body_.wipe();
  if (parsed == LOGIN_INCOMPLETE) {
    login_.reset();
    return POLL_PENDING;  // headers came, the body did not: Xiaomi is still waiting for the scan
  }
  bool ok = parsed == LOGIN_OK && digitsOnly(login_.userId.c_str(), login_.userId.size()) && !login_.ssecurity.empty() &&
            login_.location.startsWith("https://");
  if (!ok) {
    err.set(parsed == LOGIN_TOO_LONG ? "Xiaomi long poll: answer too long" : "Xiaomi long poll: answer incomplete");
    if (!login_.code.empty()) err.add(" (code ").add(login_.code).add(')');
    login_.reset();
    return POLL_FAILED;
  }
  userId_.set(login_.userId.c_str());
  ssecurity_.set(login_.ssecurity.c_str());
  location_.set(login_.location.c_str());
  login_.reset();
  return POLL_DONE;
}

bool XiaomiSession::fetchServiceToken(Buf& err) {
  url_.set(location_.c_str());
  for (int hop = 0; hop < 6; hop++) {
    if (stopRequested && stopRequested()) {
      url_.wipe();
      err.set("Cancelled");
      return false;
    }
    if (!url_.startsWith("https://") || !urlHost(url_.c_str(), host_)) {
      url_.wipe();
      err.set("Xiaomi serviceToken: unusable address");
      return false;
    }
    HttpRequest req;
    req.url = url_.c_str();
    req.addHeader("User-Agent", kLoginAgent);
    req.addHeader("Accept-Encoding", kAcceptIdentity);
    req.addHeader("Content-Type", "application/x-www-form-urlencoded");
    jar_.headerFor(host_.c_str(), nullptr, 0, cookie_);
    if (!cookie_.empty() && !cookie_.overflow()) req.addHeader("Cookie", cookie_.c_str());
    BodySink sink(body_, loc_, &jar_, host_.c_str());
    int status = httpPerform(req, sink);
    cookie_.wipe();
    body_.wipe();
    if (status >= 300 && status < 400 && !loc_.empty()) {
      resolveUrl(url_.c_str(), loc_.c_str(), str_);
      url_.set(str_.c_str());
      str_.wipe();
      loc_.wipe();
      if (url_.overflow()) break;
      continue;
    }
    url_.wipe();
    if (status != 200) {
      httpError(err, "serviceToken", status);
      return false;
    }
    if (!jar_.get("serviceToken", serviceToken_) || serviceToken_.empty()) {
      err.set(jar_.overflow() ? "Xiaomi serviceToken: cookies too long" : "Xiaomi serviceToken: cookie missing");
      return false;
    }
    location_.wipe();
    return true;
  }
  url_.wipe();
  err.set("Xiaomi serviceToken: too many redirects");
  return false;
}

// Body of an API answer: base64 text -> RC4 -> JSON, piece by piece.
struct ApiSink : HttpSink {
  ApiSink(const char* signedNonce, JsonHandler& handler, Buf& str, CookieJar& jar, const char* host)
      : sax(handler, str), cookies(jar), requestHost(host) {
    rc4Init(rc4, signedNonce);
  }
  ~ApiSink() { secureZero(&rc4, sizeof rc4); }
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
    secureZero(buf, sizeof buf);
  }
  Rc4 rc4;
  B64Stream b64;
  JsonSax sax;
  CookieJar& cookies;
  const char* requestHost;
  bool ok = false;
};

// Wraps the caller's handler to also pick up the API's own code and message.
struct ApiEnvelope : JsonHandler {
  ApiEnvelope(JsonHandler& inner, Buf& code, Buf& message) : in(inner), c(code), m(message) {}
  void objectStart(const char* p) override { in.objectStart(p); }
  void objectEnd(const char* p) override { in.objectEnd(p); }
  void value(const char* p, const Buf& v, bool s) override {
    if (!strcmp(p, "code")) c.set(v.c_str(), v.size());
    else if (!strcmp(p, "message")) m.set(v.c_str(), v.size());
    in.value(p, v, s);
  }
  JsonHandler& in;
  Buf& c;
  Buf& m;
};

int XiaomiSession::apiCall(const char* server, const char* path, const char* dataJson, JsonHandler& handler, Buf& apiCode,
                           Buf& apiMessage) {
  apiCode.clear();
  apiMessage.clear();
  host_.clear();
  if (strcmp(server, "cn") != 0) host_.add(server).add('.');
  host_.add("api.io.mi.com");

  uint8_t nonceRaw[12];
  randomBytes(nonceRaw, 8);
  uint32_t minutes = (uint32_t)(nowMillis() / 60000ULL);
  nonceRaw[8] = (uint8_t)(minutes >> 24);
  nonceRaw[9] = (uint8_t)(minutes >> 16);
  nonceRaw[10] = (uint8_t)(minutes >> 8);
  nonceRaw[11] = (uint8_t)minutes;
  Fixed<24> nonce;
  b64encode(nonce, nonceRaw, 12);
  xiaomiSignedNonce(ssecurity_.c_str(), nonce.c_str(), signedNonce_);

  // The signature covers the path without "/app".
  XiaomiParam plain[1] = {{"data", dataJson}};
  xiaomiSignature("POST", path, signedNonce_.c_str(), plain, 1, hash_);
  xiaomiRc4(signedNonce_.c_str(), dataJson, strlen(dataJson), data_);
  xiaomiRc4(signedNonce_.c_str(), hash_.c_str(), hash_.size(), sig_);
  XiaomiParam enc[2] = {{"data", data_.c_str()}, {"rc4_hash__", sig_.c_str()}};
  Fixed<64> signature;
  xiaomiSignature("POST", path, signedNonce_.c_str(), enc, 2, signature);

  url_.set("https://").add(host_).add("/app").add(path).add("?data=");
  urlEncode(url_, data_.c_str());
  url_.add("&rc4_hash__=");
  urlEncode(url_, sig_.c_str());
  url_.add("&signature=");
  urlEncode(url_, signature.c_str());
  url_.add("&ssecurity=");
  urlEncode(url_, ssecurity_.c_str());
  url_.add("&_nonce=");
  urlEncode(url_, nonce.c_str());

  CookieJar::Extra extra[] = {{"userId", userId_.c_str()},       {"yetAnotherServiceToken", serviceToken_.c_str()},
                              {"serviceToken", serviceToken_.c_str()}, {"locale", "en_GB"},
                              {"timezone", "GMT+02:00"},         {"is_daylight", "1"},
                              {"dst_offset", "3600000"},         {"channel", "MI_APP_STORE"}};
  jar_.headerFor(host_.c_str(), extra, sizeof extra / sizeof extra[0], cookie_);

  int status = kTooLong;
  const bool fits = !data_.overflow() && !hash_.overflow() && !sig_.overflow() && !signature.empty() && !url_.overflow() &&
                    !cookie_.overflow();
  if (fits) {
    HttpRequest req;
    req.method = "POST";
    req.url = url_.c_str();
    req.timeoutMs = apiTimeoutMs;
    req.hasBody = true;  // empty body, everything travels in the query like in the extractor
    req.addHeader("Accept-Encoding", kAcceptIdentity);
    req.addHeader("User-Agent", agent_);
    req.addHeader("Content-Type", "application/x-www-form-urlencoded");
    req.addHeader("x-xiaomi-protocal-flag-cli", "PROTOCAL-HTTP2");
    req.addHeader("MIOT-ENCRYPT-ALGORITHM", "ENCRYPT-RC4");
    req.addHeader("Cookie", cookie_.c_str());
    ApiEnvelope envelope(handler, apiCode, apiMessage);
    ApiSink sink(signedNonce_.c_str(), envelope, apiStr_, jar_, host_.c_str());
    status = httpPerform(req, sink);
    if (status == 200 && (sink.sax.error() || sink.b64.bad || !sink.sax.rootDone())) status = HTTP_UNREADABLE;
  }
  signedNonce_.wipe();
  url_.wipe();
  cookie_.wipe();
  data_.wipe();
  hash_.wipe();
  sig_.wipe();
  apiStr_.wipe();
  signature.wipe();
  return status;
}

struct Home {
  char id[24];
  char owner[24];
};
static const size_t kMaxHomes = 16;

struct HomeList {
  Home items[kMaxHomes];
  size_t count = 0;
  void add(const char* id, size_t idLen, const char* owner, size_t ownerLen) {
    if (count >= kMaxHomes || !digitsOnly(id, idLen) || !digitsOnly(owner, ownerLen)) return;
    copyText(items[count].id, sizeof items[count].id, id, idLen);
    copyText(items[count].owner, sizeof items[count].owner, owner, ownerLen);
    count++;
  }
};

struct HomesHandler : JsonHandler {
  HomesHandler(HomeList& out, const Buf& owner) : homes(out), userId(owner) {}
  void value(const char* path, const Buf& v, bool) override {
    if (!strcmp(path, "result.homelist[].id")) homes.add(v.c_str(), v.size(), userId.c_str(), userId.size());
  }
  HomeList& homes;
  const Buf& userId;
};

struct SharedHomesHandler : JsonHandler {
  explicit SharedHomesHandler(HomeList& out) : homes(out) {}
  void objectStart(const char* path) override {
    if (!strcmp(path, "result.share.share_family[]")) {
      id.clear();
      owner.clear();
    }
  }
  void value(const char* path, const Buf& v, bool) override {
    if (!strcmp(path, "result.share.share_family[].home_id")) id.set(v.c_str(), v.size());
    else if (!strcmp(path, "result.share.share_family[].home_owner")) owner.set(v.c_str(), v.size());
  }
  void objectEnd(const char* path) override {
    if (!strcmp(path, "result.share.share_family[]")) homes.add(id.c_str(), id.size(), owner.c_str(), owner.size());
  }
  HomeList& homes;
  Fixed<24> id, owner;
};

struct DevicesHandler : JsonHandler {
  DevicesHandler(XiaomiFanList& out, const char* srv, int& seen) : fans(out), server(srv), devicesSeen(seen) {}
  ~DevicesHandler() { secureZero(&cur, sizeof cur); }
  void objectStart(const char* path) override {
    if (!strcmp(path, "result.device_info[]")) secureZero(&cur, sizeof cur);
  }
  void value(const char* path, const Buf& v, bool) override {
    static const char prefix[] = "result.device_info[].";
    if (strncmp(path, prefix, sizeof(prefix) - 1) != 0) return;
    const char* key = path + sizeof(prefix) - 1;
    if (!strcmp(key, "did")) copyText(cur.did, sizeof cur.did, v.c_str(), v.size());
    else if (!strcmp(key, "name")) utf8Copy(cur.name, sizeof cur.name, v.c_str(), v.size());
    else if (!strcmp(key, "model")) copyText(cur.model, sizeof cur.model, v.c_str(), v.size());
    else if (!strcmp(key, "token")) copyText(cur.token, sizeof cur.token, v.c_str(), v.size());
    else if (!strcmp(key, "localip")) copyText(cur.ip, sizeof cur.ip, v.c_str(), v.size());
    else if (!strcmp(key, "isOnline")) cur.online = v.equals("true");
  }
  void objectEnd(const char* path) override {
    if (strcmp(path, "result.device_info[]") != 0) return;
    devicesSeen++;
    if (xiaomiModelSupported(cur.model) && xiaomiTokenValid(cur.token, strlen(cur.token))) {
      copyText(cur.server, sizeof cur.server, server);
      for (char* c = cur.token; *c; c++) {
        if (*c >= 'A' && *c <= 'F') *c = (char)(*c + 32);
      }
      for (size_t k = 0; k < fans.count; k++) {
        const XiaomiFan& f = fans.items[k];
        if (cur.did[0] ? !strcmp(f.did, cur.did) : !strcmp(f.token, cur.token)) {  // same fan, other home or region
          secureZero(&cur, sizeof cur);
          return;
        }
      }
      if (!cur.name[0]) copyText(cur.name, sizeof cur.name, cur.model);
      if (fans.count < XiaomiFanList::kMax) memcpy(&fans.items[fans.count++], &cur, sizeof cur);
      else fans.full = true;
    }
    secureZero(&cur, sizeof cur);
  }
  XiaomiFanList& fans;
  const char* server;
  int& devicesSeen;
  XiaomiFan cur;
};

XiaomiSession::RegionResult XiaomiSession::fansOnServer(const char* server, XiaomiFanList& out, int& devicesSeen, Buf& err) {
  err.clear();
  if (!loggedIn()) {
    err.set("not logged in");
    return REGION_REFUSED;
  }
  HomeList homes;
  Fixed<16> code;
  Fixed<128> message;

  HomesHandler hh(homes, userId_);
  int status = apiCall(server, "/v2/homeroom/gethome",
                       "{\"fg\": true, \"fetch_share\": true, \"fetch_share_dev\": true, \"limit\": 300, \"app_ver\": 7}", hh,
                       code, message);
  if (status == HTTP_UNREADABLE || status == kTooLong) {
    err.set(server).add(status == kTooLong ? ": request too long" : ": answer unreadable");
    return REGION_NETWORK;
  }
  if (status < 0) {
    err.set(server).add(": no connection");
    return REGION_NETWORK;
  }
  if (status != 200) {
    err.set(server).add(": HTTP ").addUInt((unsigned)status);
    return REGION_REFUSED;
  }
  if (!code.empty() && !code.equals("0")) err.set(server).add(": Xiaomi reports code ").add(code).add(' ').add(message);

  // Shared homes. A failure here is not fatal, the extractor treats it the same way.
  if (stopRequested && stopRequested()) return REGION_OK;
  SharedHomesHandler sh(homes);
  apiCall(server, "/v2/user/get_device_cnt", "{ \"fetch_own\": true, \"fetch_share\": true}", sh, code, message);

  for (size_t k = 0; k < homes.count; k++) {
    if (stopRequested && stopRequested()) break;
    DevicesHandler dh(out, server, devicesSeen);
    Fixed<160> data;
    data.add("{\"home_owner\": ").add(homes.items[k].owner).add(",\"home_id\": ").add(homes.items[k].id);
    data.add(",  \"limit\": 200,  \"get_split_device\": true, \"support_smart_home\": true}");
    apiCall(server, "/v2/home/home_device_list", data.c_str(), dh, code, message);
  }
  return REGION_OK;
}

}  // namespace fansetup
