// Host test for src/core/DeviceIdentity.h
// xcrun clang++ -std=c++17 -Wall -Wextra -Werror -Isrc/core \
//   tests/device_identity_test.cpp -o /tmp/device_identity_test && /tmp/device_identity_test

#include "DeviceIdentity.h"

#include <cstdio>
#include <cstring>

using namespace hw;

static int g_failures = 0;
#define CHECK(cond)                                                     \
  do {                                                                  \
    if (!(cond)) {                                                      \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
      g_failures++;                                                     \
    }                                                                   \
  } while (0)

static void testHostnameFormat() {
  char buf[kHostnameMax];
  // Bytes 0..5 = aa bb cc dd ee ff
  CHECK(formatHostname(buf, sizeof(buf), 0x0000ffeeddccbbaaull) == 17);
  CHECK(std::strcmp(buf, "homewind-ccddeeff") == 0);
  CHECK(std::strlen(buf) <= 32);
  CHECK(formatHostname(buf, 10, 0x1u) == 0);
  CHECK(formatHostname(nullptr, kHostnameMax, 0x1u) == 0);
  CHECK(formatHostname(buf, sizeof(buf), 0u) == 17);
  CHECK(std::strcmp(buf, "homewind-00000000") == 0);
}

// Two real boards that shared "homewind-f34eb580" with the old lower-32-bit ID.
static void testHostnameDistinctBoards() {
  const uint64_t touch = 0x00006035f34eb580ull;  // 80:b5:4e:f3:35:60
  const uint64_t xiao = 0x0000f8b9f34eb580ull;   // 80:b5:4e:f3:b9:f8
  char host[kHostnameMax];
  char id[kDeviceIdMax];
  CHECK(formatHostname(host, sizeof(host), touch) == 17);
  CHECK(std::strcmp(host, "homewind-4ef33560") == 0);
  CHECK(formatDeviceId(id, sizeof(id), touch) == 12);
  CHECK(std::strcmp(id, "80b54ef33560") == 0);
  CHECK(std::strcmp(host + std::strlen(kHostnamePrefix), id + 4) == 0);
  CHECK(formatHostname(host, sizeof(host), xiao) == 17);
  CHECK(std::strcmp(host, "homewind-4ef3b9f8") == 0);
}

static void testDeviceIdFormat() {
  char buf[kDeviceIdMax];
  // Bytes 0..5 = aa bb cc dd ee ff
  const uint64_t mac = 0x0000ffeeddccbbaaull;
  CHECK(formatDeviceId(buf, sizeof(buf), mac) == 12);
  CHECK(std::strcmp(buf, "aabbccddeeff") == 0);
  CHECK(formatDeviceId(buf, 8, mac) == 0);
  CHECK(formatDeviceId(nullptr, kDeviceIdMax, mac) == 0);
  CHECK(formatDeviceId(buf, sizeof(buf), 0u) == 12);
  CHECK(std::strcmp(buf, "000000000000") == 0);
}

int main() {
  testHostnameFormat();
  testHostnameDistinctBoards();
  testDeviceIdFormat();
  if (g_failures) {
    std::printf("%d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("device_identity_test: ok\n");
  return 0;
}
