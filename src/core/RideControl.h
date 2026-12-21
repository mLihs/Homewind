/**
 * @file RideControl.h
 * @brief Virtual Ride Control: shifting and steering in Zwift (Zwift protocol) or MyWhoosh (OBC)
 *
 * One owner task runs the HomewindRideControl library; Touch, Karoo and the test API post
 * commands from any task. The Karoo companion channel (docs/RIDE_CONTROL_COMPANION.md): its UDP
 * receive callback runs in the lwIP thread, the owner task opens the socket while the feature is
 * on, the input is the Karoo and Wi-Fi is up, and turns the bar angle into steer() calls.
 * Touch gyro steering (feature on, input Touch, gyro switch on): the owner task switches the
 * IMU's steering on and off and feeds its bar angle through the same mapping into steer().
 * Settings: NVS blob `ride_ctl` (namespace "homewind"), the steer start in its own key
 * `ride_dz` (uint8, 0.1 degrees), on the Touch the gyro switch `ride_gyro` (uint8 0|1) and the
 * display orientation while gyro steering runs `ride_rot` (uint8, 0 normal, 1 180 degrees).
 * Feature switch, input, steer start, gyro switch and orientation apply at runtime, the protocol
 * and a Zwift reset after a save and a restart.
 * Missing or invalid blob -> off, OBC, input Touch (Basic: always the Karoo), new serial base,
 * and the defaults below. Missing or invalid key -> steer start 3.0 degrees, gyro steering off,
 * orientation normal.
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

enum class SessionResult : uint8_t { Ok, NotStarted, Maintenance, RestartPending, Off, InputTouch, Wait, NoIpv4 };

constexpr size_t kAppNameMax = 32;
constexpr int16_t kSteerFull = 1000;
constexpr size_t kKarooDropReasons = 6;

// Steer start ("dead zone"): the bar angle where steering starts, 0.1 degrees, for the Karoo and
// the Touch gyro alike. An active steer ends 1 degree below it; full steer is 8 degrees above it.
constexpr uint8_t kSteerStartMin = 30;
constexpr uint8_t kSteerStartMax = 120;
constexpr uint8_t kSteerStartStep = 30;
constexpr uint8_t kSteerStartDefault = HW_RC_STEER_START_DECIDEG;
constexpr uint8_t kSteerReleaseGap = HW_RC_STEER_START_DECIDEG - HW_RC_STEER_RELEASE_DECIDEG;
constexpr uint8_t kSteerFullGap = HW_RC_STEER_FULL_DECIDEG - HW_RC_STEER_START_DECIDEG;
static_assert(HW_RC_STEER_FULL_DECIDEG > HW_RC_STEER_START_DECIDEG && kSteerStartMin > kSteerReleaseGap,
              "steer start range");

/** Full steer angle of a steer start, 0.1 degrees. */
constexpr int16_t steerFullDeci(uint8_t start) { return static_cast<int16_t>(start + kSteerFullGap); }

constexpr bool validSteerStart(int deci) {
  return deci >= kSteerStartMin && deci <= kSteerStartMax && deci % kSteerStartStep == 0;
}
static_assert(validSteerStart(kSteerStartDefault), "default steer start");

// Karoo companion channel (docs/RIDE_CONTROL_COMPANION.md).
struct KarooCounters {
  uint32_t ok;                        // valid packets
  uint32_t drop[kKarooDropReasons];   // length, magic, version, type, token, source
  uint32_t dup;                       // event id received within 2 s or no free id slot, or steer seq not newer
  uint32_t sessions;                  // sessions started
  uint32_t maxDelayMs;                // longest time from receive until a shift or turn went to the library
};

struct Status {
  bool enabled;                 // stored feature switch
  StateKind state;
  char app[kAppNameMax + 1];    // connected app ("" = generic or none)
  Protocol protocol;            // running protocol; a stored change applies after a reboot
  Input input;
  bool gyro;                    // stored gyro steering switch (Basic: always false)
  bool gyroRotated;             // display at 180 degrees while gyro steering runs (Basic: always false)
  uint8_t steerStart;           // stored steer start, 0.1 degrees (kSteerStartMin .. kSteerStartMax)
  bool companion;               // Karoo companion live: a valid packet within the last 3 s
  int16_t steer;                // last steer sent, -kSteerFull (full left) .. kSteerFull, 0 = straight
  KarooCounters karoo;
  uint32_t dropInput;           // source is not the selected input
  uint32_t dropAge;             // Karoo command older than 1.5 s when taken
  uint32_t dropBurst;           // shift or turn: 4 taps pending in the library, or it refused (Failed)
  uint32_t dropStopped;         // taken while no target runs (off, maintenance, restart), or a Karoo
                                // event of an ended session
  uint32_t dropNotSent;         // shift or turn refused with NoApp, or a shift the library reported not sent
                                // (not the shifts an input change or a stop drops)
  uint32_t dropQueueFull;
  uint32_t stackFreeMin;        // owner task stack high-water mark, bytes
  uint32_t maxLoopGapMs;        // longest time between two library loop() calls
  bool saveFailed;              // last settings write failed; loop() retries every 5 s
  bool restartPending;          // protocol change or Zwift reset waits for its restart (saved or
                                // not yet saved; maintenance may own the restart)
};

