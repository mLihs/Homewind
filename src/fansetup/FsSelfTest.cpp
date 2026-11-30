// Known-answer tests. The Xiaomi and Dyson vectors were produced with the Token Extractor's
// Python code (xiaomi_cloud.py) and Python's AES, so a PASS means "same result as the reference".
#include <string.h>

#include "FsCrypto.h"
#include "FsDyson.h"
#include "FsXiaomi.h"

namespace fansetup {

static bool hexEquals(const uint8_t* d, size_t n, const char* expected) {
  static const char h[] = "0123456789abcdef";
  if (strlen(expected) != 2 * n) return false;
  for (size_t k = 0; k < n; k++) {
    if (expected[2 * k] != h[d[k] >> 4] || expected[2 * k + 1] != h[d[k] & 15]) return false;
  }
  return true;
}

bool cryptoSelfTest(Buf& detail) {
  detail.clear();
  uint8_t d[32];

  if (!sha1((const uint8_t*)"abc", 3, d) || !hexEquals(d, 20, "a9993e364706816aba3e25717850c26c9cd0d89d")) detail.add("sha1 ");
  if (!sha256((const uint8_t*)"abc", 3, d) ||
      !hexEquals(d, 32, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"))
    detail.add("sha256 ");

  Rc4 rc4;
  rc4.init((const uint8_t*)"Key", 3);
  uint8_t out[9];
  rc4.process((const uint8_t*)"Plaintext", out, 9);
  if (!hexEquals(out, 9, "bbf316e8d940af0ad3")) detail.add("rc4 ");

  Fixed<16> b1, b2;
  b64encode(b1, (const uint8_t*)"foobar", 6);
  b64encode(b2, (const uint8_t*)"fo", 2);
  uint8_t raw[16];
  size_t rawLen = 0;
  if (!b1.equals("Zm9vYmFy") || !b2.equals("Zm8=") || !b64decode("Zm9v\nYmE=", 9, raw, sizeof raw, rawLen) || rawLen != 5 ||
      memcmp(raw, "fooba", 5) != 0)
    detail.add("base64 ");

  Fixed<64> signedNonce;
  xiaomiSignedNonce("AAECAwQFBgcICQoLDA0ODw==", "ZGVmZ2hpamtsbW5v", signedNonce);
  if (!signedNonce.equals("+JfC+ScjV+jXa9PgCRtBpAfTWAAwPFTV0LabBt47GcA=")) detail.add("xiaomi-nonce ");
  static const char data[] = "{\"fg\": true, \"fetch_share\": true, \"fetch_share_dev\": true, \"limit\": 300, \"app_ver\": 7}";
  XiaomiParam plain[1] = {{"data", data}};
  Fixed<64> hash, sig;
  xiaomiSignature("POST", "/v2/homeroom/gethome", signedNonce.c_str(), plain, 1, hash);
  Fixed<256> encData;
  Fixed<64> encHash;
  xiaomiRc4(signedNonce.c_str(), data, strlen(data), encData);
  xiaomiRc4(signedNonce.c_str(), hash.c_str(), hash.size(), encHash);
  if (!encData.equals("cBCLsMSd1TFFVDZ6EfccWKjt/tYBXTO5NFDcZ9/bPyRAlXCNBxHGyTF7ogRnoI7JFh+t6NKVB7fIV0/FUMof2ABEmd4BsajhF9Z6ai9/"
                      "jVWX6bZLdi8="))
    detail.add("xiaomi-rc4 ");
  if (!encHash.equals("ZUXdtoHkrCIcSh4mYb4DDO663tk7XDT9JBaBeg==")) detail.add("xiaomi-hash ");
  XiaomiParam enc[2] = {{"data", encData.c_str()}, {"rc4_hash__", encHash.c_str()}};
  xiaomiSignature("POST", "/v2/homeroom/gethome", signedNonce.c_str(), enc, 2, sig);
  if (!sig.equals("t4cmpnUQATf3dA6DtVHX7Nuu3HQ=")) detail.add("xiaomi-signature ");

  char credential[96];
  char expected[89];
  memset(expected, 'A', 86);
  memcpy(expected + 86, "==", 3);
  if (!dysonDecryptCredential("FC6t0oi56dNa/s4Vn/TDUTZ8Uc8BU+KXNOtPfXs+JaGzeizgpF2XwG3/PMjWz51PbG1yQB2e/C3LQ6jqFrwf8xNgnrdT7gkgIx"
                              "mknCeSt0BU90+/I8pf2soGVlXaMfhOyjoSYNnwqsAVVQgIMtALsNxrefWuruVrWGBQE0UD5eLhROg67nuLCCQaY1OZFGIr",
                              credential, sizeof credential) ||
      strcmp(credential, expected) != 0)
    detail.add("dyson-aes ");
  secureZero(credential, sizeof credential);

  if (detail.empty()) {
    detail.set("PASS");
    return true;
  }
  Fixed<128> failed;
  failed.set(detail.c_str(), detail.size());
  detail.set("FAIL: ").add(failed);
  return false;
}

}  // namespace fansetup
