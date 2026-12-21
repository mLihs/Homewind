// Host test for src/core/KarooChannel.h (docs/RIDE_CONTROL_COMPANION.md sections 2, 3 and 6).
// c++ -std=c++17 -Wall -Wextra -Werror -IHomewind/src/core \
//   Homewind/tests/karoo_channel_test.cpp -o <out> && <out>

#include "KarooChannel.h"

#include <cstdio>
#include <cstring>

using namespace hw::karoo;

static int g_failures = 0;
#define CHECK(cond)                                                     \
  do {                                                                  \
    if (!(cond)) {                                                      \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
      g_failures++;                                                     \
    }                                                                   \
  } while (0)

static constexpr uint32_t kToken = 0xA1B2C3D4u;
static constexpr uint32_t kIp = 0x0A01A8C0u;  // 192.168.1.10 as lwIP stores it
static constexpr uint32_t kT0 = 0xFFFFF000u;  // millis() wraps during the tests

static void packet(uint8_t* p, uint8_t type, uint16_t seq, int16_t value, uint16_t eventId) {
  std::memset(p, 0, kPacketLen);
  p[0] = 'H';
  p[1] = 'W';
  p[2] = 1;
  p[3] = type;
  for (int i = 0; i < 4; i++) p[4 + i] = static_cast<uint8_t>(kToken >> (8 * i));
  p[8] = static_cast<uint8_t>(seq);
  p[9] = static_cast<uint8_t>(seq >> 8);
  p[10] = static_cast<uint8_t>(static_cast<uint16_t>(value));
  p[11] = static_cast<uint8_t>(static_cast<uint16_t>(value) >> 8);
  p[12] = static_cast<uint8_t>(eventId);
  p[13] = static_cast<uint8_t>(eventId >> 8);
}

static void testCheck() {
  uint8_t p[kPacketLen];
  Packet out = {};
  packet(p, 1, 0xFFFE, -80, 0);
  CHECK(check(p, kPacketLen, kToken, kIp, kIp, out) == Drop::None);
  CHECK(out.type == PacketType::Steer && out.seq == 0xFFFE && out.angle == -80);
  packet(p, 3, 0, 0, 513);
  CHECK(check(p, kPacketLen, kToken, kIp, kIp, out) == Drop::None);
  CHECK(out.type == PacketType::ShiftDown && out.eventId == 513);
  p[14] = 0xFF;  // reserved, ignored
  CHECK(check(p, kPacketLen, kToken, kIp, kIp, out) == Drop::None);

  CHECK(check(p, 15, kToken, kIp, kIp, out) == Drop::Length);
  CHECK(check(p, 17, kToken, kIp, kIp, out) == Drop::Length);
  CHECK(check(nullptr, 0, kToken, kIp, kIp, out) == Drop::Length);
  packet(p, 1, 0, 0, 0);
  p[1] = 'X';
  CHECK(check(p, kPacketLen, kToken, kIp, kIp, out) == Drop::Magic);
  packet(p, 1, 0, 0, 0);
  p[2] = 2;
  CHECK(check(p, kPacketLen, kToken, kIp, kIp, out) == Drop::Version);
  packet(p, 0, 0, 0, 0);
  CHECK(check(p, kPacketLen, kToken, kIp, kIp, out) == Drop::Type);
  packet(p, 7, 0, 0, 0);
  CHECK(check(p, kPacketLen, kToken, kIp, kIp, out) == Drop::Type);
  packet(p, 6, 0, 0, 0);
  CHECK(check(p, kPacketLen, kToken + 1, kIp, kIp, out) == Drop::Token);
  CHECK(check(p, kPacketLen, 0, kIp, kIp, out) == Drop::Token);
  CHECK(check(p, kPacketLen, kToken, kIp + 1, kIp, out) == Drop::Source);
  // Checked in order: a bad length wins over everything else.
  CHECK(check(p, 8, 0, 0, kIp, out) == Drop::Length);
  p[0] = 0;
  CHECK(check(p, kPacketLen, 0, 0, kIp, out) == Drop::Magic);
}

