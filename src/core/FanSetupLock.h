#pragma once

#include <string.h>

namespace hw {

// Fan writes that only the fan setup mode may do; in normal mode they answer 409 fan_setup_required.
// A path matches like an ESPAsyncWebServer route: the path itself or anything below it ("/x/...").
inline bool fanSetupLocked(const char* path) {
  static const char* const kLocked[] = {
      "/api/v1/action/fan/add",
      "/api/v1/action/fan/update",
      "/api/v1/action/fan/remove",
      "/api/v1/action/fan/type",
  };
  if (!path) return false;
  for (const char* locked : kLocked) {
    const size_t n = strlen(locked);
    if (strncmp(path, locked, n) == 0 && (path[n] == '\0' || path[n] == '/')) return true;
  }
  return false;
}

}  // namespace hw
