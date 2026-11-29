#pragma once

/**
 * Thin Homewind façade over the active fan driver: Xiaomi (SmartMiFanAsync)
 * or, with HW_ENABLE_FAN_DYSON, Dyson (DysonFanAsync). Call sites use FanBus
 * only; FanController selects the driver once at boot from NVS fan_type.
 *
 * Each driver's manager lives in FanCommon's single claimable arena (claimed
 * in begin(), released in end()). Only one driver may claim it; call end()
 * before a warm re-begin or when shutting down for maintenance.
 */

#include <Arduino.h>
#include <FanCommon.h>
#include <SmartMiFanAsync.h>
#include "../app/Config.h"

enum class FanDriverType : uint8_t {
  None = 0,
  Xiaomi = 1,
  Dyson = 2
};

/** Driver-neutral slot snapshot (no driver info structs in Homewind APIs). */
struct FanSlotView {
  IPAddress ip;
  char model[24];  // Xiaomi model or Dyson product type
  bool ready;
  bool used;
  FanErr lastError;
  FanParticipationState participation;

  FanSlotView()
      : ip(0, 0, 0, 0),
        ready(false),
        used(false),
        lastError(FanErr::OK),
        participation(FanParticipationState::INACTIVE) {
    model[0] = '\0';
  }
};

namespace FanBus {

/** Before begin() only; Dyson is refused without HW_ENABLE_FAN_DYSON. */
bool select(FanDriverType type);
FanDriverType selected();

/** Starts the selected driver; false with no driver selected. */
bool begin();
void end();
void update();
void clear();
void prepareForSleep(bool closeSocket);
void setEventCallback(FanEventCallback cb);
void setHandshakeTtl(uint32_t seconds);

bool add(uint8_t index, const char* ipStr, const char* tokenHex,
         const char* model = nullptr);
#if HW_ENABLE_FAN_DYSON
bool addDyson(uint8_t index, const char* ipStr, const char* serial, const char* productType,
              const char* credential);
bool setIp(uint8_t index, const char* ipStr);  // Dyson only; closes the session
#endif
bool remove(uint8_t index);
FanMask used();
FanMask participating();
bool slot(uint8_t index, FanSlotView& out);
/** Fill used slots into `out[0..cap)`; returns count written. */
size_t copyUsedSlots(FanSlotView* out, size_t cap);
FanParticipationState participation(uint8_t index);

bool connect(uint32_t discoveryMs = 3000);
bool discover(FanMask slots, uint32_t durationMs = 3000);
bool connecting();
bool discovering();
void cancel();

void setEnabled(uint8_t index, bool enabled);
void setSoftActive(uint8_t index, bool soft);

CmdResult setPower(uint8_t index, bool on);
CmdResult setSpeed(uint8_t index, uint8_t pct);
CmdResult handshake(uint8_t index);
CmdAccept setPowerAll(bool on, Scope scope = Scope::PARTICIPATING);
CmdAccept setSpeedAll(uint8_t pct, Scope scope = Scope::PARTICIPATING);
bool commandPending();
bool commandPending(CmdKind kind);

}  // namespace FanBus
