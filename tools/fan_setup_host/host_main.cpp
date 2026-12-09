// Runs the device's fan setup cloud code against the fake cloud and prints what it found as JSON.
// Test data only: tokens and credentials are printed in full here so the test can compare them.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <memory>
#include <string>

#include "FsBuf.h"
#include "FsCrypto.h"
#include "FsDyson.h"
#include "FsHttp.h"
#include "FsJson.h"
#include "FsXiaomi.h"

using namespace fansetup;

static std::string q(const char* s) {
  std::string out(strlen(s) * 6 + 3, '\0');
  Buf b(&out[0], out.size());
  jsonEscape(b, s);
  return "\"" + std::string(b.c_str()) + "\"";
}
static std::string q(const std::string& s) { return q(s.c_str()); }

static int runSelfTest() {
  Fixed<256> detail;
  bool ok = cryptoSelfTest(detail);
  printf("{\"selftest\":%s}\n", q(detail.c_str()).c_str());
  return ok ? 0 : 1;
}

static int runXiaomi() {
  std::unique_ptr<XiaomiSession> x(new XiaomiSession());
  x->pollTimeoutMs = 1000;
  x->apiTimeoutMs = 3000;
  std::unique_ptr<XiaomiQr> qr(new XiaomiQr());
  Fixed<256> err;
  if (!x->start(*qr, err)) {
    printf("{\"error\":%s}\n", q(err.c_str()).c_str());
    return 1;
  }
  int polls = 0;
  XiaomiSession::PollResult r = XiaomiSession::POLL_PENDING;
  uint64_t deadline = nowMillis() + (uint64_t)qr->timeoutS * 1000ULL;
  while (r == XiaomiSession::POLL_PENDING && nowMillis() < deadline) {
    r = x->pollLogin(err);
    polls++;
  }
  if (r != XiaomiSession::POLL_DONE) {
    printf("{\"error\":%s,\"polls\":%d}\n", q(err.empty() ? "QR expired" : err.c_str()).c_str(), polls);
    return 1;
  }
  if (!x->fetchServiceToken(err)) {
    printf("{\"error\":%s}\n", q(err.c_str()).c_str());
    return 1;
  }
  std::unique_ptr<XiaomiFanList> fans(new XiaomiFanList());
  std::string regions = "{";
  int seen = 0;
  for (int k = 0; k < 8; k++) {
    Fixed<256> rerr;
    XiaomiSession::RegionResult rr = x->fansOnServer(kXiaomiServers[k], *fans, seen, rerr);
    if (k) regions += ",";
    regions += q(kXiaomiServers[k]) + ":" +
               q(std::string(rr == XiaomiSession::REGION_OK ? "ok" : rr == XiaomiSession::REGION_REFUSED ? "refused" : "network") +
                 (rerr.empty() ? "" : std::string(" | ") + rerr.c_str()));
  }
  regions += "}";
  std::string out = "{\"qr\":" + q(qr->qrUrl) + ",\"loginUrl\":" + q(qr->loginUrl) + ",\"timeout\":" + std::to_string(qr->timeoutS) +
                    ",\"polls\":" + std::to_string(polls) + ",\"devicesSeen\":" + std::to_string(seen) + ",\"regions\":" + regions +
                    ",\"full\":" + (fans->full ? "true" : "false") + ",\"fans\":[";
  for (size_t k = 0; k < fans->count; k++) {
    const XiaomiFan& f = fans->items[k];
    if (k) out += ",";
    out += "{\"did\":" + q(f.did) + ",\"name\":" + q(f.name) + ",\"model\":" + q(f.model) + ",\"token\":" + q(f.token) +
           ",\"ip\":" + q(f.ip) + ",\"server\":" + q(f.server) + ",\"online\":" + (f.online ? "true" : "false") + "}";
  }
  out += "]}";
  puts(out.c_str());
  return 0;
}

