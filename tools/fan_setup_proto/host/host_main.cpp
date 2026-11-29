// Runs the same code as the device against the fake cloud and prints what it found as JSON.
// Test data only: tokens and credentials are printed in full here so the test can compare them.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../proto_crypto.h"
#include "../proto_dyson.h"
#include "../proto_http.h"
#include "../proto_json.h"
#include "../proto_xiaomi.h"

using namespace proto;

static std::string q(const std::string& s) { return "\"" + jsonEscape(s) + "\""; }

static int runSelfTest() {
  std::string detail;
  bool ok = cryptoSelfTest(detail);
  printf("{\"selftest\":%s}\n", q(detail).c_str());
  return ok ? 0 : 1;
}

static int runXiaomi() {
  XiaomiSession x;
  x.pollTimeoutMs = 1000;
  x.apiTimeoutMs = 3000;
  XiaomiQr qr;
  std::string err;
  if (!x.start(qr, err)) {
    printf("{\"error\":%s}\n", q(err).c_str());
    return 1;
  }
  int polls = 0;
  XiaomiSession::PollResult r = XiaomiSession::POLL_PENDING;
  uint64_t deadline = nowMillis() + (uint64_t)qr.timeoutS * 1000ULL;
  while (r == XiaomiSession::POLL_PENDING && nowMillis() < deadline) {
    r = x.pollLogin(err);
    polls++;
  }
  if (r != XiaomiSession::POLL_DONE) {
    printf("{\"error\":%s,\"polls\":%d}\n", q(err.empty() ? "QR abgelaufen" : err).c_str(), polls);
    return 1;
  }
  if (!x.fetchServiceToken(err)) {
    printf("{\"error\":%s}\n", q(err).c_str());
    return 1;
  }
  std::vector<XiaomiFan> fans;
  std::string regions = "{";
  int seen = 0;
  for (int k = 0; k < 8; k++) {
    std::string rerr;
    XiaomiSession::RegionResult rr = x.fansOnServer(kXiaomiServers[k], fans, seen, rerr);
    if (k) regions += ",";
    regions += q(kXiaomiServers[k]) + ":" +
               q(std::string(rr == XiaomiSession::REGION_OK ? "ok" : rr == XiaomiSession::REGION_REFUSED ? "refused" : "network") +
                 (rerr.empty() ? "" : " | " + rerr));
  }
  regions += "}";
  std::string out = "{\"qr\":" + q(qr.qrUrl) + ",\"loginUrl\":" + q(qr.loginUrl) + ",\"timeout\":" + std::to_string(qr.timeoutS) +
                    ",\"polls\":" + std::to_string(polls) + ",\"devicesSeen\":" + std::to_string(seen) + ",\"regions\":" + regions +
                    ",\"fans\":[";
  for (size_t k = 0; k < fans.size(); k++) {
    if (k) out += ",";
    out += "{\"did\":" + q(fans[k].did) + ",\"name\":" + q(fans[k].name) + ",\"model\":" + q(fans[k].model) + ",\"token\":" +
           q(fans[k].token) + ",\"ip\":" + q(fans[k].ip) + ",\"server\":" + q(fans[k].server) + ",\"online\":" +
           (fans[k].online ? "true" : "false") + "}";
  }
  out += "]}";
  puts(out.c_str());
  return 0;
}

