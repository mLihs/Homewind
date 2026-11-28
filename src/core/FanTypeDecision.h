/**
 * @file FanTypeDecision.h
 * @brief Arduino-free boot decision for the NVS `fan_type` key
 *
 * Refactoring/FAN_DRIVER_CONCEPT.md §4.5/§4.6: the key holds 1 = Xiaomi or
 * 2 = Dyson. A missing key on a device with stored Xiaomi fans migrates once
 * to Xiaomi; otherwise the type stays "not chosen". Shared by FanController
 * and tests/fan_type_decision_test.cpp.
 */

#ifndef HOMEWIND_FAN_TYPE_DECISION_H
#define HOMEWIND_FAN_TYPE_DECISION_H

#include <cstdint>

namespace hw {

constexpr uint8_t kFanTypeNone = 0;
constexpr uint8_t kFanTypeXiaomi = 1;
constexpr uint8_t kFanTypeDyson = 2;

inline bool fanTypeValid(uint8_t t) { return t == kFanTypeXiaomi || t == kFanTypeDyson; }

/** `persistXiaomi` is set when the migration must write fan_type = Xiaomi. */
inline uint8_t fanTypeResolve(bool hasKey, uint8_t stored, bool xiaomiFansStored,
                              bool& persistXiaomi) {
  persistXiaomi = false;
  if (hasKey) return fanTypeValid(stored) ? stored : kFanTypeNone;
  if (!xiaomiFansStored) return kFanTypeNone;
  persistXiaomi = true;
  return kFanTypeXiaomi;
}

}  // namespace hw

#endif  // HOMEWIND_FAN_TYPE_DECISION_H
