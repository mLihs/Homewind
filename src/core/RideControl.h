/**
 * @file RideControl.h
 * @brief Virtual Ride Control: shifting and steering in Zwift (Zwift protocol) or MyWhoosh (OBC)
 *
 * One owner task runs the HomewindRideControl library; Touch, Karoo and the test API post
 * commands from any task. Settings: NVS blob `ride_ctl` (namespace "homewind"). Feature switch
 * and input apply at runtime, the protocol and a Zwift reset after a reboot.
 * Missing or invalid blob -> off, OBC, input Touch (Basic: always the Karoo), new serial base.
 */

#ifndef HOMEWIND_RIDE_CONTROL_MODULE_H
#define HOMEWIND_RIDE_CONTROL_MODULE_H

#include "../app/Config.h"

#if HW_ENABLE_RIDE_CONTROL

#include <stddef.h>
#include <stdint.h>

namespace RideControl {

enum class Protocol : uint8_t { Obc, Zwift };
enum class Input : uint8_t { Touch, Karoo };
enum class Source : uint8_t { Touch, Karoo, Test };
enum class Command : uint8_t { ShiftUp, ShiftDown, TurnLeft, TurnRight, SteerLeft, SteerRight, SteerNone };
enum class StateKind : uint8_t { Off, NoWifi, Waiting, App, Lost };

constexpr size_t kAppNameMax = 32;
constexpr int16_t kSteerFull = 1000;

struct Status {
  bool enabled;                 // stored feature switch
  StateKind state;
  char app[kAppNameMax + 1];    // connected app ("" = generic or none)
  Protocol protocol;            // running protocol; a stored change applies after a reboot
  Input input;
  bool companion;               // Karoo companion live (package 3: always false)
  uint32_t dropInput;           // source is not the selected input
  uint32_t dropAge;             // Karoo command older than 1.5 s when taken
  uint32_t dropBurst;           // 4 shifts still pending in the library
  uint32_t dropQueueFull;
  uint32_t stackFreeMin;        // owner task stack high-water mark, bytes
  uint32_t maxLoopGapMs;        // longest time between two library loop() calls
};

/** Loop task, once at boot, never in fan setup mode: loads the settings, builds the stored
 *  protocol and starts the owner task. */
bool begin();

/** Loop task: saves a queued settings change. */
void loop();

/** Any task. False before begin() or once maintenance admission is closed. */
bool setEnabled(bool on);
/** Basic: always false (the input is the Karoo). */
bool setInput(Input input);
/** Stored only; the caller restarts. */
bool setProtocol(Protocol protocol);
/** Stores a new serial base (Zwift sees a new device); the caller restarts. */
bool zwiftReset();

/**
 * Any task, never blocks.
 * @param value steer strength in 1/1000 for SteerLeft / SteerRight (kSteerFull = full), else unused
 * @return false if not started or the queue is full (counted)
 */
bool post(Source source, Command command, int16_t value = kSteerFull);

/** Wi-Fi service, after every MDNS.begin(): the running target announces itself again. */
void noteMdnsBegun();

/** Any task. */
void status(Status& out);

}  // namespace RideControl

#endif  // HW_ENABLE_RIDE_CONTROL

#endif  // HOMEWIND_RIDE_CONTROL_MODULE_H
