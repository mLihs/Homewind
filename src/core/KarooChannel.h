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

/** Event ids received within a window (each event comes 3 times, 30 ms apart). A full table
 *  replaces its oldest id. */
class EventDedupe {
 public:
  static constexpr size_t kSize = 8;

  void clear() {
    for (bool& u : used_) u = false;
  }

  /** True if id was received within windowMs before nowMs; otherwise records it. */
  bool seen(uint16_t id, uint32_t nowMs, uint32_t windowMs) {
    size_t slot = 0;
    uint32_t slotAge = 0;
    for (size_t i = 0; i < kSize; i++) {
      const uint32_t age = used_[i] ? nowMs - ms_[i] : UINT32_MAX;
      if (age < windowMs && id_[i] == id) return true;
      if (age >= slotAge) {
        slot = i;
        slotAge = age;
      }
    }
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
  int16_t startDeci;    // steering starts at or above, strength 0 (0.1 degrees)
  int16_t fullDeci;     // strength 1 at or above
  int16_t releaseDeci;  // an active steer ends below
  uint32_t smoothMs;    // time constant of the smoothing
  float step;           // smallest strength change that is sent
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
    strength_ = 0.0f;
  }

  /** As reset(). @return true if a steer was held (send None) */
  bool release() {
    const bool held = side_ != Side::None;
    reset();
    return held;
  }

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
    const float mag = std::fabs(a);
    const Side dir = a > 0.0f ? Side::Right : Side::Left;
    Side next = Side::None;
    if ((side_ == dir && mag >= p_.releaseDeci) || mag >= p_.startDeci) next = dir;
    float s = 0.0f;
    if (next != Side::None) {
      s = (mag - p_.startDeci) / static_cast<float>(p_.fullDeci - p_.startDeci);
      s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
    }
    const bool send = next != side_ ||
                      (next != Side::None && s != strength_ &&
                       (std::fabs(s - strength_) >= p_.step || s == 0.0f || s == 1.0f));
    if (send) {
      side_ = next;
      strength_ = s;
    }
    side = side_;
    strength = strength_;
    return send;
  }

 private:
  SteerParams p_;
  bool haveAngle_ = false;
  float angle_ = 0.0f;  // smoothed, 0.1 degrees
  uint32_t lastMs_ = 0;
  Side side_ = Side::None;  // as last sent
  float strength_ = 0.0f;   // as last sent
};

}  // namespace karoo
}  // namespace hw

#endif  // HOMEWIND_KAROO_CHANNEL_H
