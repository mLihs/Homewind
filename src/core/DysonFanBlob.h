/**
 * @file DysonFanBlob.h
 * @brief Arduino-free layout and decoding of the `fans_dys` NVS blob
 *
 * One entry per fan slot (Refactoring/FAN_DRIVER_CONCEPT.md §4.5): serial
 * (= MQTT user and fan identity), product type (topic prefix), the local MQTT
 * credential, IP and flags. The credential lives only here and in the
 * DysonFanAsync arena, never in FanConfig or any API/WebSocket output.
 * Shared by FanController and tests/fan_type_decision_test.cpp.
 */

#ifndef HOMEWIND_DYSON_FAN_BLOB_H
#define HOMEWIND_DYSON_FAN_BLOB_H

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "Crc16.h"

namespace hw {

constexpr uint8_t kDysonNvsVersion = 1;
constexpr uint8_t kDysonNvsSlots = 4;
constexpr size_t kDysonSerialMax = 24;   // incl. NUL
constexpr size_t kDysonProductMax = 8;   // incl. NUL
constexpr size_t kDysonCredMax = 90;     // 88-char credential + NUL, 1 spare

#pragma pack(push, 1)
struct DysonFanNvsEntry {
  char serial[kDysonSerialMax];
  char product[kDysonProductMax];
  char cred[kDysonCredMax];
  uint8_t ip[4];
  uint8_t enabled;
  uint8_t used;
};

struct DysonFanNvsData {
  uint8_t version;
  uint8_t postConnectSpeed;
  uint8_t reserved[2];
  DysonFanNvsEntry fans[kDysonNvsSlots];
  uint16_t crc16;  // CRC16-CCITT over all bytes before it
};
#pragma pack(pop)

static_assert(sizeof(DysonFanNvsEntry) == 128, "DysonFanNvsEntry size mismatch");
static_assert(sizeof(DysonFanNvsData) == 518, "DysonFanNvsData size mismatch");

enum class DysonFanLoad : uint8_t { OK, BAD_SIZE, BAD_VERSION, BAD_CRC, BAD_VALUE };

inline bool dysonTerminated(const char* s, size_t cap) {
  return memchr(s, '\0', cap) != nullptr;
}

inline bool dysonEntryValid(const DysonFanNvsEntry& e) {
  if (!dysonTerminated(e.serial, sizeof(e.serial)) ||
      !dysonTerminated(e.product, sizeof(e.product)) ||
      !dysonTerminated(e.cred, sizeof(e.cred))) {
    return false;
  }
  if (!e.used) return true;
  return e.serial[0] && e.product[0] && e.cred[0];
}

inline void dysonFanSeal(DysonFanNvsData& d) {
  d.version = kDysonNvsVersion;
  d.crc16 = Crc16::calcCRC16(reinterpret_cast<const uint8_t*>(&d), sizeof(d) - sizeof(d.crc16));
}

/** Checks a blob as read from NVS; discard it on anything but OK. */
inline DysonFanLoad dysonFanValidate(const uint8_t* blob, size_t len) {
  if (blob == nullptr || len != sizeof(DysonFanNvsData)) return DysonFanLoad::BAD_SIZE;
  const DysonFanNvsData& d = *reinterpret_cast<const DysonFanNvsData*>(blob);
  if (d.version != kDysonNvsVersion) return DysonFanLoad::BAD_VERSION;
  if (d.crc16 != Crc16::calcCRC16(blob, sizeof(d) - sizeof(d.crc16))) return DysonFanLoad::BAD_CRC;
  for (const DysonFanNvsEntry& e : d.fans) {
    if (!dysonEntryValid(e)) return DysonFanLoad::BAD_VALUE;
  }
  return DysonFanLoad::OK;
}

}  // namespace hw

#endif  // HOMEWIND_DYSON_FAN_BLOB_H
