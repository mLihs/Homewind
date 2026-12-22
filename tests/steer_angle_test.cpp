// Host test for HomeWindWSAmoled/src/steer_angle.c (gyro steering, ride-control package 6).
// c++ -std=c++17 -Wall -Wextra -Werror -IHomeWindWSAmoled/src \
//   Homewind/tests/steer_angle_test.cpp -x c++ HomeWindWSAmoled/src/steer_angle.c -o <out> && <out>

#include "steer_angle.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

static int g_failures = 0;
#define CHECK(cond)                                                     \
  do {                                                                  \
    if (!(cond)) {                                                      \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
      g_failures++;                                                     \
    }                                                                   \
  } while (0)

static constexpr float kPi = 3.14159265f;
static constexpr float kDegToRad = kPi / 180.0f;

// 50 Hz with jitter (18 / 22 / 20 ms): the integration must follow the sample times.
struct Sim {
  steer_angle_t s;
  int64_t us = 1000000;  // not 0: the first sample time is arbitrary
  int n = 0;

  Sim() { steer_angle_reset(&s); }

  int64_t next() {
    static const int64_t kStep[3] = {18000, 22000, 20000};
    us += kStep[n++ % 3];
    return us;
  }
  // rate(t) in deg/s, t in seconds since the call
  template <typename F>
  void run(float seconds, F rate, bool touch = false) {
    const int64_t start = us;
    while (us - start < static_cast<int64_t>(seconds * 1e6f)) {
      const int64_t t = next();
      steer_angle_step(&s, rate(static_cast<float>(t - start) * 1e-6f), t, touch);
    }
  }
  void still(float seconds, float rate = 0.0f, bool touch = false) {
    run(seconds, [rate](float) { return rate; }, touch);
  }
  // Smooth turn by deg (right +) in seconds: raised cosine rate, integral = deg.
  void turn(float deg, float seconds, bool touch = false) {
    run(seconds, [deg, seconds](float t) {
      if (t > seconds) t = seconds;
      return deg / seconds * (1.0f - std::cos(2.0f * kPi * t / seconds));
    }, touch);
  }
};

static void testProjection() {
  const float w = 10.0f * kDegToRad;  // 10 deg/s
  // Flat, z up: turning right is clockwise seen from above, i.e. negative about up.
  const float up[3] = {0.0f, 0.0f, 9.81f};
  const float right[3] = {0.0f, 0.0f, -w};
  CHECK(std::fabs(steer_yaw_rate(right, up) - 10.0f) < 1e-3f);
  const float left[3] = {0.0f, 0.0f, w};
  CHECK(std::fabs(steer_yaw_rate(left, up) + 10.0f) < 1e-3f);
  // Rotation about a horizontal axis is not yaw.
  const float roll[3] = {w, 0.0f, 0.0f};
  CHECK(std::fabs(steer_yaw_rate(roll, up)) < 1e-4f);

  // Any mounting: the screen tilted by 60 degrees and turned; the same right turn about vertical.
  const float a = 60.0f * kDegToRad;
  const float b = 35.0f * kDegToRad;
  const float tilted[3] = {9.81f * std::sin(a) * std::cos(b), 9.81f * std::sin(a) * std::sin(b),
                           9.81f * std::cos(a)};
  float g[3];
  for (int i = 0; i < 3; i++) g[i] = -w * tilted[i] / 9.81f;
  CHECK(std::fabs(steer_yaw_rate(g, tilted) - 10.0f) < 1e-3f);

  // The bar turns about the steerer, 18 degrees off vertical: about 5 % less (cos 18 = 0.951).
  const float h = 18.0f * kDegToRad;
  const float steerer[3] = {0.0f, -w * std::sin(h), -w * std::cos(h)};
  CHECK(std::fabs(steer_yaw_rate(steerer, up) - 10.0f * std::cos(h)) < 1e-3f);

  // No gravity vector (cannot happen with a working sensor): no rate instead of NaN.
  const float zero[3] = {0.0f, 0.0f, 0.0f};
  CHECK(steer_yaw_rate(right, zero) == 0.0f);

  // Whole path with a tilted mounting: gravity from the accelerometer, a 10 degree right turn.
  steer_angle_t s;
  steer_angle_reset(&s);
  int64_t us = 0;
  for (int i = 0; i < 150; i++) {  // 3 s still: warm-up and bias
    us += 20000;
    const float gz[3] = {0.0f, 0.0f, 0.0f};
    steer_angle_update(&s, tilted, gz, us, false);
  }
  for (int i = 1; i <= 50; i++) {  // 1 s at 10 deg/s
    us += 20000;
    steer_angle_update(&s, tilted, g, us, false);
  }
  for (int i = 0; i < 5; i++) {
    us += 20000;
    steer_angle_update(&s, tilted, zero, us, false);
  }
  CHECK(s.out_state == STEER_STATE_OK);
  CHECK(std::abs(s.out_01deg - 100) <= 2);
}

