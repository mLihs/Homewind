/**
 * @file FanSetupLogin.h
 * @brief Cloud logins of the fan setup mode (Dyson e-mail code, Xiaomi QR)
 *
 * All cloud calls run in one login task; web handlers only queue a command and
 * read a snapshot. Sessions and results live in PSRAM when the board has it.
 * Tokens and credentials stay on the device: the snapshot carries list indices,
 * names and the credential length, never the secret itself.
 */

#ifndef HOMEWIND_FAN_SETUP_LOGIN_H
#define HOMEWIND_FAN_SETUP_LOGIN_H

#include <stdint.h>

#include <stddef.h>

class String;

namespace fansetup {
struct XiaomiFan;
struct DysonDevice;
}

namespace FanSetupLogin {

enum Result { OK, BUSY, BAD_INPUT, WAIT, NOT_READY, PAUSED };

/** Loop task, setup mode only: starts the task and SNTP once the station is online. */
void loop(bool staOnline);

/** Loop task, before the restart out of the setup mode: stops the task, then wipes all secrets.
 *  Call until it returns true (the task finishes its current request first, at most 20 s). */
bool shutdown();

/** Web handlers. waitS is set for WAIT. */
Result dysonCode(const char* email, const char* country, const char* culture, uint32_t& waitS);
Result dysonVerify(const char* code, const char* password);
Result xiaomiStart(const char* region);
/** After a Xiaomi login: look in another region without a new QR code. */
Result xiaomiRegion(const char* region);
/** Stops a waiting QR login or a region scan. */
void cancel();

/** True while a command runs; the mode counts this as activity. */
bool busy();

/** Loop task: no new command (PAUSED) until resume(), so a fan check never runs beside a TLS
 *  session. False while a command runs. */
bool pause();
void resume();

/** Copies a complete list item including its secret, only if it is still the one with this
 *  did/serial (the list can be rebuilt between the snapshot and the request); nullptr skips
 *  the check. False past the end of the list. */
bool copyXiaomi(size_t i, const char* did, fansetup::XiaomiFan& out);
bool copyDyson(size_t i, const char* serial, fansetup::DysonDevice& out);

/** Appends the login snapshot as a JSON object. */
void appendState(String& out);

/** Appends s as a JSON string with quotes. */
void addJsonString(String& out, const char* s);

}  // namespace FanSetupLogin

#endif  // HOMEWIND_FAN_SETUP_LOGIN_H