/** Loop task, once at boot, never in fan setup mode: loads the settings, builds the stored
 *  protocol and starts the owner task. */
bool begin();

/** Loop task: saves changed settings (a failed write is retried every 5 s), then requests the
 *  restart for a protocol change or Zwift reset once no newer change is unsaved. From maintenance
 *  admission on it writes and requests nothing. */
void loop();

/** Any task: applied at runtime, saved by loop(). False before begin(), once maintenance
 *  admission is closed or once a restart is pending (MaintenanceMode::restartPending()). The
 *  owner task sees every switch-off and input change, also when undone before its next pass. */
bool setEnabled(bool on);
/** As setEnabled(). Basic: always false (the input is the Karoo). */
bool setInput(Input input);
/** Any task: gyro steering switch, applied at runtime (acts with the feature on and input Touch)
 *  and saved by loop(); false in the cases of setEnabled(). Gyro steering going off for any
 *  reason: releaseAll() on the owner task's next pass. Basic: always false (no IMU). */
bool setGyro(bool on);
/** Any task: display orientation while gyro steering runs (false normal, true 180 degrees),
 *  saved by loop(). The owner task hands it to the IMU task, which turns the display when gyro
 *  steering goes on and at once while it runs; auto-rotation stays locked meanwhile. False in the
 *  cases of setEnabled(). Basic: always false (no display). */
bool setGyroRotation(bool rotated180);
/** Any task: steer start (validSteerStart(), else false), release 1 degree below it, for both
 *  inputs; saved by loop(). The owner task's next pass sets it in the mapping and the Touch gyro
 *  logic and releases a held steer once. False in the cases of setEnabled(). */
bool setSteerStart(uint8_t deci);
/**
 * Any task: stores the protocol and restarts. loop() saves it and only then calls
 * MaintenanceMode::requestRestartIfIdle(); Status::restartPending is set from here on, also while
 * unsaved or left to maintenance, and a failed write shows in Status::saveFailed. Maintenance owns
 * NVS and the restart: a request not yet saved when maintenance is admitted is dropped; with an
 * admission during the save it is saved, but the restart is left to maintenance. Only once the
 * restart is requested are maintenance admission and settings refused. Only this restart waits
 * for earlier changes to be saved; any other restart can lose a change not yet saved (also during
 * the 5 s retry after a failed write). The running protocol (Status::protocol) with no restart
 * wanted yet (Status::restartPending) is accepted without storing or restarting; with one wanted
 * it is stored and restarts like any other.
 * @return false before begin(), once maintenance admission is closed or a restart is pending
 *         (MaintenanceMode::restartPending())
 */
bool setProtocol(Protocol protocol);
/** As setProtocol(), with a new serial base (Zwift sees a new device). */
bool zwiftReset();

/**
 * Any task, never blocks.
 * @param value steer strength in 1/1000 for SteerLeft / SteerRight (kSteerFull = full), else unused
 * @return false if not started or the queue is full (counted)
 */
bool post(Source source, Command command, int16_t value = kSteerFull);

/**
 * Any task: starts the Karoo companion session for the caller and replaces any other (new
 * token, steer seq, event ids and liveness). The session ends when the feature is switched off,
 * the input changes, maintenance is admitted or a restart is requested or wanted (protocol change,
 * Zwift reset). Its events and angle are not used after it ended or was replaced.
 * @param ipv4 caller's IPv4 address as lwIP stores it; UDP packets must come from it. 0: NoIpv4
 * @param token Ok: the new token, never 0
 * @param retryAfterS Wait: seconds until a call is accepted (one per HW_RC_SESSION_INTERVAL_MS)
 */
SessionResult startSession(uint32_t ipv4, uint32_t& token, uint32_t& retryAfterS);
/** Any task: a session exists and its address is ipv4 (never for 0). */
bool sessionFor(uint32_t ipv4);

/** Wi-Fi service: true once mDNS has begun after a connect, false before mDNS may end. The
 *  library sees Wi-Fi as up only while this is true. */
void setMdnsUp(bool up);
/** Any task: no mDNS call of the owner task can follow (its services are withdrawn after
 *  setMdnsUp(false), or no target runs). mDNS must not end before this is true. */
bool mdnsIdle();
/** Any task: call after every MDNS.begin() (an MDNS.end() drops every service). The running
 *  targets announce their services again on the owner task's next pass. No-op before begin(). */
void mdnsRestarted();

/** Any task: no target runs. Once maintenance admission is closed or a restart is pending, none
 *  starts again; maintenance ACK and the restart wait for this. */
bool stopped();

/** Any task. */
void status(Status& out);

}  // namespace RideControl

#endif  // HW_ENABLE_RIDE_CONTROL

#endif  // HOMEWIND_RIDE_CONTROL_MODULE_H
