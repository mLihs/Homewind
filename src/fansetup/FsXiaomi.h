// Xiaomi cloud: QR login and fan list. Same steps as xiaomi_cloud.py in the Token Extractor.
// A session is large (cookie jar and scratch buffers): allocate it in the setup path, not on a stack.
#pragma once
#include <stddef.h>

#include "FsBuf.h"
#include "FsHttp.h"
#include "FsJson.h"

namespace fansetup {

struct XiaomiFan {
  char did[24];
  char name[64];   // cut at a UTF-8 character boundary
  char model[40];
  char token[33];  // 32 hex, lower case; never leaves the device except to the fan
  char ip[16];
  char server[4];
  bool online;
};

struct XiaomiFanList {
  static const size_t kMax = 20;
  XiaomiFan items[kMax];
  size_t count = 0;
  bool full = false;  // more supported fans than kMax were found
  void wipe() {
    secureZero(items, sizeof items);
    count = 0;
    full = false;
  }
};

struct XiaomiQr {
  char qrUrl[512];     // image, shown by the browser
  char loginUrl[512];  // what the QR code contains
  int timeoutS = 120;
};

// Regions, Europe first.
extern const char* const kXiaomiServers[8];
bool xiaomiServerKnown(const char* server);

bool xiaomiModelSupported(const char* model);
bool xiaomiTokenValid(const char* token, size_t len);

// Signature helpers, public for the self-test.
void xiaomiSignedNonce(const char* ssecurityB64, const char* nonceB64, Buf& out);
struct XiaomiParam {
  const char* name;
  const char* value;
};
void xiaomiSignature(const char* method, const char* path, const char* signedNonce, const XiaomiParam* params, size_t count,
                     Buf& out);
void xiaomiRc4(const char* signedNonceB64, const char* plain, size_t len, Buf& outB64);

class XiaomiSession {
 public:
  enum PollResult { POLL_PENDING, POLL_DONE, POLL_FAILED };
  enum RegionResult { REGION_OK, REGION_REFUSED, REGION_NETWORK };

  XiaomiSession();
  ~XiaomiSession() { wipeSecrets(); }
  XiaomiSession(const XiaomiSession&) = delete;
  XiaomiSession& operator=(const XiaomiSession&) = delete;

  bool start(XiaomiQr& qr, Buf& err);
  // One long-poll request (about pollTimeoutMs). Call until it is not POLL_PENDING or the QR timed out.
  PollResult pollLogin(Buf& err);
  bool fetchServiceToken(Buf& err);
  bool loggedIn() const { return !serviceToken_.empty() && !ssecurity_.empty() && !userId_.empty(); }
  // Adds the supported fans of one region to out. devicesSeen counts every device in the answers.
  RegionResult fansOnServer(const char* server, XiaomiFanList& out, int& devicesSeen, Buf& err);
  void wipeSecrets();

  int pollTimeoutMs = 10000;
  int apiTimeoutMs = 12000;
  // Checked between the requests of fetchServiceToken and fansOnServer; true ends them early
  // (fans found so far stay).
  bool (*stopRequested)() = nullptr;

 private:
  struct LoginFields : JsonHandler {
    Fixed<512> qr, loginUrl;
    Fixed<1024> lp;
    Fixed<16> timeout, code;
    Fixed<24> userId;
    Fixed<128> ssecurity;
    Fixed<2048> location;
    bool tooLong = false;
    void reset();
    void value(const char* path, const Buf& v, bool isString) override;
  };
  enum LoginParse { LOGIN_OK, LOGIN_INCOMPLETE, LOGIN_TOO_LONG };
  LoginParse parseLogin(const BodySink& sink);
  int apiCall(const char* server, const char* path, const char* dataJson, JsonHandler& handler, Buf& apiCode,
              Buf& apiMessage);

  CookieJar jar_;
  char agent_[80];
  Fixed<1024> lpUrl_;
  Fixed<2048> location_;
  Fixed<24> userId_;
  Fixed<128> ssecurity_;
  Fixed<1024> serviceToken_;

  // Scratch, reused by every request.
  LoginFields login_;
  Fixed<8192> body_;
  Fixed<2048> loc_, url_;
  Fixed<4096> cookie_, str_;
  Fixed<96> host_;
  Fixed<256> apiStr_;
  Fixed<512> data_, hash_, sig_;
  Fixed<64> signedNonce_;
};

}  // namespace fansetup