static void testWarmup() {
  Sim m;
  // Turning hard during the warm-up: nothing comes out, and straight is where the warm-up ends.
  m.still(1.4f, 20.0f);
  CHECK(m.s.out_state == STEER_STATE_WARMUP);
  CHECK(m.s.out_01deg == 0);
  m.still(0.2f, 0.0f);
  CHECK(m.s.out_state == STEER_STATE_OK);
  CHECK(m.s.out_01deg == 0);

  // Too few samples in 1.5 s (sensor late): the warm-up lasts 25 samples.
  steer_angle_t s;
  steer_angle_reset(&s);
  int64_t us = 0;
  for (int i = 0; i < 24; i++) {
    us += 100000;
    steer_angle_step(&s, 0.0f, us, false);
  }
  CHECK(s.out_state == STEER_STATE_WARMUP);
  us += 100000;
  steer_angle_step(&s, 0.0f, us, false);
  CHECK(s.out_state == STEER_STATE_OK);
}

static void testIntegrator() {
  Sim m;
  m.still(3.0f);
  m.turn(10.0f, 0.5f);
  m.still(0.1f);
  CHECK(m.s.out_state == STEER_STATE_OK);
  CHECK(std::abs(m.s.out_01deg - 100) <= 1);
  m.turn(-25.0f, 0.8f);
  m.still(0.1f);
  CHECK(std::abs(m.s.out_01deg + 150) <= 1);

  // A missing sample (no new data): the next one spans the gap, the angle stays right.
  Sim k;
  k.still(3.0f);
  const float before = k.s.heading;
  const int64_t t0 = k.us;
  for (int i = 0; i < 50; i++) {
    const int64_t t = k.next();
    if (i % 7 == 3) continue;
    steer_angle_step(&k.s, 6.0f, t, false);
  }
  // 6 deg/s from the first sample on (the trapezoid ramps in over its first step).
  const float expect = 6.0f * static_cast<float>(k.us - t0) * 1e-6f - 0.5f * 6.0f * 0.018f;
  CHECK(std::fabs((k.s.heading - before) - expect) < 0.01f);

  // A gap over 500 ms (sensor or bus stalled) is not integrated: no turn from the last rate.
  Sim g;
  g.still(3.0f);
  g.still(0.2f, 30.0f);
  const float held = g.s.heading;
  g.us += 1000000;
  g.still(0.1f);
  CHECK(std::fabs(g.s.heading - held) < 0.4f);  // only the one step back to rate 0
}

static void testBias() {
  // Constant bias of 0.6 deg/s: after 2 s still it is the bias, and the angle stops for 10 min.
  Sim m;
  m.still(2.1f, 0.6f);
  CHECK(std::fabs(m.s.bias - 0.6f) < 1e-4f);
  const float heading = m.s.heading;
  m.still(600.0f, 0.6f);
  CHECK(std::fabs(m.s.heading - heading) < 0.01f);
  CHECK(m.s.out_01deg == 0);

  // With noise (within 1 deg/s of the bias) the mean is the bias.
  Sim n;
  int i = 0;
  n.run(2.1f, [&i](float) { return 0.6f + ((i++ % 2) ? 0.3f : -0.3f); });
  CHECK(std::fabs(n.s.bias - 0.6f) < 0.01f);

  // Moving samples do not count; the window starts again.
  Sim k;
  k.still(1.0f, 0.5f);
  k.still(0.1f, 30.0f);
  k.still(1.5f, 0.5f);
  CHECK(k.s.bias == 0.0f);
  k.still(0.6f, 0.5f);
  CHECK(std::fabs(k.s.bias - 0.5f) < 0.01f);
}

