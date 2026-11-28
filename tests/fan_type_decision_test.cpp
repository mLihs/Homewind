// Host test for src/core/FanTypeDecision.h and src/core/DysonFanBlob.h.
// c++ -std=c++17 -Wall -Wextra -Werror -IHomewind/src/core \
//   Homewind/tests/fan_type_decision_test.cpp Homewind/src/core/Crc16.cpp -o <out> && <out>

#include "DysonFanBlob.h"
#include "FanTypeDecision.h"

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

static void testFanTypeResolve() {
  bool persist = true;
  // Fresh device: nothing stored, nothing chosen.
  CHECK(fanTypeResolve(false, 0, false, persist) == kFanTypeNone && !persist);
  // 2.x device with Xiaomi fans: migrate once.
  CHECK(fanTypeResolve(false, 0, true, persist) == kFanTypeXiaomi && persist);
  // Key present wins, no write.
  CHECK(fanTypeResolve(true, kFanTypeDyson, true, persist) == kFanTypeDyson && !persist);
  CHECK(fanTypeResolve(true, kFanTypeXiaomi, false, persist) == kFanTypeXiaomi && !persist);
  // Garbage in the key: treated as not chosen, never silently migrated.
  CHECK(fanTypeResolve(true, 7, true, persist) == kFanTypeNone && !persist);
  CHECK(fanTypeResolve(true, 0, true, persist) == kFanTypeNone && !persist);
}

static DysonFanNvsData sample() {
  DysonFanNvsData d;
  memset(&d, 0, sizeof(d));
  d.postConnectSpeed = 25;
  DysonFanNvsEntry& e = d.fans[1];
  strcpy(e.serial, "K3G-EU-PNA4034A");
  strcpy(e.product, "438E");
  memset(e.cred, 'c', 88);
  e.ip[0] = 192; e.ip[1] = 168; e.ip[2] = 178; e.ip[3] = 171;
  e.enabled = 1;
  e.used = 1;
  dysonFanSeal(d);
  return d;
}

static DysonFanLoad validate(const DysonFanNvsData& d) {
  return dysonFanValidate(reinterpret_cast<const uint8_t*>(&d), sizeof(d));
}

static void testDysonBlob() {
  const DysonFanNvsData d = sample();
  CHECK(validate(d) == DysonFanLoad::OK);

  const uint8_t* b = reinterpret_cast<const uint8_t*>(&d);
  CHECK(b[0] == kDysonNvsVersion);
  CHECK(b[1] == 25);
  CHECK(memcmp(b + 4 + 128, "K3G-EU-PNA4034A", 15) == 0);  // slot 1 starts at 4 + 128

  CHECK(dysonFanValidate(b, sizeof(d) - 1) == DysonFanLoad::BAD_SIZE);
  CHECK(dysonFanValidate(nullptr, sizeof(d)) == DysonFanLoad::BAD_SIZE);

  DysonFanNvsData v = d;
  v.version = 2;
  CHECK(validate(v) == DysonFanLoad::BAD_VERSION);

  DysonFanNvsData c = d;
  c.fans[1].ip[3] ^= 1;
  CHECK(validate(c) == DysonFanLoad::BAD_CRC);

  DysonFanNvsData u = d;
  memset(u.fans[1].cred, 'c', sizeof(u.fans[1].cred));  // not terminated
  dysonFanSeal(u);
  CHECK(validate(u) == DysonFanLoad::BAD_VALUE);

  DysonFanNvsData e = d;
  e.fans[1].product[0] = '\0';  // used entry without product type
  dysonFanSeal(e);
  CHECK(validate(e) == DysonFanLoad::BAD_VALUE);

  DysonFanNvsData z;
  memset(&z, 0, sizeof(z));
  dysonFanSeal(z);
  CHECK(validate(z) == DysonFanLoad::OK);  // all slots free is valid
}

int main() {
  testFanTypeResolve();
  testDysonBlob();
  if (g_failures) {
    std::printf("fan_type_decision_test: %d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("fan_type_decision_test: ok\n");
  return 0;
}
