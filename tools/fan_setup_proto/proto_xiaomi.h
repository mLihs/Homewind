// Xiaomi cloud: QR login and fan list. Same steps as xiaomi_cloud.py in the Token Extractor.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "proto_http.h"

namespace proto {

struct XiaomiFan {
  std::string did, name, model, token, ip, server;
  bool online = false;
};

struct XiaomiQr {
  std::string qrUrl;     // image, shown by the browser
  std::string loginUrl;  // what the QR code contains
  int timeoutS = 120;
};

// Regions, Europe first.
extern const char* const kXiaomiServers[8];

bool xiaomiModelSupported(const std::string& model);
bool xiaomiTokenValid(const std::string& token);

// Signature helpers, public for the self-test.
std::string xiaomiSignedNonce(const std::string& ssecurityB64, const std::string& nonceB64);
std::string xiaomiSignature(const std::string& method, const std::string& path, const std::string& signedNonce,
                            const std::vector<std::pair<std::string, std::string>>& params);
std::string xiaomiRc4(const std::string& signedNonceB64, const std::string& plain);  // -> base64

class XiaomiSession {
 public:
  enum PollResult { POLL_PENDING, POLL_DONE, POLL_FAILED };
  enum RegionResult { REGION_OK, REGION_REFUSED, REGION_NETWORK };

  XiaomiSession();
  ~XiaomiSession() { wipeSecrets(); }

  bool start(XiaomiQr& qr, std::string& err);
  // One long-poll request (about pollTimeoutMs). Call until it is not POLL_PENDING or the QR timed out.
  PollResult pollLogin(std::string& err);
  bool fetchServiceToken(std::string& err);
  // Adds the supported fans of one region to out. devicesSeen counts every device in the answers.
  RegionResult fansOnServer(const char* server, std::vector<XiaomiFan>& out, int& devicesSeen, std::string& err);
  void wipeSecrets();

  int pollTimeoutMs = 10000;
  int apiTimeoutMs = 12000;

 private:
  int apiCall(const char* server, const char* path, const std::string& dataJson, struct JsonHandler& handler,
              std::string& apiCode, std::string& apiMessage);

  CookieJar jar_;
  std::string agent_, lpUrl_, location_, userId_, ssecurity_, serviceToken_;
};

}  // namespace proto
