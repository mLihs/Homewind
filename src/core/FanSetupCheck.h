/**
 * @file FanSetupCheck.h
 * @brief Connection check of new and changed fans in the fan setup mode
 *
 * Connects each slot of the draft whose IP or key changed once, through FanBus with
 * the driver of the chosen manufacturer, and stops the driver again. The fan is not
 * switched. Runs only while the login task is idle and keeps it paused meanwhile, so
 * no TLS session runs beside the driver.
 */

#ifndef HOMEWIND_FAN_SETUP_CHECK_H
#define HOMEWIND_FAN_SETUP_CHECK_H

namespace FanSetupCheck {

/** Loop task, setup mode: one check at a time. */
void loop(bool staOnline);
/** True while a check runs; the mode counts this as activity. */
bool busy();
/** Loop task, when the mode ends: stops the driver and zeroes the key. */
void stop();

}  // namespace FanSetupCheck

#endif  // HOMEWIND_FAN_SETUP_CHECK_H
