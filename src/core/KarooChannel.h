/**
 * @file KarooChannel.h
 * @brief Arduino-free parts of the Karoo companion channel (docs/RIDE_CONTROL_COMPANION.md):
 *        packet check, steer sequence, event de-duplication, angle to steer
 *
 * Shared by RideControl.cpp and tests/karoo_channel_test.cpp. Not thread-safe: the caller locks.
 */

#ifndef HOMEWIND_KAROO_CHANNEL_H
#define HOMEWIND_KAROO_CHANNEL_H

#include <cmath>
#include <stddef.h>
#include <stdint.h>

namespace hw {
namespace karoo {

constexpr size_t kPacketLen = 16;

enum class PacketType : uint8_t { Steer = 1, ShiftUp, ShiftDown, TurnLeft, TurnRight, KeepAlive };

// Why a datagram is dropped, in the order checked.
enum class Drop : uint8_t { None, Length, Magic, Version, Type, Token, Source };
constexpr size_t kDropReasons = 6;  // Length .. Source

struct Packet {
  PacketType type;
  uint16_t seq;      // steer seq (steer, keep-alive)
  int16_t angle;     // 0.1 degrees, right positive (steer, keep-alive)
  uint16_t eventId;  // shift and turn
};

inline uint16_t le16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

/** data is read only when len is kPacketLen. sessionToken 0: no session. The addresses are only
 *  compared (IPv4 as lwIP stores it). */
inline Drop check(const uint8_t* data, size_t len, uint32_t sessionToken, uint32_t sourceIp,
                  uint32_t sessionIp, Packet& out) {
  if (len != kPacketLen) return Drop::Length;
  if (data[0] != 'H' || data[1] != 'W') return Drop::Magic;
  if (data[2] != 1) return Drop::Version;
  if (data[3] < static_cast<uint8_t>(PacketType::Steer) || data[3] > static_cast<uint8_t>(PacketType::KeepAlive)) {
    return Drop::Type;
  }
  const uint32_t token = le16(data + 4) | (static_cast<uint32_t>(le16(data + 6)) << 16);
  if (sessionToken == 0 || token != sessionToken) return Drop::Token;
  if (sourceIp != sessionIp) return Drop::Source;
  out.type = static_cast<PacketType>(data[3]);
  out.seq = le16(data + 8);
  out.angle = static_cast<int16_t>(le16(data + 10));
  out.eventId = le16(data + 12);
  return Drop::None;
}

inline bool isSteer(PacketType t) {
  return t == PacketType::Steer || t == PacketType::KeepAlive;
}

/** Wrap-aware: seq is newer than last. */
inline bool seqNewer(uint16_t seq, uint16_t last) {
  return static_cast<int16_t>(static_cast<uint16_t>(seq - last)) > 0;
}

/** Event ids received within a window (each event comes 3 times, 30 ms apart). An id is kept
 *  for its whole window: with every slot taken, a new id is refused. */
class EventDedupe {
 public:
  static constexpr size_t kSize = 16;

  void clear() {
    for (bool& u : used_) u = false;
  }

  /** True (drop) if id was received within windowMs before nowMs, or every slot holds such an
   *  id; otherwise records it. */
  bool seen(uint16_t id, uint32_t nowMs, uint32_t windowMs) {
    size_t slot = kSize;
    for (size_t i = 0; i < kSize; i++) {
      const bool live = used_[i] && nowMs - ms_[i] < windowMs;
      if (live && id_[i] == id) return true;
      if (!live) slot = i;
    }
    if (slot == kSize) return true;
    id_[slot] = id;
    ms_[slot] = nowMs;
    used_[slot] = true;
    return false;
  }

 private:
  uint16_t id_[kSize] = {};
  uint32_t ms_[kSize] = {};
  bool used_[kSize] = {};
};

enum class Side : uint8_t { None, Left, Right };

struct SteerParams {
  int16_t startDeci;      // steering starts at or above, strength 0 (0.1 degrees)
  int16_t fullDeci;       // strength 1 at or above
  int16_t releaseDeci;    // an active steer ends below
  uint32_t smoothMs;      // time constant of the smoothing
  uint16_t stepPermille;  // smallest strength change that is sent
};

/** Bar angle to a held steer, once per owner pass with the newest sample: first-order smoothing
 *  against Wi-Fi bursts, hysteresis between releaseDeci and startDeci, and a result only on a
 *  change worth sending (side, a strength step, or strength reaching 0 or 1). */
class SteerMapper {
 public:
  explicit SteerMapper(const SteerParams& p) : p_(p) {}

  /** Forgets the angle and what was sent (nothing is held). */
  void reset() {
    haveAngle_ = false;
    side_ = Side::None;
    level_ = 0;
  }

  /** As reset(). @return true if a steer was held (send None) */
  bool release() {
    const bool held = side_ != Side::None;
    reset();
    return held;
  }

  /** New startDeci, fullDeci (above startDeci) and releaseDeci (below startDeci), then as release().
   *  @return true if a steer was held (send None) */
  bool setThresholds(int16_t startDeci, int16_t fullDeci, int16_t releaseDeci) {
    p_.startDeci = startDeci;
    p_.fullDeci = fullDeci;
    p_.releaseDeci = releaseDeci;
    return release();
  }

  /** @return true while a steer is held (as last sent) */
  bool held() const { return side_ != Side::None; }

  /** @return true when side / strength are to be sent */
  bool update(int16_t angleDeci, uint32_t nowMs, Side& side, float& strength) {
    if (!haveAngle_) {
      angle_ = angleDeci;
      haveAngle_ = true;
    } else {
      const float dt = static_cast<float>(nowMs - lastMs_);
      if (dt > 0.0f) angle_ += (angleDeci - angle_) * dt / (static_cast<float>(p_.smoothMs) + dt);
    }
    lastMs_ = nowMs;

    // At the input's resolution, so a steady angle is reached exactly.
    const float a = std::round(angle_);
    const int32_t mag = static_cast<int32_t>(std::fabs(a));
    const Side dir = a > 0.0f ? Side::Right : Side::Left;
    Side next = Side::None;
    if ((side_ == dir && mag >= p_.releaseDeci) || mag >= p_.startDeci) next = dir;
    // Strength as 0.1 degrees above startDeci: integers, so an exact step is sent.
    const int32_t range = p_.fullDeci - p_.startDeci;
    int32_t level = 0;
    if (next != Side::None) {
      level = mag - p_.startDeci;
      level = level < 0 ? 0 : (level > range ? range : level);
    }
    const int32_t change = level > level_ ? level - level_ : level_ - level;
    const bool send = next != side_ ||
                      (next != Side::None && change != 0 &&
                       (change * 1000 >= static_cast<int32_t>(p_.stepPermille) * range || level == 0 ||
                        level == range));
    if (send) {
      side_ = next;
      level_ = level;
    }
    side = side_;
    strength = static_cast<float>(level_) / static_cast<float>(range);
    return send;
  }

 private:
  SteerParams p_;
  bool haveAngle_ = false;
  float angle_ = 0.0f;  // smoothed, 0.1 degrees
  uint32_t lastMs_ = 0;
  Side side_ = Side::None;  // as last sent
  int32_t level_ = 0;       // as last sent, 0 .. fullDeci - startDeci
};

}  // namespace karoo
}  // namespace hw

#endif  // HOMEWIND_KAROO_CHANNEL_H
