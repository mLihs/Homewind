// Host test for src/core/FanSetupLock.h: the normal-mode lock table of the fan setup mode.
// c++ -std=c++17 -Wall -Wextra -Werror -IHomewind/src/core \
//   Homewind/tests/fan_setup_lock_test.cpp -o <out> && <out>

#include "FanSetupLock.h"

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

static void testLocked() {
  CHECK(fanSetupLocked("/api/v1/action/fan/add"));
  CHECK(fanSetupLocked("/api/v1/action/fan/update"));
  CHECK(fanSetupLocked("/api/v1/action/fan/remove"));
  CHECK(fanSetupLocked("/api/v1/action/fan/type"));
  // The web server also routes "/x/..." to "/x".
  CHECK(fanSetupLocked("/api/v1/action/fan/add/"));
  CHECK(fanSetupLocked("/api/v1/action/fan/remove/x"));
}

static void testOpen() {
  CHECK(!fanSetupLocked("/api/v1/action/fan/control"));
  CHECK(!fanSetupLocked("/api/v1/action/fan/step"));
  CHECK(!fanSetupLocked("/api/v1/action/fanmode/set"));
  CHECK(!fanSetupLocked("/api/v1/action/fanmode/cycle"));
  CHECK(!fanSetupLocked("/api/v1/action/fan/discovery/start"));
  CHECK(!fanSetupLocked("/api/v1/action/fan/discovery/stop"));
  CHECK(!fanSetupLocked("/api/v1/action/fan/reset"));
  CHECK(!fanSetupLocked("/api/v1/action/fan/setup"));
  CHECK(!fanSetupLocked("/api/v1/action/system/factory_reset"));
  CHECK(!fanSetupLocked("/api/v1/state"));
  // Not a route boundary, and the web server matches case-sensitively.
  CHECK(!fanSetupLocked("/api/v1/action/fan/added"));
  CHECK(!fanSetupLocked("/api/v1/action/fan/typeX"));
  CHECK(!fanSetupLocked("/api/v1/action/fan/ad"));
  CHECK(!fanSetupLocked("/API/V1/ACTION/FAN/ADD"));
  CHECK(!fanSetupLocked(""));
  CHECK(!fanSetupLocked(nullptr));
}

int main() {
  testLocked();
  testOpen();
  if (g_failures) {
    std::printf("fan_setup_lock_test: %d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("fan_setup_lock_test: ok\n");
  return 0;
}
