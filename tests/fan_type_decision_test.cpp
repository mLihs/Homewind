// Host test for src/core/FanTypeDecision.h, src/core/DysonFanBlob.h and src/core/FanNamesBlob.h.
// c++ -std=c++17 -Wall -Wextra -Werror -IHomewind/src/core \
//   Homewind/tests/fan_type_decision_test.cpp Homewind/src/core/Crc16.cpp -o <out> && <out>

#include "DysonFanBlob.h"
#include "FanNamesBlob.h"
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

static void testFanNamesBlob() {
  FanNamesData d;
  memset(&d, 0, sizeof(d));
  fanNamesKey(d.fans[0].key, "0123456789abcdef0123456789abcdef", true);
  CHECK(strcmp(d.fans[0].key, "01234567") == 0);  // Xiaomi: the fan id, not the token
  strcpy(d.fans[0].did, "123456789");
  strcpy(d.fans[0].name, "Wohnzimmer");
  fanNamesKey(d.fans[1].key, "K3G-EU-ABC1234A", false);
  strcpy(d.fans[1].name, "Bedroom");
  fanNamesSeal(d);
  const uint8_t* raw = reinterpret_cast<const uint8_t*>(&d);
  CHECK(fanNamesValid(raw, sizeof(d)));
  CHECK(!fanNamesValid(raw, sizeof(d) - 1));

  // An entry counts only for the fan whose key it holds.
  CHECK(fanNamesFor(d, 0, "01234567") == &d.fans[0]);
  CHECK(fanNamesFor(d, 1, "k3g-eu-abc1234a") == &d.fans[1]);
  CHECK(fanNamesFor(d, 0, "76543210") == nullptr);
  CHECK(fanNamesFor(d, 1, "01234567") == nullptr);
  CHECK(fanNamesFor(d, 2, "") == nullptr);
  CHECK(fanNamesFor(d, 4, "01234567") == nullptr);

  FanNamesData bad = d;
  bad.fans[2].name[0] = 'x';
  CHECK(!fanNamesValid(reinterpret_cast<const uint8_t*>(&bad), sizeof(bad)));  // CRC
  bad = d;
  memset(bad.fans[3].name, 'x', sizeof(bad.fans[3].name));
  fanNamesSeal(bad);
  CHECK(!fanNamesValid(reinterpret_cast<const uint8_t*>(&bad), sizeof(bad)));  // no NUL
  bad = d;
  bad.version = 2;
  bad.crc16 = Crc16::calcCRC16(reinterpret_cast<const uint8_t*>(&bad), sizeof(bad) - sizeof(bad.crc16));
  CHECK(!fanNamesValid(reinterpret_cast<const uint8_t*>(&bad), sizeof(bad)));  // version
}

int main() {
  testFanTypeResolve();
  testDysonBlob();
  testFanNamesBlob();
  if (g_failures) {
    std::printf("fan_type_decision_test: %d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("fan_type_decision_test: ok\n");
  return 0;
}
