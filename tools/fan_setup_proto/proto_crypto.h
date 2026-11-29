// Crypto helpers for the fan setup prototype. Portable: mbedTLS on the ESP32, OpenSSL in host tests.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

namespace proto {

std::string b64encode(const uint8_t* data, size_t len);
// Standard alphabet, padding optional, whitespace ignored. False on any other character.
bool b64decode(const char* text, size_t len, std::vector<uint8_t>& out);
inline bool b64decode(const std::string& text, std::vector<uint8_t>& out) { return b64decode(text.data(), text.size(), out); }

// Streaming base64 decoder for large responses. out must hold at least n bytes.
struct B64Stream {
  uint32_t acc = 0;
  int bits = 0;
  bool ended = false;  // saw '='
  bool bad = false;    // saw a character outside the alphabet
  size_t feed(const char* in, size_t n, uint8_t* out);
};

bool sha1(const uint8_t* data, size_t len, uint8_t out[20]);
bool sha256(const uint8_t* data, size_t len, uint8_t out[32]);
// len must be a multiple of 16. No padding handling.
bool aes256cbcDecrypt(const uint8_t key[32], const uint8_t iv[16], const uint8_t* in, size_t len, uint8_t* out);

void randomBytes(uint8_t* out, size_t len);
void secureZero(void* p, size_t len);
void wipe(std::string& s);
uint64_t nowMillis();

// mbedTLS 3 has no ARC4 any more, Xiaomi still needs it.
struct Rc4 {
  uint8_t s[256];
  uint8_t i = 0, j = 0;
  void init(const uint8_t* key, size_t len);
  void process(const uint8_t* in, uint8_t* out, size_t len);  // in == out is fine
  void skip(size_t len);
};

// Known-answer tests. Runs at boot on the device and in the host tests.
bool cryptoSelfTest(std::string& detail);

}  // namespace proto