static void testSeq() {
  CHECK(seqNewer(1, 0));
  CHECK(!seqNewer(0, 0));
  CHECK(!seqNewer(0, 1));
  CHECK(seqNewer(0, 0xFFFF));
  CHECK(seqNewer(5, 0xFFF0));
  CHECK(!seqNewer(0xFFF0, 5));
  CHECK(seqNewer(0x7FFF, 0));
  CHECK(!seqNewer(0x8000, 0));
}

static void testDedupe() {
  EventDedupe d;
  d.clear();
  CHECK(!d.seen(7, kT0, 2000));
  CHECK(d.seen(7, kT0 + 30, 2000));
  CHECK(d.seen(7, kT0 + 60, 2000));
  CHECK(d.seen(7, kT0 + 1999, 2000));
  CHECK(!d.seen(7, kT0 + 2000, 2000));  // window passed: a new event
  CHECK(!d.seen(8, kT0 + 2010, 2000));

  // A full table keeps every id for its window and refuses new ones.
  d.clear();
  for (uint16_t id = 0; id < EventDedupe::kSize; id++) CHECK(!d.seen(id, kT0 + id, 2000));
  CHECK(d.seen(100, kT0 + 100, 2000));  // dropped
  CHECK(d.seen(0, kT0 + 101, 2000));    // late copy of the first id: still a duplicate
  CHECK(d.seen(100, kT0 + 102, 2000));  // not recorded by the refusal
  CHECK(!d.seen(100, kT0 + 2000, 2000));  // id 0's window passed: its slot is free
  CHECK(d.seen(100, kT0 + 2001, 2000));
  CHECK(d.seen(1, kT0 + 2000, 2000));   // id 1's window runs until kT0 + 2001
  CHECK(!d.seen(0, kT0 + 2001, 2000));  // id 1's slot: id 0 is new again

  d.clear();
  CHECK(!d.seen(100, kT0 + 104, 2000));
}

static const SteerParams kParams = {30, 110, 20, 100, 50};

// One pass with a constant angle until the smoothing has settled.
static bool settle(SteerMapper& m, int16_t angle, uint32_t& t, Side& side, float& strength) {
  bool sent = false;
  for (int i = 0; i < 400; i++) {
    t += 5;
    if (m.update(angle, t, side, strength)) sent = true;
  }
  return sent;
}

