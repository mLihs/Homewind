/**
 * @file FanSetupMode.h
 * @brief Fan setup mode lifecycle (Refactoring/FAN_SETUP_MODE_CONCEPT.md)
 *
 * Normal mode: arm() stores a one-time token in RTC memory, requestEnter() lets
 * App switch the fans off and restart. The next boot reads and clears the flag
 * (captureBoot) and runs the setup path without BLE, fans, OTA and WebSocket.
 * The browser that sent fan/setup trades the token for a session cookie once;
 * the mode ends with a restart into normal mode (cancel, idle or WiFi timeout).
 *
 * Web handlers (AsyncTCP task) and loop() (loop task) share only atomics.
 */

#ifndef HOMEWIND_FAN_SETUP_MODE_H
#define HOMEWIND_FAN_SETUP_MODE_H

#include <stddef.h>
#include <stdint.h>

namespace FanSetupMode {

constexpr size_t kTokenHexLen = 32;    // 16 random bytes
constexpr size_t kSessionHexLen = 32;  // 16 random bytes

/** Call once at boot before any subsystem starts. Reads and clears the RTC request. */
void captureBoot();

/** This boot runs the fan setup path. */
bool active();

/** Normal mode: true once; App then switches the fans off and restarts (see enterPending). */
bool requestEnter();
bool enterPending();

/** Normal mode, after requestEnter(): store a request with a new token and the fan type
 *  (hw::kFanType*) for the next boot. out >= kTokenHexLen + 1. */
bool arm(char* tokenHex, size_t len, uint8_t fanType);

/** Setup mode: the fan type chosen for this session (hw::kFanType*). */
uint8_t fanType();

/** Normal mode: drop the stored request (maintenance took over before the restart). */
void disarm();

/** Setup mode: trade the boot token for a session id, once. out >= kSessionHexLen + 1. */
bool openSession(const char* tokenHex, char* sessionHex, size_t len);
bool sessionMatches(const char* sessionHex);

/** Setup mode: a request from the session; restarts the idle timeout. */
void noteActivity();
uint32_t idleLeftMs();

/** Setup mode: end without saving (restart into normal mode). */
void requestExit();

/** Setup mode, loop task: starts the login task, timeouts and exit (wipes the login secrets first). */
void loop(bool staOnline, bool apActive);

}  // namespace FanSetupMode

#endif  // HOMEWIND_FAN_SETUP_MODE_H
