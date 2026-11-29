#include "proto_crypto.h"

#include <string.h>
#include <sys/time.h>

#ifdef PROTO_HOST
#include <openssl/evp.h>
#include <stdio.h>
#else
#include <esp_random.h>
#include <mbedtls/aes.h>
#include <mbedtls/md.h>
#include <mbedtls/platform_util.h>
#endif

namespace proto {

static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string b64encode(const uint8_t* d, size_t n) {
  std::string out;
  out.reserve((n + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 2 < n; i += 3) {
    uint32_t v = (uint32_t)d[i] << 16 | (uint32_t)d[i + 1] << 8 | d[i + 2];
    out += kB64[v >> 18];
    out += kB64[(v >> 12) & 63];
    out += kB64[(v >> 6) & 63];
    out += kB64[v & 63];
  }
  if (n - i == 1) {
    uint32_t v = (uint32_t)d[i] << 16;
    out += kB64[v >> 18];
    out += kB64[(v >> 12) & 63];
    out += "==";
  } else if (n - i == 2) {
    uint32_t v = (uint32_t)d[i] << 16 | (uint32_t)d[i + 1] << 8;
    out += kB64[v >> 18];
    out += kB64[(v >> 12) & 63];
    out += kB64[(v >> 6) & 63];
    out += '=';
  }
  return out;
}

static int b64value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

size_t B64Stream::feed(const char* in, size_t n, uint8_t* out) {
  size_t o = 0;
  for (size_t k = 0; k < n; k++) {
    char c = in[k];
    if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
    if (c == '=') {
      ended = true;
      continue;
    }
    int v = b64value(c);
    if (v < 0 || ended) {
      bad = true;
      continue;
    }
    acc = (acc << 6) | (uint32_t)v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out[o++] = (uint8_t)(acc >> bits);
      acc &= (1u << bits) - 1;
    }
  }
  return o;
}

bool b64decode(const char* text, size_t len, std::vector<uint8_t>& out) {
  out.assign(len, 0);
  B64Stream st;
  size_t n = st.feed(text, len, out.data());
  out.resize(n);
  return !st.bad;
}

void Rc4::init(const uint8_t* key, size_t len) {
  for (int k = 0; k < 256; k++) s[k] = (uint8_t)k;
  i = j = 0;
  if (len == 0) return;
  uint8_t jj = 0;
  for (int k = 0; k < 256; k++) {
    jj = (uint8_t)(jj + s[k] + key[k % len]);
    uint8_t t = s[k];
    s[k] = s[jj];
    s[jj] = t;
  }
}

void Rc4::process(const uint8_t* in, uint8_t* out, size_t len) {
  for (size_t k = 0; k < len; k++) {
    i = (uint8_t)(i + 1);
    j = (uint8_t)(j + s[i]);
    uint8_t t = s[i];
    s[i] = s[j];
    s[j] = t;
    out[k] = in[k] ^ s[(uint8_t)(s[i] + s[j])];
  }
}

void Rc4::skip(size_t len) {
  uint8_t z = 0, o;
  for (size_t k = 0; k < len; k++) process(&z, &o, 1);
}

uint64_t nowMillis() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return (uint64_t)tv.tv_sec * 1000ULL + (uint64_t)tv.tv_usec / 1000ULL;
}

void wipe(std::string& s) {
  if (!s.empty()) secureZero(&s[0], s.size());
  s.clear();
}

#ifdef PROTO_HOST

bool sha1(const uint8_t* d, size_t n, uint8_t out[20]) {
  unsigned int l = 0;
  return EVP_Digest(d, n, out, &l, EVP_sha1(), nullptr) == 1 && l == 20;
}

bool sha256(const uint8_t* d, size_t n, uint8_t out[32]) {
  unsigned int l = 0;
  return EVP_Digest(d, n, out, &l, EVP_sha256(), nullptr) == 1 && l == 32;
}

bool aes256cbcDecrypt(const uint8_t key[32], const uint8_t iv[16], const uint8_t* in, size_t len, uint8_t* out) {
  if (len == 0 || len % 16) return false;
  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  if (!ctx) return false;
  int a = 0, b = 0;
  bool ok = EVP_DecryptInit_ex(ctx, EVP_aes_256_cbc(), nullptr, key, iv) == 1 && EVP_CIPHER_CTX_set_padding(ctx, 0) == 1 &&
            EVP_DecryptUpdate(ctx, out, &a, in, (int)len) == 1 && EVP_DecryptFinal_ex(ctx, out + a, &b) == 1;
  EVP_CIPHER_CTX_free(ctx);
  return ok && (size_t)(a + b) == len;
}

void randomBytes(uint8_t* out, size_t len) {
  FILE* f = fopen("/dev/urandom", "rb");
  if (f) {
    size_t got = fread(out, 1, len, f);
    (void)got;
    fclose(f);
  }
}

void secureZero(void* p, size_t len) {
  volatile uint8_t* v = (volatile uint8_t*)p;
  while (len--) *v++ = 0;
}

#else  // ESP32

static bool digest(mbedtls_md_type_t type, const uint8_t* d, size_t n, uint8_t* out) {
  const mbedtls_md_info_t* info = mbedtls_md_info_from_type(type);
  return info && mbedtls_md(info, d, n, out) == 0;
}

bool sha1(const uint8_t* d, size_t n, uint8_t out[20]) { return digest(MBEDTLS_MD_SHA1, d, n, out); }
bool sha256(const uint8_t* d, size_t n, uint8_t out[32]) { return digest(MBEDTLS_MD_SHA256, d, n, out); }

bool aes256cbcDecrypt(const uint8_t key[32], const uint8_t iv[16], const uint8_t* in, size_t len, uint8_t* out) {
  if (len == 0 || len % 16) return false;
  uint8_t ivCopy[16];
  memcpy(ivCopy, iv, 16);  // mbedTLS updates the IV in place
  mbedtls_aes_context ctx;
  mbedtls_aes_init(&ctx);
  bool ok = mbedtls_aes_setkey_dec(&ctx, key, 256) == 0 && mbedtls_aes_crypt_cbc(&ctx, MBEDTLS_AES_DECRYPT, len, ivCopy, in, out) == 0;
  mbedtls_aes_free(&ctx);
  return ok;
}

void randomBytes(uint8_t* out, size_t len) { esp_fill_random(out, len); }
void secureZero(void* p, size_t len) { mbedtls_platform_zeroize(p, len); }

#endif

}  // namespace proto