static int runDyson(const char* email, const char* code, const char* password, const char* userAgent) {
  std::unique_ptr<DysonSession> d(new DysonSession());
  d->timeoutMs = 3000;
  if (userAgent && *userAgent) copyText(d->userAgent, sizeof d->userAgent, userAgent);
  Fixed<256> err;
  int status = d->requestCode(email, err);
  if (status != 200) {
    printf("{\"step\":\"code\",\"status\":%d,\"error\":%s}\n", status, q(err.c_str()).c_str());
    return 1;
  }
  status = d->verify(email, code, password, err);
  if (status != 200) {
    printf("{\"step\":\"verify\",\"status\":%d,\"error\":%s}\n", status, q(err.c_str()).c_str());
    return 1;
  }
  std::unique_ptr<DysonDeviceList> devices(new DysonDeviceList());
  status = d->manifest(*devices, err);
  if (status != 200) {
    printf("{\"step\":\"manifest\",\"status\":%d,\"error\":%s}\n", status, q(err.c_str()).c_str());
    return 1;
  }
  std::string out = "{\"devices\":[";
  for (size_t k = 0; k < devices->count; k++) {
    const DysonDevice& v = devices->items[k];
    if (k) out += ",";
    out += "{\"name\":" + q(v.name) + ",\"model\":" + q(v.model) + ",\"serial\":" + q(v.serial) + ",\"type\":" + q(v.type) +
           ",\"mqttType\":" + q(v.mqttType) + ",\"credential\":" + q(v.credential) + ",\"support\":" +
           q(dysonSupportName(v.support)) + "}";
  }
  out += "]}";
  puts(out.c_str());
  return 0;
}

