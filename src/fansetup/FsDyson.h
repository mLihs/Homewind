// Dyson cloud: e-mail code login and device list with the local MQTT credentials.
// Steps as in opendyson and libdyson-rest. /v2/authorize/iot-credentials is never called.
// A session is large (scratch buffers): allocate it in the setup path, not on a stack.
#pragma once
#include <stddef.h>

#include "FsBuf.h"
#include "FsHttp.h"

namespace fansetup {

enum DysonSupport : unsigned char { DYSON_OK, DYSON_EXPERIMENTAL, DYSON_UNSUPPORTED, DYSON_NO_MQTT, DYSON_DECRYPT_FAILED };
const char* dysonSupportName(DysonSupport s);  // "ok", "experimental", "unsupported", "no_mqtt", "decrypt_failed"
DysonSupport dysonSupport(const char* mqttType);

struct DysonDevice {
  char name[64];  // cut at a UTF-8 character boundary
  char model[16];
  char serial[24];
  char type[8];
  char mqttType[8];     // mqttRootTopicLevel, the type that goes into the MQTT topic
  char credential[96];  // decrypted apPasswordHash; never shown, only its length
  DysonSupport support;
};

struct DysonDeviceList {
  static const size_t kMax = 10;
  DysonDevice items[kMax];
  size_t count = 0;
  bool full = false;
  void wipe() {
    secureZero(items, sizeof items);
    count = 0;
    full = false;
  }
};

// localBrokerCredentials (base64) -> apPasswordHash. Tolerates any padding and data after the JSON.
bool dysonDecryptCredential(const char* encryptedB64, char* credential, size_t credentialSize);

class DysonSession {
 public:
  DysonSession();
  ~DysonSession() { wipeSecrets(); }
  DysonSession(const DysonSession&) = delete;
  DysonSession& operator=(const DysonSession&) = delete;

  char country[4];
  char culture[8];
  char userAgent[64];
  int timeoutMs = 15000;
  // Checked between the requests of requestCode; true ends it early.
  bool (*stopRequested)() = nullptr;

  // Asks Dyson to mail the code. Returns the HTTP status of the failing step, 200 on success, 0 for other failures.
  int requestCode(const char* email, Buf& err);
  int verify(const char* email, const char* code, const char* password, Buf& err);
  int manifest(DysonDeviceList& out, Buf& err);
  bool loggedIn() const { return !token_.empty(); }
  void wipeSecrets();

 private:
  int call(const char* method, const char* path, const char* query, bool withBody, bool withBearer, HttpSink& sink);
  bool field(const char* key, Buf& out);

  bool provisioned_ = false;
  Fixed<128> challengeId_;
  Fixed<2048> token_;
  // Scratch, reused by every request.
  Fixed<2048> body_, str_;
  Fixed<512> json_, url_;
  Fixed<2112> auth_;
  Fixed<64> loc_;
};

}  // namespace fansetup