static void testRecentre() {
  Sim m;
  m.still(3.0f);
  m.turn(6.0f, 0.5f);  // steering active: no recentre
  m.still(1.0f);
  CHECK(std::abs(m.s.out_01deg - 60) <= 1);
  m.turn(-4.0f, 0.4f);  // back to 2 degrees: inside the dead band, released
  m.still(0.02f);
  const int16_t start = m.s.out_01deg;
  CHECK(std::abs(start - 20) <= 1);
  m.still(2.8f);
  CHECK(m.s.out_01deg == start);  // settle time 3 s
  m.still(0.2f + 5.0f);           // then follows with 5 s time constant
  CHECK(m.s.out_01deg >= 6 && m.s.out_01deg <= 8);
  m.still(25.0f);
  CHECK(m.s.out_01deg == 0);

  // Outside the dead band nothing moves while the bar moves now and then.
  Sim k;
  k.still(3.0f);
  k.turn(8.0f, 0.5f);
  for (int j = 0; j < 4; j++) {
    k.still(3.0f);
    k.turn(j % 2 ? 2.0f : -2.0f, 0.4f);
  }
  CHECK(std::abs(k.s.out_01deg - 80) <= 1);
}

static void testSafetyRecentre() {
  Sim m;
  m.still(3.0f);
  m.turn(8.0f, 0.5f);
  m.still(7.5f, 0.0f);
  CHECK(std::abs(m.s.out_01deg - 80) <= 1);
  m.still(0.6f, 0.0f);
  CHECK(m.s.out_01deg == 0);
  CHECK(m.s.dir == 0);
  m.turn(5.0f, 0.4f);
  m.still(0.1f);
  CHECK(std::abs(m.s.out_01deg - 50) <= 1);
}

static void testFingerHold() {
  Sim m;
  m.still(3.0f);
  m.turn(5.0f, 0.4f);
  m.still(0.1f);
  CHECK(std::abs(m.s.out_01deg - 50) <= 1);
  // The finger pushes the Touch by 4 degrees and lets go: the output holds, nothing jumps.
  m.turn(4.0f, 0.3f, true);
  CHECK(m.s.out_state == STEER_STATE_HELD);
  CHECK(std::abs(m.s.out_01deg - 50) <= 1);
  m.turn(-4.0f, 0.3f, true);
  m.still(0.1f, 0.0f, true);
  CHECK(std::abs(m.s.out_01deg - 50) <= 1);
  m.still(0.02f);
  CHECK(m.s.out_state == STEER_STATE_OK);
  CHECK(std::abs(m.s.out_01deg - 50) <= 1);
  // The bar turned while the finger was on: shown after release.
  m.turn(3.0f, 0.3f, true);
  CHECK(std::abs(m.s.out_01deg - 50) <= 1);
  m.still(0.02f);
  CHECK(std::abs(m.s.out_01deg - 80) <= 1);

  // A finger holding the bar off straight for longer than the safety recentre: straight stays
  // where it was, and the safety recentre counts from the release.
  Sim k;
  k.still(3.0f);
  k.turn(5.0f, 0.4f, true);
  k.still(9.0f, 0.0f, true);
  CHECK(k.s.out_01deg == 0);
  k.still(0.02f);
  CHECK(std::abs(k.s.out_01deg - 50) <= 1);
  k.turn(-5.0f, 0.4f);
  k.still(0.1f);
  CHECK(std::abs(k.s.out_01deg) <= 1);
  k.turn(5.0f, 0.4f);
  k.still(7.5f);
  CHECK(std::abs(k.s.out_01deg - 50) <= 1);
  k.still(0.6f);
  CHECK(k.s.out_01deg == 0);

  // Steering, then under the finger below the release and back above it: whoever steers from
  // the output never saw the dip and still holds, so steering stays active and the safety
  // recentre runs.
  Sim h;
  steer_angle_set_thresholds(&h.s, 6.0f, 5.0f);
  h.still(3.0f);
  h.turn(8.0f, 0.4f);
  h.still(0.1f);
  h.turn(-4.0f, 0.3f, true);
  h.turn(1.5f, 0.2f, true);
  h.still(1.0f, 0.0f, true);
  CHECK(h.s.dir == 1);
  h.still(7.5f);
  CHECK(std::abs(h.s.out_01deg - 55) <= 1);
  h.still(0.6f);
  CHECK(h.s.out_01deg == 0);

  // Short dips below the release, which a smoothing reader does not see, do not stop it either.
  Sim d;
  steer_angle_set_thresholds(&d.s, 12.0f, 11.0f);
  d.still(3.0f);
  d.turn(12.2f, 0.5f);
  d.turn(-1.0f, 0.2f);  // 11.2
  for (int i = 0; i < 7; i++) {
    d.still(0.9f);
    d.turn(-0.4f, 0.04f);  // 10.8
    d.turn(0.4f, 0.04f);
  }
  CHECK(d.s.dir == 1);
  d.still(3.0f);
  CHECK(d.s.out_01deg == 0 && d.s.dir == 0);

  // Off straight below the start for a long time is not steering: straight stays.
  Sim n;
  steer_angle_set_thresholds(&n.s, 12.0f, 11.0f);
  n.still(3.0f);
  n.turn(11.5f, 0.5f);
  n.still(9.0f);
  CHECK(std::abs(n.s.out_01deg - 115) <= 1 && n.s.dir == 0);

  // A finger on the screen during the warm-up: straight is taken after it lifts.
  Sim w;
  w.turn(8.0f, 0.4f, true);
  w.still(3.0f, 0.0f, true);
  CHECK(w.s.out_state == STEER_STATE_WARMUP);
  w.turn(-8.0f, 0.4f, true);
  w.still(0.1f, 0.0f, true);
  w.still(1.0f);
  CHECK(w.s.out_state == STEER_STATE_WARMUP);
  w.still(0.7f);
  CHECK(w.s.out_state == STEER_STATE_OK);
  CHECK(std::abs(w.s.out_01deg) <= 1);
}