static void testMapper() {
  SteerMapper m(kParams);
  Side side = Side::None;
  float s = -1.0f;
  uint32_t t = kT0;

  // First sample is taken as it is.
  CHECK(!m.update(29, t, side, s) && side == Side::None);
  m.reset();
  CHECK(m.update(30, t, side, s) && side == Side::Right && s == 0.0f);
  m.reset();
  CHECK(m.update(-110, t, side, s) && side == Side::Left && s == 1.0f);
  m.reset();
  CHECK(m.update(70, t, side, s) && side == Side::Right && s == 0.5f);
  CHECK(!m.update(70, t + 5, side, s));  // nothing new: nothing sent
  m.reset();
  CHECK(m.update(500, t, side, s) && s == 1.0f);

  // Hysteresis: an active steer holds between 2 and 3 degrees, ends below 2.
  m.reset();
  CHECK(m.update(40, t, side, s) && side == Side::Right);
  settle(m, 25, t, side, s);
  CHECK(side == Side::Right && s == 0.0f);
  settle(m, 19, t, side, s);
  CHECK(side == Side::None);
  settle(m, 25, t, side, s);
  CHECK(side == Side::None);  // does not start below 3 degrees
  settle(m, 31, t, side, s);
  CHECK(side == Side::Right);

  // Through 0 to the other side: released on the way.
  m.reset();
  m.update(100, t, side, s);
  bool released = false;
  for (int i = 0; i < 400; i++) {
    t += 5;
    if (m.update(-100, t, side, s) && side == Side::None) released = true;
  }
  CHECK(released && side == Side::Left);

  // Smoothing: a step is followed within a few time constants, not at once.
  m.reset();
  m.update(0, t, side, s);
  t += 5;
  m.update(110, t, side, s);
  CHECK(side == Side::None);  // 5 ms into a 100 ms smoothing: about 0.5 degrees
  for (int i = 0; i < 60; i++) {
    t += 5;
    m.update(110, t, side, s);
  }
  CHECK(side == Side::Right && s > 0.0f);  // 300 ms: about 10.5 degrees
  settle(m, 110, t, side, s);
  CHECK(s == 1.0f);

  // Small strength changes are not sent; a step of 0.05 is.
  m.reset();
  m.update(70, t, side, s);
  CHECK(!m.update(72, t, side, s));  // same millisecond: no smoothing step
  int sends = 0;
  for (int i = 0; i < 400; i++) {
    t += 5;
    if (m.update(73, t, side, s)) sends++;  // +0.3 degrees = strength +0.0375
  }
  CHECK(sends == 0 && s == 0.5f);
  sends = 0;
  for (int i = 0; i < 400; i++) {
    t += 5;
    if (m.update(75, t, side, s)) sends++;  // +0.5 degrees = strength +0.0625
  }
  CHECK(sends == 1 && s >= 0.55f && s < 0.5625f);

  // An exact 0.4 degree step (strength 0.05) is sent, up and down.
  static const int16_t kSteps[][2] = {{54, 58}, {58, 62}, {70, 74}, {98, 102}, {34, 38}, {62, 58}, {-54, -58}};
  for (const auto& step : kSteps) {
    m.reset();
    CHECK(m.update(step[0], t, side, s));
    sends = 0;
    for (int i = 0; i < 400; i++) {
      t += 5;
      if (m.update(step[1], t, side, s)) sends++;
    }
    const int16_t mag = step[1] < 0 ? -step[1] : step[1];
    CHECK(sends == 1 && s == static_cast<float>(mag - 30) / 80.0f);
  }

  // Bursts: the same sample many passes long, then a jump, sends a bounded number of times.
  m.reset();
  m.update(0, t, side, s);
  sends = 0;
  for (int i = 0; i < 60; i++) {
    t += 5;
    if (m.update(i < 40 ? 0 : 110, t, side, s)) sends++;
  }
  CHECK(sends > 0 && sends <= 21);

  // release(): true only while a steer is held.
  m.reset();
  m.update(70, t, side, s);
  CHECK(m.release());
  CHECK(!m.release());
  CHECK(!m.update(10, t, side, s) && side == Side::None);

  // setThresholds(): releases a held steer, then the new start, full angle and release apply.
  m.reset();
  CHECK(m.update(50, t, side, s) && side == Side::Right);
  CHECK(m.setThresholds(60, 140, 50));
  CHECK(!m.setThresholds(60, 140, 50));
  CHECK(!m.update(55, t, side, s) && side == Side::None);  // below the new start
  m.reset();
  CHECK(m.update(60, t, side, s) && side == Side::Right && s == 0.0f);
  settle(m, 52, t, side, s);
  CHECK(side == Side::Right);  // held down to the new release
  settle(m, 49, t, side, s);
  CHECK(side == Side::None);
  m.reset();
  CHECK(m.update(100, t, side, s) && s == 0.5f);  // strength over the new range (6 .. 14 degrees)
  CHECK(m.setThresholds(120, 200, 110));
  CHECK(!m.update(115, t, side, s) && side == Side::None);
  m.reset();
  CHECK(m.update(-160, t, side, s) && side == Side::Left && s == 0.5f);
  m.reset();
  CHECK(m.update(200, t, side, s) && s == 1.0f);
}

int main() {
  testCheck();
  testSeq();
  testDedupe();
  testMapper();
  if (g_failures) {
    std::printf("%d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("karoo_channel_test: OK\n");
  return 0;
}