// ---- unit checks for the small helpers -------------------------------------------------------
static std::string gFailed;
#define CHECK(cond) \
  do { \
    if (!(cond)) gFailed += std::string(#cond) + " | "; \
  } while (0)

struct Trace : JsonHandler {
  std::string log;
  void objectStart(const char* p) override { log += std::string("{") + p + " "; }
  void objectEnd(const char* p) override { log += std::string("}") + p + " "; }
  void value(const char* p, const Buf& v, bool s) override {
    log += std::string(p) + "=" + (s ? "'" + std::string(v.c_str(), v.size()) + "'" : std::string(v.c_str())) + " ";
  }
};

static std::string trace(const std::string& json, size_t maxString = 64, bool* truncated = nullptr, bool* error = nullptr,
                         bool* done = nullptr) {
  Trace t;
  std::string mem(maxString + 1, '\0');
  Buf str(&mem[0], mem.size());
  JsonSax sax(t, str);
  for (size_t k = 0; k < json.size(); k++) sax.feed(json.data() + k, 1);  // one byte at a time
  if (truncated) *truncated = sax.truncated();
  if (error) *error = sax.error();
  if (done) *done = sax.rootDone();
  return t.log;
}

static std::string resolved(const char* base, const char* loc) {
  Fixed<512> out;
  resolveUrl(base, loc, out);
  return out.c_str();
}

static std::string cookies(const CookieJar& jar, const char* host, const CookieJar::Extra* extra = nullptr, size_t n = 0) {
  Fixed<1024> out;
  jar.headerFor(host, extra, n, out);
  return out.c_str();
}

static int runUnit() {
  // Bounded buffers
  Fixed<6> small;
  small.set("abc").add("de");
  CHECK(small.equals("abcde") && !small.overflow());
  small.add('f');
  CHECK(small.overflow() && small.equals("abcde"));
  small.clear();
  CHECK(!small.overflow() && small.empty());
  char arr[4];
  CHECK(copyText(arr, sizeof arr, "abc") && !strcmp(arr, "abc"));
  CHECK(!copyText(arr, sizeof arr, "abcd") && arr[0] == '\0');
  small.set("x").addUInt(18446744073709551615ULL);
  CHECK(small.overflow());

  // URLs
  const char* base = "https://sts.api.io.mi.com/a/b?x=1";
  CHECK(resolved(base, "https://other.mi.com/p?q=1") == "https://other.mi.com/p?q=1");
  CHECK(resolved(base, "/sts2?cb=https://x/") == "https://sts.api.io.mi.com/sts2?cb=https://x/");
  CHECK(resolved(base, "e?r=https://z/") == "https://sts.api.io.mi.com/a/e?r=https://z/");
  CHECK(resolved(base, "//c.mi.com/y") == "https://c.mi.com/y");
  CHECK(resolved(base, "?y=2") == "https://sts.api.io.mi.com/a/b?y=2");
  CHECK(resolved(base, "/p#frag") == "https://sts.api.io.mi.com/p");
  CHECK(resolved("https://h.mi.com", "next") == "https://h.mi.com/next");
  Fixed<128> host;
  Fixed<512> rest;
  CHECK(splitUrl("https://De.Api.io.mi.com:443/app/x?a=b#f", host, rest) && host.equals("de.api.io.mi.com") &&
        rest.equals("/app/x?a=b"));
  CHECK(splitUrl("https://h.mi.com?a=1", host, rest) && rest.equals("/?a=1"));
  CHECK(!splitUrl("https://user@evil.example/x", host, rest));
  CHECK(!splitUrl("/sts2?cb=https://x/", host, rest));
  Fixed<8> tinyRest;
  CHECK(!splitUrl("https://h.mi.com/a-long-path", host, tinyRest));
  Fixed<64> enc;
  urlEncode(enc, "a+b/c=d e~_-.");
  CHECK(enc.equals("a%2Bb%2Fc%3Dd%20e~_-."));

  // Cookies
  std::unique_ptr<CookieJar> jarMem(new CookieJar());
  CookieJar& jar = *jarMem;
  jar.setFromHeader("sts.api.io.mi.com", "a=1; Domain=.mi.com; Path=/");
  jar.setFromHeader("sts.api.io.mi.com", "evil=1; Domain=example.org");  // foreign domain
  jar.setFromHeader("sts.api.io.mi.com", "tld=1; Domain=com");            // bare TLD
  jar.setFromHeader("sts.api.io.mi.com", "h=2");                          // host only
  jar.setFromHeader("sts.api.io.mi.com", "weird=3; Max-Age=abc; Domain=mi.com");
  jar.setFromHeader("sts.api.io.mi.com", "dead=4; Max-Age=0; Domain=mi.com");
  jar.setFromHeader("STS.api.io.mi.com", "a=5; domain=MI.com");  // replaces a
  CHECK(cookies(jar, "de.api.io.mi.com") == "weird=3; a=5");
  CHECK(cookies(jar, "sts.api.io.mi.com") == "h=2; weird=3; a=5");
  CHECK(cookies(jar, "ami.com").empty());  // suffix without the dot is another site
  CHECK(cookies(jar, "mi.com") == "weird=3; a=5");
  const CookieJar::Extra extra[2] = {{"a", "x"}, {"n", "y"}};
  CHECK(cookies(jar, "de.api.io.mi.com", extra, 2) == "weird=3; a=x; n=y");
  CHECK(!jar.overflow());
  std::string huge = "big=" + std::string(CookieJar::kValueMax, 'v');
  jar.setFromHeader("sts.api.io.mi.com", huge.c_str());
  CHECK(jar.overflow() && cookies(jar, "sts.api.io.mi.com") == "h=2; weird=3; a=5");  // dropped, not cut
  Fixed<9> body;
  Fixed<64> location;
  BodySink sink(body, location, &jar, "x.mi.com");
  sink.header("set-cookie", "low=1; Domain=mi.com");  // header names are case-insensitive
  sink.header("LOCATION", "/there");
  sink.data("123456", 6);
  CHECK(!sink.truncated);
  sink.data("7890", 4);
  CHECK(sink.truncated && body.equals("12345678") && location.equals("/there"));
  Fixed<16> v;
  CHECK(jar.get("low", v) && v.equals("1"));
  jar.clear();
  CHECK(jar.size() == 0 && !jar.overflow());

  // JSON
  CHECK(trace("{\"a\":[],\"b\":{},\"c\":[[1,[2]],{\"d\":null}],\"e\":-1.5e3}") ==
        "{ {b }b c[][]=1 c[][][]=2 {c[] c[].d=null }c[] e=-1.5e3 } ");
  CHECK(trace("[{\"n\":\"x\\n\\t\\\"\\\\\\/\\u00fc\\ud83c\\udf2c\"}]") == "{[] [].n='x\n\t\"\\/\xc3\xbc\xf0\x9f\x8c\xac' }[] ");
  bool truncated = false, error = false, done = false;
  CHECK(trace("{\"k\":\"abcdefgh\",\"l\":\"ab\"}", 4, &truncated) == "{ k='abcd' l='ab' } " && truncated);
  trace("{\"k\":\"abcd\"}", 4, &truncated);
  CHECK(!truncated);
  trace("{\"a\":1", 64, nullptr, &error, &done);
  CHECK(!error && !done);  // cut answer: not an error, but not complete either
  trace("{\"a\" 1}", 64, nullptr, &error);
  CHECK(error);
  trace("{\"a\":1}{\"b\":2} garbage", 64, nullptr, &error, &done);
  CHECK(!error && done);
  CHECK(trace("{\"a\":1}{\"b\":2}") == "{ a=1 } ");  // only the first value counts
  std::string deep;
  for (int k = 0; k < 40; k++) deep += "[";
  trace(deep, 64, nullptr, &error);
  CHECK(error);  // deeper than the fixed stack
  trace("{\"" + std::string(200, 'k') + "\":1}", 256, nullptr, &error);
  CHECK(error);  // path longer than the fixed path buffer
  Fixed<64> esc;
  jsonEscape(esc, "a\"b\\c\n\x01");
  CHECK(esc.equals("a\\\"b\\\\c\\u000a\\u0001"));

  // Base64 stream, any chunking
  const std::string text = "QUJDREVGRw==";
  for (size_t cut = 0; cut <= text.size(); cut++) {
    B64Stream st;
    uint8_t out[16];
    size_t n = st.feed(text.data(), cut, out);
    n += st.feed(text.data() + cut, text.size() - cut, out + n);
    CHECK(n == 7 && !memcmp(out, "ABCDEFG", 7) && !st.bad);
  }
  uint8_t raw[16];
  size_t rawLen = 0;
  CHECK(!b64decode("QUJD*A==", 8, raw, sizeof raw, rawLen));
  CHECK(!b64decode("QUJDREVGR0hJSktMTU5PUA==", 24, raw, 8, rawLen));  // does not fit

  // Catalog rules
  CHECK(xiaomiModelSupported("dmaker.fan.p33") && xiaomiModelSupported("zhimi.fan.za5") && xiaomiModelSupported("xiaomi.fan.p70"));
  CHECK(!xiaomiModelSupported("dmaker.fan.1c") && !xiaomiModelSupported("yeelink.light.x") && !xiaomiModelSupported("dmaker.fan"));
  CHECK(xiaomiTokenValid("00112233445566778899aabbccddeeff", 32) && !xiaomiTokenValid("00112233445566778899aabbccddeef", 31) &&
        !xiaomiTokenValid("00112233445566778899aabbccddeefg", 32) && !xiaomiTokenValid("00112233445566778899aabbccddeeff0", 33));
  const char* fams[] = {"438", "438E", "527K", "358"};
  for (size_t k = 0; k < 4; k++) CHECK(dysonSupport(fams[k]) == DYSON_OK);
  CHECK(dysonSupport("475") == DYSON_UNSUPPORTED && dysonSupport("455") == DYSON_UNSUPPORTED);
  CHECK(dysonSupport("469") == DYSON_EXPERIMENTAL && dysonSupport("520") == DYSON_EXPERIMENTAL);
  CHECK(dysonSupport("664") == DYSON_UNSUPPORTED && dysonSupport("N223") == DYSON_UNSUPPORTED && dysonSupport("") == DYSON_NO_MQTT);
  char credential[96];
  CHECK(!dysonDecryptCredential("QUJDREVGR0hJSktMTU5PUFE=", credential, sizeof credential));  // 17 bytes: not a block multiple
  CHECK(!dysonDecryptCredential("", credential, sizeof credential));

  printf("{\"unit\":%s}\n", q(gFailed.empty() ? "PASS" : gFailed).c_str());
  return gFailed.empty() ? 0 : 1;
}

int main(int argc, char** argv) {
  if (argc >= 2 && !strcmp(argv[1], "unit")) return runUnit();
  if (argc >= 2 && !strcmp(argv[1], "selftest")) return runSelfTest();
  if (argc >= 2 && !strcmp(argv[1], "xiaomi")) return runXiaomi();
  if (argc >= 5 && !strcmp(argv[1], "dyson")) return runDyson(argv[2], argv[3], argv[4], argc >= 6 ? argv[5] : "");
  fprintf(stderr, "usage: fansetup_host unit | selftest | xiaomi | dyson <email> <code> <password> [user-agent]\n");
  return 2;
}