static void testSetStraight() {
  Sim m;
  m.still(3.0f);
  m.turn(7.0f, 0.4f);
  m.still(0.1f);
  steer_angle_set_straight(&m.s);
  CHECK(m.s.out_01deg == 0);
  CHECK(m.s.dir == 0);
  m.still(0.1f);
  CHECK(m.s.out_01deg == 0);
  m.turn(-5.0f, 0.4f);
  m.still(0.1f);
  CHECK(std::abs(m.s.out_01deg + 50) <= 1);
}

static void testThresholds() {
  Sim m;
  CHECK(m.s.start_deg == STEER_START_DEG && m.s.release_deg == STEER_RELEASE_DEG);
  steer_angle_set_thresholds(&m.s, 6.0f, 5.0f);  // dead_zone 6
  m.still(3.0f);
  m.turn(5.5f, 0.5f);  // below the start
  m.still(0.1f);
  CHECK(m.s.dir == 0);
  m.turn(1.0f, 0.2f);  // 6.5
  m.still(0.1f);
  CHECK(m.s.dir == 1);
  m.turn(-1.2f, 0.2f);  // 5.3: held down to the release
  m.still(0.1f);
  CHECK(m.s.dir == 1);
  m.turn(-0.6f, 0.2f);  // 4.7: below the release, ended after STEER_RELEASE_MS
  m.still(0.3f);
  CHECK(m.s.dir == 1);
  m.still(0.3f);
  CHECK(m.s.dir == 0);
  steer_angle_reset(&m.s);
  CHECK(m.s.start_deg == STEER_START_DEG && m.s.release_deg == STEER_RELEASE_DEG);

  // An angle that rounds to the start (5.96 -> 6.0 in the output) is steering here too, so the
  // safety recentre runs for what the firmware holds.
  Sim k;
  steer_angle_set_thresholds(&k.s, 6.0f, 5.0f);
  k.still(3.0f);
  k.turn(5.96f, 0.5f);
  k.still(0.1f);
  CHECK(k.s.out_01deg == 60 && k.s.dir == 1);
  k.still(8.1f);
  CHECK(k.s.out_01deg == 0 && k.s.dir == 0);
}

int main() {
  testProjection();
  testWarmup();
  testIntegrator();
  testBias();
  testRecentre();
  testSafetyRecentre();
  testFingerHold();
  testSetStraight();
  testThresholds();
  if (g_failures) {
    std::printf("%d failure(s)\n", g_failures);
    return EXIT_FAILURE;
  }
  std::printf("steer_angle_test: all passed\n");
  return EXIT_SUCCESS;
}
