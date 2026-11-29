// Known-answer tests. The Xiaomi and Dyson vectors were produced with the Token Extractor's
// Python code (xiaomi_cloud.py) and Python's AES, so a PASS means "same result as the reference".
#include <string.h>

#include "proto_crypto.h"
#include "proto_dyson.h"
#include "proto_json.h"
#include "proto_xiaomi.h"

namespace proto {

static std::string hex(const uint8_t* d, size_t n) {
  static const char h[] = "0123456789abcdef";
  std::string s;
  for (size_t k = 0; k < n; k++) {
    s += h[d[k] >> 4];
    s += h[d[k] & 15];
  }
  return s;
}

bool cryptoSelfTest(std::string& detail) {
  detail.clear();
  uint8_t d[32];

  if (!sha1((const uint8_t*)"abc", 3, d) || hex(d, 20) != "a9993e364706816aba3e25717850c26c9cd0d89d") detail += "sha1 ";
  if (!sha256((const uint8_t*)"abc", 3, d) ||
      hex(d, 32) != "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
    detail += "sha256 ";

  Rc4 rc4;
  rc4.init((const uint8_t*)"Key", 3);
  uint8_t out[9];
  rc4.process((const uint8_t*)"Plaintext", out, 9);
  if (hex(out, 9) != "bbf316e8d940af0ad3") detail += "rc4 ";

  std::vector<uint8_t> raw;
  if (b64encode((const uint8_t*)"foobar", 6) != "Zm9vYmFy" || b64encode((const uint8_t*)"fo", 2) != "Zm8=" ||
      !b64decode(std::string("Zm9v\nYmE="), raw) || raw.size() != 5 || memcmp(raw.data(), "fooba", 5) != 0)
    detail += "base64 ";

  const std::string ssecurity = "AAECAwQFBgcICQoLDA0ODw==", nonce = "ZGVmZ2hpamtsbW5v";
  const std::string signedNonce = xiaomiSignedNonce(ssecurity, nonce);
  if (signedNonce != "+JfC+ScjV+jXa9PgCRtBpAfTWAAwPFTV0LabBt47GcA=") detail += "xiaomi-nonce ";
  std::vector<std::pair<std::string, std::string>> p;
  p.push_back(std::make_pair(
      "data", "{\"fg\": true, \"fetch_share\": true, \"fetch_share_dev\": true, \"limit\": 300, \"app_ver\": 7}"));
  p.push_back(std::make_pair("rc4_hash__", xiaomiSignature("POST", "/v2/homeroom/gethome", signedNonce, p)));
  for (size_t k = 0; k < p.size(); k++) p[k].second = xiaomiRc4(signedNonce, p[k].second);
  if (p[0].second != "cBCLsMSd1TFFVDZ6EfccWKjt/tYBXTO5NFDcZ9/bPyRAlXCNBxHGyTF7ogRnoI7JFh+t6NKVB7fIV0/FUMof2ABEmd4BsajhF9Z6ai9/"
                     "jVWX6bZLdi8=")
    detail += "xiaomi-rc4 ";
  if (p[1].second != "ZUXdtoHkrCIcSh4mYb4DDO663tk7XDT9JBaBeg==") detail += "xiaomi-hash ";
  if (xiaomiSignature("POST", "/v2/homeroom/gethome", signedNonce, p) != "t4cmpnUQATf3dA6DtVHX7Nuu3HQ=")
    detail += "xiaomi-signature ";

  std::string credential;
  const std::string expected = std::string(86, 'A') + "==";
  if (!dysonDecryptCredential("FC6t0oi56dNa/s4Vn/TDUTZ8Uc8BU+KXNOtPfXs+JaGzeizgpF2XwG3/PMjWz51PbG1yQB2e/C3LQ6jqFrwf8xNgnrdT7gkgIx"
                              "mknCeSt0BU90+/I8pf2soGVlXaMfhOyjoSYNnwqsAVVQgIMtALsNxrefWuruVrWGBQE0UD5eLhROg67nuLCCQaY1OZFGIr",
                              credential) ||
      credential != expected)
    detail += "dyson-aes ";

  if (detail.empty()) {
    detail = "PASS";
    return true;
  }
  detail = "FAIL: " + detail;
  return false;
}

}  // namespace proto
