// Host test for src/core/DysonMdnsName.h.
// c++ -std=c++17 -Wall -Wextra -Werror -IHomewind/src/core \
//   Homewind/tests/dyson_mdns_name_test.cpp -o <out> && <out>

#include "DysonMdnsName.h"

#include <cstdio>

using namespace hw;

static int g_failures = 0;
#define CHECK(cond)                                                     \
  do {                                                                  \
    if (!(cond)) {                                                      \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
      g_failures++;                                                     \
    }                                                                   \
  } while (0)

static void testMatch() {
  const char* sn = "K3G-EU-PNA4034A";
  CHECK(dysonInstanceMatches("438_K3G-EU-PNA4034A", sn));
  CHECK(dysonInstanceMatches("438_k3g-eu-pna4034a", sn));
  CHECK(dysonInstanceMatches("438_K3G-EU-PNA4034A", "k3g-eu-pna4034a"));
  CHECK(dysonInstanceMatches("455A_NK6-EU-FAKE0002", "NK6-EU-FAKE0002"));
}

static void testOtherSerial() {
  const char* sn = "K3G-EU-PNA4034A";
  CHECK(!dysonInstanceMatches("438_K3G-EU-PNA4034B", sn));
  CHECK(!dysonInstanceMatches("438_K3G-EU-PNA4034", sn));    // prefix of the serial
  CHECK(!dysonInstanceMatches("438_K3G-EU-PNA4034AX", sn));  // serial is a prefix
  CHECK(!dysonInstanceMatches("438_K3G-EU-PNA4034A", "K3G-EU-PNA4034AX"));
}

static void testBroken() {
  const char* sn = "K3G-EU-PNA4034A";
  CHECK(!dysonInstanceMatches(nullptr, sn));
  CHECK(!dysonInstanceMatches("438_K3G-EU-PNA4034A", nullptr));
  CHECK(!dysonInstanceMatches("438_K3G-EU-PNA4034A", ""));
  CHECK(!dysonInstanceMatches("", sn));
  CHECK(!dysonInstanceMatches("K3G-EU-PNA4034A", sn));       // no prefix
  CHECK(!dysonInstanceMatches("_K3G-EU-PNA4034A", sn));      // empty prefix
  CHECK(!dysonInstanceMatches("438_", sn));                  // empty serial
  CHECK(!dysonInstanceMatches("438_K3G_EU-PNA4034A", "K3G_EU-PNA4034A"));  // '_' not a serial char
  CHECK(!dysonInstanceMatches("438_K3G-EU-PNA4034A ", sn));
  CHECK(!dysonInstanceMatches("438_K3G-EU-PNA4034A.local", sn));
}

int main() {
  testMatch();
  testOtherSerial();
  testBroken();
  if (g_failures) {
    std::printf("%d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("dyson_mdns_name_test: OK\n");
  return 0;
}
