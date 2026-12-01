/**
 * @file FanSetupServer.h
 * @brief HTTP routes of the fan setup mode (setup page, session, state, cancel)
 */

#ifndef HOMEWIND_FAN_SETUP_SERVER_H
#define HOMEWIND_FAN_SETUP_SERVER_H

#include "../app/Config.h"

#if HW_ENABLE_FAN_SETUP
#include <ESPAsyncWebServer.h>

namespace FanSetupServer {

/** DNS rebinding: only the device IP or its own hostname (bare or with a home suffix) may address it. */
bool hostAllowed(AsyncWebServerRequest* request);

/** Setup mode only. Before the WML routes: the first handler for "/" wins. */
void registerRoutes(AsyncWebServer* server);

/** Setup mode only. After the WML routes: replaces their notFound handler. */
void registerNotFound(AsyncWebServer* server);

}  // namespace FanSetupServer

#endif  // HW_ENABLE_FAN_SETUP
#endif  // HOMEWIND_FAN_SETUP_SERVER_H
