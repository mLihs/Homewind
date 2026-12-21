/**
 * @file RideControlView.h
 * @brief Web view of RideControl::Status: state key and app name, shared by the state answer
 *        and the RIDE_CONTROL WebSocket frame
 */

#ifndef HOMEWIND_RIDE_CONTROL_VIEW_H
#define HOMEWIND_RIDE_CONTROL_VIEW_H

#include "../app/Config.h"

#if HW_ENABLE_RIDE_CONTROL

#include "../core/RideControl.h"

namespace hw {

/** Feature switch off reads as Off. */
inline RideControl::StateKind rideControlViewState(const RideControl::Status& rc) {
  return rc.enabled ? rc.state : RideControl::StateKind::Off;
}

/** The app name is network input: printable ASCII only, none of the state format's separators.
 *  Empty unless an app is connected. out holds kAppNameMax + 1 bytes. @return length */
inline size_t rideControlViewApp(const RideControl::Status& rc, char* out) {
  size_t n = 0;
  if (rc.enabled && rc.state == RideControl::StateKind::App) {
    for (size_t i = 0; i < RideControl::kAppNameMax && rc.app[i]; i++) {
      const unsigned char c = static_cast<unsigned char>(rc.app[i]);
      if (c == ' ' && n == 0) continue;
      out[n++] = (c == '=' || c == ',') ? '_' : (c < 0x20 || c > 0x7E) ? '?' : static_cast<char>(c);
    }
    while (n > 0 && out[n - 1] == ' ') n--;
  }
  out[n] = '\0';
  return n;
}

}  // namespace hw

#endif  // HW_ENABLE_RIDE_CONTROL

#endif  // HOMEWIND_RIDE_CONTROL_VIEW_H
