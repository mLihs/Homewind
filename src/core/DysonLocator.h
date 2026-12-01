#pragma once

#include "../app/Config.h"

#if HW_ENABLE_FANS && HW_ENABLE_FAN_DYSON

#include <IPAddress.h>

/**
 * Finds the current IP of a stored Dyson by its serial (Refactoring/DYSON_MDNS_SETUP.md):
 * the router's DNS first (a Dyson registers its serial as DHCP hostname; only an
 * address in the station's subnet counts), then mDNS `_dyson_mqtt._tcp`.
 * Non-blocking; one lookup at a time.
 */
namespace DysonLocator {

enum class Result : uint8_t { BUSY, FOUND, NOT_FOUND };

// False while another lookup runs.
bool start(const char* serial);
// Call from loop() until it returns something other than BUSY.
Result poll(IPAddress& ip);
bool busy();

}  // namespace DysonLocator

#endif
