/**
 * @file FanNamesBlob.h
 * @brief Arduino-free layout of the `fan_names` NVS blob
 *
 * Written by the fan setup mode next to `fans_data` / `fans_dys`, which have no
 * name field and stay unchanged (Refactoring/FAN_SETUP_MODE_CONCEPT.md 5.2).
 * Each entry holds the fan's key (Xiaomi fan id = first 8 token characters,
 * Dyson serial), so an entry counts only while the blob's slot holds that fan.
 * Firmware before the key exists ignores it.
 */

#ifndef HOMEWIND_FAN_NAMES_BLOB_H
#define HOMEWIND_FAN_NAMES_BLOB_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <strings.h>

#include "Crc16.h"

namespace hw {

constexpr uint8_t kFanNamesVersion = 1;
constexpr uint8_t kFanNamesSlots = 4;
constexpr size_t kFanNameMax = 33;    // 32 bytes UTF-8 + NUL
constexpr size_t kFanKeyMax = 24;     // incl. NUL
constexpr size_t kXiaomiIdLen = 8;    // fan id = first 8 token characters

#pragma pack(push, 1)
struct FanNamesEntry {
  char key[kFanKeyMax];   // empty = no entry
  char did[kFanKeyMax];   // Xiaomi device id from the cloud, else empty
  char name[kFanNameMax];
};

struct FanNamesData {
  uint8_t version;
  uint8_t reserved[3];
  FanNamesEntry fans[kFanNamesSlots];
  uint16_t crc16;  // CRC16-CCITT over all bytes before it
};
#pragma pack(pop)

static_assert(sizeof(FanNamesEntry) == 81, "FanNamesEntry size mismatch");
static_assert(sizeof(FanNamesData) == 330, "FanNamesData size mismatch");

/** Key of a stored fan: Xiaomi token (first 8 characters) or Dyson serial. */
inline void fanNamesKey(char (&out)[kFanKeyMax], const char* tokenOrSerial, bool xiaomi) {
  memset(out, 0, sizeof(out));
  if (!tokenOrSerial) return;
  strncpy(out, tokenOrSerial, xiaomi ? kXiaomiIdLen : sizeof(out) - 1);
}

inline void fanNamesSeal(FanNamesData& d) {
  d.version = kFanNamesVersion;
  d.crc16 = Crc16::calcCRC16(reinterpret_cast<const uint8_t*>(&d), sizeof(d) - sizeof(d.crc16));
}

/** Checks a blob as read from NVS; ignore it on false. */
inline bool fanNamesValid(const uint8_t* blob, size_t len) {
  if (blob == nullptr || len != sizeof(FanNamesData)) return false;
  const FanNamesData& d = *reinterpret_cast<const FanNamesData*>(blob);
  if (d.version != kFanNamesVersion) return false;
  if (d.crc16 != Crc16::calcCRC16(blob, sizeof(d) - sizeof(d.crc16))) return false;
  for (const FanNamesEntry& e : d.fans) {
    if (!memchr(e.key, '\0', sizeof(e.key)) || !memchr(e.did, '\0', sizeof(e.did)) ||
        !memchr(e.name, '\0', sizeof(e.name))) {
      return false;
    }
  }
  return true;
}

/** Entry of slot i when it belongs to the fan with this key, else nullptr. */
inline const FanNamesEntry* fanNamesFor(const FanNamesData& d, uint8_t i, const char* key) {
  if (i >= kFanNamesSlots || !key || !key[0]) return nullptr;
  const FanNamesEntry& e = d.fans[i];
  return e.key[0] && strcasecmp(e.key, key) == 0 ? &e : nullptr;
}

}  // namespace hw

#endif  // HOMEWIND_FAN_NAMES_BLOB_H