static int runDyson(const char* email, const char* code, const char* password, const char* userAgent) {
  DysonSession d;
  d.timeoutMs = 3000;
  if (userAgent && *userAgent) d.userAgent = userAgent;
  std::string err;
  int status = d.requestCode(email, err);
  if (status != 200) {
    printf("{\"step\":\"code\",\"status\":%d,\"error\":%s}\n", status, q(err).c_str());
    return 1;
  }
  status = d.verify(email, code, password, err);
  if (status != 200) {
    printf("{\"step\":\"verify\",\"status\":%d,\"error\":%s}\n", status, q(err).c_str());
    return 1;
  }
  std::vector<DysonDevice> devices;
  status = d.manifest(devices, err);
  if (status != 200) {
    printf("{\"step\":\"manifest\",\"status\":%d,\"error\":%s}\n", status, q(err).c_str());
    return 1;
  }
  std::string out = "{\"devices\":[";
  for (size_t k = 0; k < devices.size(); k++) {
    const DysonDevice& v = devices[k];
    if (k) out += ",";
    out += "{\"name\":" + q(v.name) + ",\"model\":" + q(v.model) + ",\"serial\":" + q(v.serial) + ",\"type\":" + q(v.type) +
           ",\"mqttType\":" + q(v.mqttType) + ",\"credential\":" + q(v.credential) + ",\"support\":" + q(v.support) + "}";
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
  void objectStart(const std::string& p) override { log += "{" + p + " "; }
  void objectEnd(const std::string& p) override { log += "}" + p + " "; }
  void value(const std::string& p, const std::string& v, bool s) override { log += p + "=" + (s ? "'" + v + "'" : v) + " "; }
};

static std::string trace(const std::string& json, size_t maxString = 64, bool* truncated = nullptr, bool* error = nullptr,
                         bool* done = nullptr) {
  Trace t;
  JsonSax sax(t, maxString);
  for (size_t k = 0; k < json.size(); k++) sax.feed(json.data() + k, 1);  // one byte at a time
  if (truncated) *truncated = sax.truncated();
  if (error) *error = sax.error();
  if (done) *done = sax.rootDone();
  return t.log;
}

static int runUnit() {
  // URLs
  const std::string base = "https://sts.api.io.mi.com/a/b?x=1";
  CHECK(resolveUrl(base, "https://other.mi.com/p?q=1") == "https://other.mi.com/p?q=1");
  CHECK(resolveUrl(base, "/sts2?cb=https://x/") == "https://sts.api.io.mi.com/sts2?cb=https://x/");
  CHECK(resolveUrl(base, "e?r=https://z/") == "https://sts.api.io.mi.com/a/e?r=https://z/");
  CHECK(resolveUrl(base, "//c.mi.com/y") == "https://c.mi.com/y");
  CHECK(resolveUrl(base, "?y=2") == "https://sts.api.io.mi.com/a/b?y=2");
  CHECK(resolveUrl(base, "/p#frag") == "https://sts.api.io.mi.com/p");
  CHECK(resolveUrl("https://h.mi.com", "next") == "https://h.mi.com/next");
  std::string host, rest;
  CHECK(splitUrl("https://De.Api.io.mi.com:443/app/x?a=b#f", host, rest) && host == "de.api.io.mi.com" && rest == "/app/x?a=b");
  CHECK(splitUrl("https://h.mi.com?a=1", host, rest) && rest == "/?a=1");
  CHECK(!splitUrl("https://user@evil.example/x", host, rest));
  CHECK(!splitUrl("/sts2?cb=https://x/", host, rest));
  CHECK(urlEncode("a+b/c=d e~_-.") == "a%2Bb%2Fc%3Dd%20e~_-.");

  // Cookies
  CookieJar jar;
  jar.setFromHeader("sts.api.io.mi.com", "a=1; Domain=.mi.com; Path=/");
  jar.setFromHeader("sts.api.io.mi.com", "evil=1; Domain=example.org");  // foreign domain
  jar.setFromHeader("sts.api.io.mi.com", "tld=1; Domain=com");            // bare TLD
  jar.setFromHeader("sts.api.io.mi.com", "h=2");                          // host only
  jar.setFromHeader("sts.api.io.mi.com", "weird=3; Max-Age=abc; Domain=mi.com");
  jar.setFromHeader("sts.api.io.mi.com", "dead=4; Max-Age=0; Domain=mi.com");
  jar.setFromHeader("STS.api.io.mi.com", "a=5; domain=MI.com");  // replaces a
  CHECK(jar.headerFor("de.api.io.mi.com", {}) == "weird=3; a=5");
  CHECK(jar.headerFor("sts.api.io.mi.com", {}) == "h=2; weird=3; a=5");
  CHECK(jar.headerFor("ami.com", {}).empty());       // suffix without the dot is another site
  CHECK(jar.headerFor("mi.com", {}) == "weird=3; a=5");
  CHECK(jar.headerFor("de.api.io.mi.com", {{"a", "x"}, {"n", "y"}}) == "weird=3; a=x; n=y");
  BodySink sink(8, &jar, "x.mi.com");
  sink.header("set-cookie", "low=1; Domain=mi.com");  // header names are case-insensitive
  sink.header("LOCATION", "/there");
  sink.data("123456", 6);
  CHECK(!sink.truncated);
  sink.data("7890", 4);
  CHECK(sink.truncated && sink.body == "12345678" && sink.location == "/there");
  std::string v;
  CHECK(jar.get("low", v) && v == "1");
  jar.clear();
  CHECK(jar.size() == 0);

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
  CHECK(jsonEscape("a\"b\\c\n\x01") == "a\\\"b\\\\c\\u000a\\u0001");

  // Base64 stream, any chunking
  const std::string text = "QUJDREVGRw==";
  for (size_t cut = 0; cut <= text.size(); cut++) {
    B64Stream st;
    uint8_t out[16];
    size_t n = st.feed(text.data(), cut, out);
    n += st.feed(text.data() + cut, text.size() - cut, out + n);
    CHECK(n == 7 && !memcmp(out, "ABCDEFG", 7) && !st.bad);
  }
  std::vector<uint8_t> raw;
  CHECK(!b64decode(std::string("QUJD*A=="), raw));

  // Catalog rules
  CHECK(xiaomiModelSupported("dmaker.fan.p33") && xiaomiModelSupported("zhimi.fan.za5") && xiaomiModelSupported("xiaomi.fan.p70"));
  CHECK(!xiaomiModelSupported("dmaker.fan.1c") && !xiaomiModelSupported("yeelink.light.x") && !xiaomiModelSupported("dmaker.fan"));
  CHECK(xiaomiTokenValid("00112233445566778899aabbccddeeff") && !xiaomiTokenValid("00112233445566778899aabbccddeef") &&
        !xiaomiTokenValid("00112233445566778899aabbccddeefg") && !xiaomiTokenValid("00112233445566778899aabbccddeeff0"));
  const char* fams[] = {"438", "438E", "527K", "358", "475", "455"};
  for (size_t k = 0; k < 6; k++) CHECK(!strcmp(dysonSupport(fams[k]), "ok"));
  CHECK(!strcmp(dysonSupport("469"), "experimentell") && !strcmp(dysonSupport("520"), "experimentell"));
  CHECK(!strcmp(dysonSupport("664"), "nicht unterstuetzt") && !strcmp(dysonSupport("N223"), "nicht unterstuetzt") &&
        !strcmp(dysonSupport(""), "kein MQTT"));
  std::string credential;
  CHECK(!dysonDecryptCredential("QUJDREVGR0hJSktMTU5PUFE=", credential));  // 17 bytes: not a block multiple
  CHECK(!dysonDecryptCredential("", credential));

  printf("{\"unit\":%s}\n", q(gFailed.empty() ? "PASS" : gFailed).c_str());
  return gFailed.empty() ? 0 : 1;
}

int main(int argc, char** argv) {
  if (argc >= 2 && !strcmp(argv[1], "unit")) return runUnit();
  if (argc >= 2 && !strcmp(argv[1], "selftest")) return runSelfTest();
  if (argc >= 2 && !strcmp(argv[1], "xiaomi")) return runXiaomi();
  if (argc >= 5 && !strcmp(argv[1], "dyson")) return runDyson(argv[2], argv[3], argv[4], argc >= 6 ? argv[5] : "");
  fprintf(stderr, "usage: host_proto selftest | xiaomi | dyson <email> <code> <password> [user-agent]\n");
  return 2;
}
