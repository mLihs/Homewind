# API Documentation

This document covers all HTTP API endpoints and the WebSocket binary telemetry protocol.

---

## HTTP API Overview

All HTTP APIs use **form-urlencoded** requests (query parameters or body) and return **text/plain** responses (no JSON). This simplifies parsing and reduces memory usage.

**Base URL**: `http://<device-ip>/` (default port 80)

**Response Format**:
- Success: `"OK"` (HTTP 200)
- Error: `"ERR:<message>"` (HTTP 4xx/5xx)

**HTTP Status Codes**:
- `200 OK`: Success
- `400 Bad Request`: Invalid parameters
- `409 Conflict`: Operation conflict (e.g., already connected)
- `500 Server Error`: Internal error
- `503 Service Unavailable`: System not ready or maintenance mode

**Readiness**: All endpoints check `SystemState::isReady()` and return `503` if system not ready.

---

## Static Assets

**File**: `src/web/WebServer.cpp`

All static assets are served automatically from PROGMEM.

| Route | Asset | Description |
|-------|-------|-------------|
| `GET /` | `index.html` | Main web UI |
| `GET /index.html` | `index.html` | Main web UI |

`app.css` and `app.js` are inlined into `index.html` at build time, so the whole UI is one request.

**Features**:
- Automatic GZIP compression
- ETag support (304 Not Modified)
- Cache-Control: `no-cache` (revalidated via ETag on every load)

---

## Action API (`/api/v1/action/*`)

**File**: `src/web/ApiActions.cpp`

All action endpoints use **POST** method with form-urlencoded parameters.

**CSRF:** Every POST under `/api/v1/action/*` and `POST /api/v1/settings/set` requires the header `X-Homewind: 1`. Without it the device answers `403 Forbidden`. The WebUI sends it automatically. From curl: `-H 'X-Homewind: 1'`.

### Sensor Actions

#### Connect Sensor
```
POST /api/v1/action/sensor/connect?name=<sensor-name>
```
Connect to a configured sensor by name. The sensor must be configured first using `/api/v1/action/sensor/set`.

**Parameters**:
- `name` (required): Sensor name/identifier

**Response**: `"OK"` or `"ERR:<message>"`

**Status Codes**:
- `200 OK`: Success
- `400 Bad Request`: Missing or invalid name
- `404 Not Found`: Sensor not configured
- `409 Conflict`: Sensor already connected
- `503 Service Unavailable`: System not ready

---

#### Disconnect Sensor
```
POST /api/v1/action/sensor/disconnect?name=<sensor-name>
```
Disconnect from a sensor. The sensor configuration is preserved and can be reconnected later.

**Parameters**:
- `name` (required): Sensor name/identifier

**Response**: `"OK"` or `"ERR:<message>"`

**Status Codes**:
- `200 OK`: Success
- `400 Bad Request`: Missing or invalid name
- `404 Not Found`: Sensor not configured
- `503 Service Unavailable`: System not ready

---

#### Delete Sensor
```
POST /api/v1/action/sensor/delete?name=<sensor-name>
```
Remove a sensor from configuration and disconnect it.

**Parameters**:
- `name` (required): Sensor name/identifier

**Response**: `"OK"` or `"ERR:<message>"`

**Status Codes**:
- `200 OK`: Success
- `400 Bad Request`: Missing or invalid name
- `404 Not Found`: Sensor not found
- `503 Service Unavailable`: System not ready

---

#### Set/Add Sensor
```
POST /api/v1/action/sensor/set?generation=<discovery-generation>&index=<discovery-index>[&force=1]
```
Save a sensor from the discovery list. The request is queued; the main loop resolves name, type, MAC and address type from the discovery snapshot, saves NVS and adds the sensor to the BLE library.

**Parameters**:
- `generation` (since 1.6.0): `generation` from the `DISCOVERY_RESULTS` frame the index came from. If it is missing (pre-1.6.0 WebUI), the current discovery list is used.
- `index` (required): Index from `DISCOVERY_RESULTS`. Use `index=-1` to cancel.
- `force` / `forceApply` (optional): `1` = disconnect a connected sensor of the same type now; otherwise the change applies after it disconnects.

A sensor without a name is stored with its MAC as name. If the other sensor type already uses the MAC, the sensor is saved but not active; `SENSORS_SNAPSHOT` reports it as duplicate.

**Response**: `"OK"` or `"ERR:<message>"`

**Status Codes**:
- `200 OK`: Queued
- `400 Bad Request`: Missing or invalid parameters
- `409 Conflict`: Generation or index not in the current discovery snapshot, or maintenance active
- `503 Service Unavailable`: System not ready or command queue full

**Example**:
```
POST /api/v1/action/sensor/set?generation=3&index=0
```

---

#### Reload Sensors
```
POST /api/v1/action/sensor/reload
```
Reload all sensors from NVS configuration and reconnect them.

**Response**: `"OK"` or `"ERR:<message>"`

**Status Codes**:
- `200 OK`: Success
- `503 Service Unavailable`: System not ready

---

#### Pause BLE Server
```
POST /api/v1/action/sensor/server/pause
```
Pause BLE server (stop advertising, disconnect clients). The WebUI pauses for a sensor search; the pause ends on its own 30 s after the last pause request, so a page closed during a search does not leave the relay paused.

**Response**: `"OK"` or `"ERR:<message>"`

---

#### Resume BLE Server
```
POST /api/v1/action/sensor/server/resume
```
Resume BLE server (start advertising, accept clients).

**Response**: `"OK"` or `"ERR:<message>"`

---

### Discovery Actions

#### Start Discovery
```
POST /api/v1/action/discovery/start?type=<sensor-type>
```
Start BLE sensor discovery.

**Parameters**:
- `type` (optional): Sensor type (`HR`, `CSC` or `PWR`); empty = all

**Response**: `"OK"` (request queued) or `"ERR:<message>"`

**Note (1.6.0)**: The start runs on the main loop. If a discovery is still open, the start is refused and `DISCOVERY_STATUS` reports `error=1` (busy); the HTTP status stays 200. Results arrive in `DISCOVERY_RESULTS` with a new `generation`.

---

#### Stop Discovery
```
POST /api/v1/action/discovery/stop
```
Stop BLE sensor discovery.

**Response**: `"OK"` or `"ERR:<message>"`

---

### Fan Actions

**Fan setup mode lock (`HW_ENABLE_FAN_SETUP`):** `fan/add`, `fan/update`, `fan/remove` and `fan/type` (and any path below them) answer `409` `{"ok":false,"error":"fan_setup_required"}` in normal mode; fans are added, changed and removed in the fan setup mode (`fan/setup`), the manufacturer is chosen with it. The sections below describe these endpoints in firmware without the mode. `fan/control`, `fan/step`, `fanmode/*`, `fan/discovery/*`, `fan/reset` and `factory_reset` stay. `GET fan/info` is gone.

#### Add Fan
```
POST /api/v1/action/fan/add?token=<fan-token>
```
Add a fan to configuration. The fan will be automatically discovered and connected.

**Parameters**:
- `token` (required): 32-character hexadecimal fan token

**Response**: `"OK"` or `"ERR:<message>"`

**Status Codes**:
- `200 OK`: Fan added successfully
- `400 Bad Request`: Invalid token format (must be 32 hex characters)
- `409 Conflict`: Maximum number of fans reached (4)
- `503 Service Unavailable`: System not ready

**Initial State**: Newly added fans start in **ERROR** state until discovery and handshake complete. The WebSocket `FANS_SNAPSHOT` will show `connected=0` until the fan is successfully connected.

##### Adding a fan from the Token Extractor (or any external tool)

Homewind has **no** dedicated Token-App protocol, deep link, or auto-pairing. The supported “one button → fan on Homewind” path is this same HTTP action.

Firmware with the fan setup mode (`system/info` shows `fan_setup=1`) answers `fan/add` with `409 fan_setup_required`. A tool should then tell the user to open Fan Setup in the WebUI (Setup Fans) and enter the copied token there by hand.

Typical user flows:

1. **Manual (documented for end users):** copy the 32-character token from the [Homewind Token Extractor](https://github.com/mLihs/homewind-tokenextractor) into the manual entry of Fan Setup (before the mode: the WebUI **Fans** section).
2. **Direct push (for Token-App / integrator concepts):** the app POSTs the token to a Homewind on the LAN.

What the Token App (or curl) must do:

1. Resolve the device: IP address, or mDNS `homewind-<last 8 hex of device_id>.local` (HTTP service on port 80; in 2.5.0 and earlier the 8 hex were the first MAC bytes and could collide between devices).
2. Call:

```bash
curl -X POST "http://homewind-XXXXXXXX.local/api/v1/action/fan/add?token=<32-hex>" \
  -H "X-Homewind: 1"
```

3. Treat `OK` as success; show `ERR:…` / HTTP status to the user (400 bad token, 409 full / maintenance, 503 not ready).
4. If several Homewinds are on the LAN, let the user pick the target before POSTing.

Homewind then discovers and connects the fan on its own. There is no second handshake with the Token App.

##### Dyson fans (`HW_ENABLE_FAN_DYSON`, release builds since 2.6.0)

With the Dyson driver built in, `fan/add` depends on the fan type (`fan_type` in `system/info`):

- `none`: `409` `fan_type_not_set` — set the type first (`fan/type`).
- `xiaomi`: as above (`token=`).
- `dyson`: `POST /api/v1/action/fan/add` with form fields `serial` (MQTT user, e.g. `K3G-EU-PNA4034A`, ≤ 23 chars of `A-Z a-z 0-9 -`), `ptype` (product type from the Dyson account, e.g. `438E`; the prefix in the mDNS name is not usable, ≤ 7 letters/digits), `cred` (local MQTT credential, 88-char Base64, ≤ 89 printable ASCII chars without spaces) and `ip` (IPv4, required).
  - Send them in the form body, not the URL. The credential contains `+` and `/`: URL-encode it (`+` → `%2B`), e.g. with `URLSearchParams` or `curl --data-urlencode`.
  - `200 OK` queued; `400` missing/invalid field; `409` `fan_exists` (serial already added; credential and IP unchanged), `no_free_slot` or maintenance; `503` `busy` (previous add not applied yet, retry).
  - The credential is stored only in NVS (`fans_dys`) and in the driver; snapshot, `system/info` and logs never show it.

```bash
curl -X POST http://homewind-XXXXXXXX.local/api/v1/action/fan/add -H "X-Homewind: 1" \
  --data-urlencode serial=K3G-EU-PNA4034A --data-urlencode ptype=438E \
  --data-urlencode "cred=$DYSON_CRED" --data-urlencode ip=192.168.178.171
```

For Dyson, `fan/remove` takes `id` = the last 8 characters of the serial (or `token` = the full serial).

`POST /api/v1/action/fan/update` (Dyson), `id` plus `ip=<IPv4>` and/or `cred=<credential>`: new IP and/or new local MQTT credential for a stored fan; serial and product type stay. Send `cred` in the form body, like in `fan/add`. Saved in `fans_dys`, the fan reconnects at once; a new credential also clears a rejected login. `200 OK` queued; `400` missing `id`, neither `ip` nor `cred`, invalid `ip` or `cred` (`Invalid cred`: over 89 characters, spaces or non-ASCII); `404` unknown fan; `409` maintenance; `503` `busy` (queue full, retry). Homewind also finds a moved Dyson on its own (router DNS within the station's subnet, then mDNS) once the retries on the stored IP are exhausted; this is the manual fallback.

#### Set Fan Type (`HW_ENABLE_FAN_DYSON`)
```
POST /api/v1/action/fan/type?type=<xiaomi|dyson>
```
Only while the type is `none` (fresh device or after Fan Reset). Stores NVS `fan_type` and reboots; the driver starts with the next boot.

**Response**: `202` `{"ok":true,"job":"restart"}`; `409` `{"ok":false,"error":"fan_type_already_set"}`; `400` unknown type; `503` fan controller not started yet.

#### Fan Reset (`HW_ENABLE_FAN_DYSON`)
```
POST /api/v1/action/fan/reset
```
Deletes all fans and the fan type; HR settings, fan mode, sensors and WiFi stay. Enters maintenance (reason `fan_reset`); after fans and BLE are stopped (Dyson sessions get an MQTT DISCONNECT) the loop erases `fans_data`, `fans_dys`, `fan_names` and then `fan_type`, then reboots with type `none`. Optional form body `type` = `xiaomi` or `dyson` stores that type instead of erasing `fan_type` (the WebUI no longer sends it); any other value gives `400` `bad_type`. A reset already admitted keeps its type. If stopping fails, nothing is erased and `maintenance/status` shows `restart_required`; if an erase fails, the device does not reboot and also shows `restart_required`. Fans are not switched off by the reset itself; the WebUI turns them off before calling it.

**Response**: `202` `{"ok":true,"job":"fan_reset"}` (also when already admitted); `409` `{"ok":false,"error":"maintenance_active"}` if another maintenance runs or a Ride Control restart is pending.

---

#### Fan Setup Mode (`HW_ENABLE_FAN_SETUP`)
```
POST /api/v1/action/fan/setup
```
Switches the fans off and restarts (~1.5 s later) into the fan setup mode: WiFi and the web server only; no BLE, fans, HR adapter, trainer mirror, OTA or WebSocket. `system/info` shows `fan_setup=1` in normal mode and `mode=fan_setup` in the mode. The mode stores every slot change as soon as it is ready (see the draft below) and ends with a restart into normal mode: `POST /setup/done`, 10 min without an accepted step (opening the session, a draft change or a submitted cloud command; the status poll of an open page and refused requests do not count), running cloud login or connection check, or no station after 60 s, or at once when wifiMangerLite opens its access point (after its failed connection attempts, about 20–30 s). A crash or power cycle also boots normally. After a software restart out of the mode, normal mode reports once per boot how it ended: `fan_setup_result=saved` (at least one change written), `unchanged` (Done without changes), `failed` (a write error; the mode stores nothing more after it, and the slot may hold the old fan, or the new fan without name) or `ended` (timeout, lost station, access point or a crash in the mode, nothing written). The setup page leaves a flag in `sessionStorage` on Done, so only that tab shows "Fans Not Saved" after the reload when a write failed. That first boot (also after a crash in the mode) zeroes the free PSRAM and internal RAM once before any other task starts, since a restart keeps both; its minimum free heap since boot therefore reads near 0. The Touch display shows "Fan Setup" with a QR code of `http://<IP>` and the IP instead of the main screen and stays on.

Form body `type` = `xiaomi` or `dyson`: required while `fan_type` is not set; the choice stays in RTC RAM for the mode and is not stored. With `fan_type` set, `type` may be left out and must match when given.

What the setup page opens first: `open=add` the add flow, `fan=<slot 0–3>` that slot (any other value opens the overview). Kept in RTC RAM with the token.

**Response**: `202` `{"ok":true,"job":"fan_setup","token":"<32 hex>"}`; `400` with `error` `bad_type` (unknown value), `type_required` or `type_mismatch`; `409` with `error` `maintenance_active` (maintenance or a setup start already running), `update_running` or `app_connected` (an app on the trainer mirror); `403` `host_not_allowed` when the request did not come via the device IP or its hostname (the mode would refuse that host).

In the mode (all requests only via the device IP or its hostname, otherwise `403`):
- `POST /setup/session` (`X-Homewind`, form body `token=`): trades the token for the cookie `hw_setup` (`HttpOnly; SameSite=Strict`), once; else `403` `session_rejected`.
- `GET /` serves the setup page (gzip; `app.css` of the WebUI and its own script). It opens what `/setup/state` reports in `open`.
- `GET /setup/state` (cookie): `{"ok":true,"idle_left_s":…,"save_failed":…,"heap":…,"heap_min":…,"block":…,"psram":…,"login":{…},"draft":{…}}`; without the cookie `403` `no_session`. `login` before the first station connect: `{"ready":false,"time_ok":…}`; then `ready`, `busy`, `seq` (counts submitted cloud commands), `task`, `msg`, `error`, `time_ok` (SNTP), `selftest` (`PASS` or `FAIL: …`), `stack_free` (least free task stack in bytes), during a Xiaomi QR login `qr` (URL of Xiaomi's QR image), `login_url`, `qr_left_s`, then `dyson_code_sent`, `dyson_wait_s`, `xiaomi_logged_in`, `dyson` (`i`, `name`, `model`, `serial`, `mqtt_type`, `support` = `ok`, `experimental`, `unsupported`, `no_mqtt` or `decrypt_failed`, `cred_len`), `xiaomi` (`i`, `did`, `name`, `model`, `ip`, `server`, `online`) and `xiaomi_full`. Credentials and tokens stay on the device; the state shows only their length. `save_failed` is `true` after a failed NVS write.
  `draft` (`{"ready":false}` until the mode has read the stored fans): `type` (`xiaomi`, `dyson` or `none`), `slots` (4 entries: `status` = `stored`, `new`, `replaced`, `updated`, `removed` or `free`, compared with what NVS holds; for a fan `enabled`, `name`, `model`, `id` (Xiaomi did from the cloud or Dyson serial), `product`, `ip` (empty when unknown), `secret_len`, `check` for a new or changed connection; `was` with the stored fan for every change), `changed`, `free`, `in_slot` (per item of the current fan list: slot that holds it, or `-1`).
  `open` (once per mode, from `fan/setup`): `"add"` or a slot number.
- Draft (cookie and `X-Homewind`, form body): `POST /setup/draft/add` (`i` and `id` = did or serial of a list item, `slot` 0–3, or `-1` / left out for the first free one; a fan already in the draft is updated in its slot, a removed one gets its old slot back; the same fan keeps its on/off state and, without a new IP, its IP), `POST /setup/draft/remove` (`slot`), `POST /setup/draft/undo` (`slot`: back to the stored fan), `POST /setup/draft/accept` (`slot`; stores a fan whose check ended `unreachable` or `no_ip` anyway; else `400` `bad_input`), `POST /setup/draft/manual` (`slot` 0–3, `-1` or left out; Xiaomi `secret` = 32 hex token, `ip`, optional `model`; Dyson `serial`, `product`, `secret` = credential, optional `ip`; an empty `secret` keeps the slot's one for the same fan). A Dyson whose IP changes needs its `secret` again (`400` `secret_required`): the connection check sends it in plain text over MQTT, so a kept credential only goes to the stored address. **Response**: `200` `{"ok":true}`; `400` `bad_input`, `unsupported` or `secret_required`; `409` `list_changed`, `full`, `in_other_slot` or `ending` (Done was accepted, the draft no longer changes); `503` `not_ready`.
- Storing: the loop writes a changed slot to NVS as soon as it is ready, while no cloud login and no check runs: a removed slot at once, a new or changed one when its check is `ok` (or none was needed), or after `accept`. A slot whose stored fan is still held by another slot that is not ready waits, so a fan is never stored twice. One write stores the ready slots and keeps the others as stored: `fan_type` if it is not set yet, then `fans_data` (Xiaomi; keeps the post-connect speed and handshake TTL) or `fans_dys` (Dyson; keeps the post-connect speed), then `fan_names` (per slot the fan's key = Xiaomi fan id or Dyson serial, the Xiaomi did and the name from the cloud, else the model; an entry whose key does not match its slot is ignored). A power cut in between leaves the old fans, or the new fans without names. After a write error the mode stores nothing more and reports `save_failed`. A Dyson stored without IP (the cloud has none) is looked up via mDNS and DNS right after the next start. In normal mode a valid `fan_type` removes a leftover blob of the other manufacturer at boot; Fan Reset also erases `fan_names`.
- Connection check: every slot whose IP, key or (Dyson) serial or product type differs from the stored fan is connected once in the mode, one slot at a time, while no cloud login runs. The loop starts the manufacturer's driver for this one fan only and stops it again; the fan is not switched. Dyson: a slot without IP is first looked up via router DNS and mDNS (the IP found goes into the draft), then MQTT CONNECT. Xiaomi: hello, then the encrypted `miIO.info`; an answered hello without a valid answer counts as a rejected token after one retry. `check` in the slot: `pending`, `running`, `ok`, `rejected` (key refused), `unreachable` or `no_ip` (Dyson not found). A changed slot is checked again.
- Cloud logins (cookie and `X-Homewind`, form body; one at a time in a background task, the result appears in `state`): `POST /setup/dyson/code` (`email`, `country`, `culture`; one code mail per 60 s, 30 min lock after a `429` from Dyson), `POST /setup/dyson/verify` (`code`, `password`), `POST /setup/xiaomi/start` (`region` = `auto` or a Xiaomi server such as `de`; QR login), `POST /setup/xiaomi/region` (`region`; another region with the same login), `POST /setup/login/cancel` (stops after the running cloud request). **Response**: `202` `{"ok":true}`; `400` `bad_input`; `409` `busy` or `checking` (a connection check runs); `429` `wait` with `wait_s`; `503` `not_ready` (no time or login task yet).
- `POST /setup/done` (`X-Homewind`, no cookie needed): `202`, restart into normal mode. A check that is pending or running is dropped; changes that are ready are stored first. Every end of the mode waits up to 20 s for a running cloud request, then wipes all login secrets, stores what is ready and restarts.
- `GET /api/v1/system/info` as above; every other `/api/` path answers `503` `{"ok":false,"error":"fan_setup"}`.

---

#### Control Fan
```
POST /api/v1/action/fan/control?slot=<0-3>&active=<true|false>
```
Enable/disable fan control (participation in HR-driven speed control).

**Parameters**:
- `slot` (required): Fan slot 0–3, as in `FANS_SNAPSHOT`. `token` and `id` are no longer accepted (`400`), so no token reaches a browser.
- `active` (required): Control state (`true` or `false`), or `controlState` = `ACTIVE` / `INACTIVE`

**Response**: `"OK"` or `"ERR:<message>"`

**Status Codes**:
- `200 OK`: Fan control state changed successfully
- `400 Bad Request`: Missing or invalid parameters
- `404 Not Found`: No fan in this slot
- `500 Server Error`: Failed to set fan control state (fan not yet discovered/connected)
- `503 Service Unavailable`: System not ready

**Throttling**: Rapid toggle requests (< 500ms apart) are rejected to prevent fan damage.

**Note**: If a fan is configured but not yet discovered/connected, the control state is saved to NVS and will be applied when the fan connects.

---

#### Update Fan Token
```
POST /api/v1/action/fan/update?old_token=<old-token>&new_token=<new-token>
```
Update a fan's token (e.g., after token regeneration).

**Parameters**:
- `old_token` (required): Current 32-character hexadecimal fan token
- `new_token` (required): New 32-character hexadecimal fan token

**Response**: `"OK"` or `"ERR:<message>"`

**Status Codes**:
- `200 OK`: Token updated successfully
- `400 Bad Request`: Invalid token format
- `404 Not Found`: Fan with old token not found
- `503 Service Unavailable`: System not ready

---

#### Start Fan Discovery
```
POST /api/v1/action/fan/discovery/start
```
Start fan discovery.

**Response**: `"OK"` or `"ERR:<message>"`

---

#### Stop Fan Discovery
```
POST /api/v1/action/fan/discovery/stop
```
Stop fan discovery.

**Response**: `"OK"` or `"ERR:<message>"`

---

#### Remove Fan
```
POST /api/v1/action/fan/remove?token=<fan-token>
```
Remove a fan from configuration.

**Parameters**:
- `token` (required): Fan token

**Response**: `"OK"` or `"ERR:<message>"`

---

### Fan Mode Actions (`HW_ENABLE_FAN_POWER_MODE`, on in release builds)

Only in firmware built with `HW_ENABLE_FAN_POWER_MODE=1` (`tools/build.sh --fan-power`); concept `docs/FAN_POWER_HR_CONCEPT.md` §4–5. Routes under `action/fan/` stay reserved for fan devices.

#### Set Fan Mode
```
POST /api/v1/action/fanmode/set?mode=<pure|smart|hybrid>&ftp=<watts>&cooldown=<-2..2>
```
Set the fan control mode, the FTP used by Hybrid and the cool-down of Smart and Hybrid. All parameters are optional (at least one is required) and are applied together. The handler only queues the change; the main loop applies it and writes the NVS entry `fan_mode`. Values are read back through the `FAN_CONTROL` WebSocket frame.

**Parameters**:
- `mode` (optional): `pure` (default, heart rate as in 1.7.1), `smart`, or `hybrid` (case-insensitive)
- `ftp` (optional): FTP in watts, clamped to 100–500 (default 200)
- `cooldown` (optional): integer −2..2 (default 0); how fast the fans get quieter after an effort: −2 = 30 % of full scale per minute (shorter) … 0 = 20 % … +2 = 10 % (longer); the WebUI shows −2 … +2 as XS, S, M, L, XL

**Response**: `200` `{"ok":true}`

**Status Codes**:
- `200 OK`: Change queued
- `400 Bad Request`: Invalid `mode`, `ftp` or `cooldown`, or none given
- `409 Conflict`: `mode=hybrid` without its preconditions, body `{"ok":false,"error":"no_hr_sensor"}`, `"no_power_source"` or `"hr_span_too_small"` (max HR − min HR < 30 bpm); or `{"ok":false,"error":"maintenance_active"}`
- `503 Service Unavailable`: System not ready or settings not available

**Note**: The sensors only need to be configured, not connected. If a precondition is lost later, the stored mode stays Hybrid and the fans run as Smart until it is back (`FAN_CONTROL` `effective`/`reason`). With the trainer mirror (every release build since 2.0), the trainer is a power source too (`no_power_source` only without a power meter and without a trainer that is mirrored or enabled); the fans use its power while no power meter is connected (D2).

---

### Trainer Actions (trainer firmware only)

Enabled in every release build from 2.0 (`HW_ENABLE_TRAINER_MIRROR=1` + `BBS_COMPILE_TRAINER` via `tools/build.sh`); design `docs/TRAINER_PROXY_DESIGN.md`, spec `docs/AGENT_TRAINER_MIRROR.md` Task 4. Setup and enable take effect after `system/restart`. Device rule: besides the heart-rate strap, at most two of cadence sensor, power meter and trainer (a released trainer still counts).

#### Trainer Setup
```
POST /api/v1/action/trainer/setup?generation=<gen>&index=<n>
POST /api/v1/action/trainer/setup?mac=<aa:bb:cc:dd:ee:ff>&name=<name>
```
Reads the trainer's GATT into the mirror table (a 5 s scan for its advertising, then a link). `generation` + `index` pick a record of the last `DISCOVERY_RESULTS` (WebUI); `name` (optional, ≤ 31 bytes, no `"`, `\` or control characters) is only shown. A sensor slot holding the trainer's MAC is removed. Result in `trainer/status` `setup` and the `TRAINER_STATUS` frame; OK enables the mirror for the next boot.

**Response**: `200` `"OK"` (queued). **Status Codes**: `400` invalid `mac`, `name`, `generation` or `index`; `409` `Besides the heart-rate strap, at most two devices`, `Discovery or trainer setup running`, `Discovery result no longer valid`, `Maintenance active`; `503` BLE not available.

#### Trainer Enable
```
POST /api/v1/action/trainer/enable?on=<true|false>
```
`on=false` releases the trainer (no mirror after the next restart, the stored table stays); `on=true` mirrors it again. **409** `No trainer set up` for `on=true` without a stored trainer; `Discovery or trainer setup running` while a setup runs (its result would overwrite the change).

#### Trainer Forget
```
POST /api/v1/action/trainer/forget
```
Erases the stored trainer and its table; the mirror stops after the next restart. **409** `Discovery or trainer setup running` while a setup runs.

#### Trainer Status
```
GET /api/v1/action/trainer/status
```
**Response** (`application/json`):
```
{"enabled":true,"mirror":true,"state":"ready","app_connected":false,"setup":"idle","name":"NEO 2T","mac":"aa:bb:cc:dd:ee:ff"}
```
- `enabled`: mirror after the next restart (NVS `trn_on`); `mirror`: this boot mirrors the trainer
- `state`: `off`, `waiting`, `connecting`, `discovering`, `ready`, `changed` (GATT changed: run the setup again), `setup`
- `setup`: last setup this boot: `ok`, `not_found`, `link_failed`, `too_large`, `empty`, `empty_service`, `no_cccd`, `missing_advertised`, `store_failed`, `running`, `busy`, `device_rule`, `idle`

---

### Firmware Actions

#### Search for Firmware
```
POST /api/v1/action/firmware/search
```
Check GitHub for latest firmware release.

**Response**: `"OK"` or `"ERR:<message>"`

**Note**: Results available via WebSocket `FIRMWARE_VERSION` frame or status endpoint.

---

#### Download Firmware
```
POST /api/v1/action/firmware/download
```
Download firmware from GitHub (async). Only accepted in `ready_to_update`.

Admission enters maintenance (reason `ota`): the main loop stops fans, the HR adapter and BLE (discovery, scans, sensors) before the worker starts the download (`state=quiescing`). If that does not finish within 15 s the download does not start and the state becomes `restart_required`.

**Response**: `202` `{"ok":true,"job":"ota","state":"quiescing"}`

**Status Codes**:
- `202 Accepted`: Download admitted (also when it was already admitted)
- `409 Conflict`: `{"ok":false,"error":"not_ready_to_update"}` or `{"ok":false,"error":"maintenance_active"}` (other maintenance running, or a Ride Control restart pending)
- `500`: `{"ok":false,"error":"restart_required"}` – admitted, but the download job could not be queued; maintenance has already started, restart the device
- `503 Service Unavailable`: System not ready or OTA not available

**Progress**: Reported via WebSocket `FIRMWARE_PROGRESS` frame and the status endpoint.

---

#### Install Firmware
```
POST /api/v1/action/firmware/install
```
Install downloaded firmware and reboot.

**Response**: `"OK"` (installation started) or `"ERR:<message>"`

**Note**: Enters maintenance mode and reboots after installation.

---

#### Abort Firmware Update
```
POST /api/v1/action/firmware/abort
```
Abort current firmware update operation.

**Response**: `"OK"` or `"ERR:<message>"`

**Note (1.6.0)**: After a download was admitted, abort never returns to `idle`: during `quiescing` the download is cancelled, during `downloading` the transfer is stopped; both end in `restart_required`. Repeated aborts return `OK`.

---

#### Firmware Status
```
GET /api/v1/action/firmware/status
```
Get current firmware update state.

**Response**: `text/plain` with key=value pairs:
```
state=<state>
progress=<0-100>
error=<error-message>          (if error occurred)
remote_version=<version>       (if available, max 32 chars)
truncated=1                    (if response was truncated)
```

**States**: `idle`, `searching`, `ready_to_update`, `quiescing`, `downloading`, `installing`, `aborted`, `error`, `restart_required`, `unavailable`, `disabled`

- `quiescing` (1.6.0): download admitted, sensors and fans are being stopped.
- `restart_required` (1.6.0): maintenance ended without a download (abort, timeout or error). Sensors and fans stay stopped; restart the device (`system/restart`).

**Note**: 
- Release notes are delivered via WebSocket `FIRMWARE_SEARCH_RESULT` frame (not in HTTP response)
- Response uses fixed-size buffer (512 bytes) for deterministic memory usage
- Version strings are truncated to max 32 characters

---

### Telemetry Actions

#### Refresh Telemetry Snapshots
```
POST /api/v1/action/telemetry/refresh
POST /api/v1/action/telemetry/refresh?client_id=<ws-client-id>
```

Triggers an immediate refresh of key WebUI snapshots via WebSocket.

**Parameters**:
- `client_id` (optional): WebSocket client id (sent by server via WS control frame `CLIENT_ID (0x0C)`).
  - If provided, heavy snapshots (`SENSORS_SNAPSHOT`, `FANS_SNAPSHOT`) and `BIKE_METRICS` are sent **unicast** to that client. The handler only records the request; the main loop sends the frames.
  - This avoids broadcast bursts under WS=2 and reduces cold-load heap spikes.

**Response**: `"OK"` or `"ERR:<message>"`

**Notes**:
- Small frames (SYSTEM_STATUS, FIRMWARE_VERSION, HEART_RATE_SETTINGS) are always allowed; without `client_id`, BIKE_METRICS is broadcast too.
- Without `client_id`, heavy snapshots are only broadcast when <=1 WS client is connected.

---

### System Actions

#### System Info
```
GET /api/v1/system/info
```
Get system information.

**Response**: `text/plain` with key=value pairs:
```
name=<firmware-name>
version=<version>              (max 32 chars)
build_id=<build-id>            (max 8 chars)
uptime_ms=<milliseconds>
free_heap=<bytes>
largest_free_block=<bytes>
ready=<0|1>
device_id=<12-hex MAC>         (full eFuse MAC, lowercase)
hostname=homewind-<8 hex>      (last 8 hex of device_id; same as DHCP / mDNS name)
fan_type=<none|xiaomi|dyson|unknown>   (HW_ENABLE_FAN_DYSON builds only; unknown = fan controller not started yet)
fan_setup=1                    (HW_ENABLE_FAN_SETUP builds, normal mode: fans are added in the fan setup mode)
fan_setup_result=<saved|unchanged|failed|ended>   (once per boot after leaving the fan setup mode)
mode=fan_setup                 (in the fan setup mode, instead of fan_setup=1)
board=<V1|V1.1>                (Touch only)
te_pulses=<n>                  (Touch only)
rc_d_input=<n>                 (test build --rc-cmd only, see Ride Control test entry)
rc_d_age=<n>
rc_d_burst=<n>
rc_d_queue=<n>
rc_stack_min=<bytes>
rc_gap_ms=<ms>
rc_d_stop=<n>
rc_d_notsent=<n>
rc_save_fail=0|1
rc_restart=0|1
rc_k_ok=<n>
rc_k_drop=<length>,<magic>,<version>,<type>,<token>,<source>
rc_k_dup=<n>
rc_k_sess=<n>
rc_k_delay_ms=<ms>
truncated=1                    (if response was truncated)
```

**Note**: Response uses fixed-size buffer (512 bytes; 768 in `--rc-cmd` test builds) for deterministic memory usage. `device_id` and `hostname` since 2.2. `fan_type` lets an app (e.g. the Token Extractor) check before `fan/add`: Xiaomi token only with `xiaomi`, Dyson fields only with `dyson`, `none` = type must be chosen first; retry while `unknown`. No `fan_type` line = firmware without the Dyson driver (all releases up to 2.5.0): Xiaomi only.

---

#### Status snapshot
```
GET /api/v1/state
```
HTTP status for Karoo and other clients that should not take a WebSocket slot (since 2.3).

**Response**: `text/plain` key=value (768-byte buffer). Field order:
```
v=1
mode=pure|smart|hybrid
effective=pure|smart|hybrid
fan_pct=<0-100>
fans=<s0>,<s1>,<s2>,<s3>     # 0 empty, 1 on, 2 off, 3 error
hr=<bpm>
hr_min=<bpm>
hr_max=<bpm>
ftp=<watts>
limit=none|min|max
hr_sensor=1|0|-
pwr_sensor=1|0|-
csc_sensor=1|0|-
power=<W>,<valid>,<from_trainer>
cadence=<rpm>,<valid>,<from_power_meter>
speed=<0.1 km/h>,<valid>     # since 2.5: trainer wheel speed, e.g. 325,1 = 32.5 km/h
trainer=<state>,<mirror>     # TrainerState 0..6, mirror 0|1
apps=<central count>
rc=off|nowifi|waiting|app|lost        # Virtual Ride Control (HW_ENABLE_RIDE_CONTROL)
rc_proto=obc|zwift
rc_input=touch|karoo
rc_comp=0|1
rc_sess=0|1
rc_app=<name>
hr_name=...
pwr_name=...
csc_name=...
trainer_name=...
```
`rc*` (Virtual Ride Control; older firmware has none of these keys):
- `rc`: "Shifting and steering": `off` (feature switch off), `nowifi` (no Wi-Fi), `waiting` (waiting for an app), `app` (an app is connected), `lost` (app lost).
- `rc_proto`: protocol running now, `obc` (MyWhoosh) or `zwift`. A stored change applies after a reboot.
- `rc_input`: selected input, `touch` or `karoo` (Basic: always `karoo`).
- `rc_comp`: "Companion: connected" (`1`) / "not connected" (`0`): a valid companion packet within the last 3 s. Always `0` with `rc_input=touch` (no receiver).
- `rc_sess`: `1` if a companion session exists and the caller's IP is the session's IP; every other client sees `0`.
- `rc_app`: name of the connected app, empty unless `rc=app`. The name comes from the network: printable ASCII only (other bytes `?`, `=` and `,` become `_`), leading and trailing spaces dropped, at most 32 bytes. Last of the `rc*` keys, before the `*_name` block; the value runs to the end of the line.

`*_sensor`: `1` connected, `0` disconnected, `-` not configured. Names are last (value to EOL). `effective` is the running mode (Hybrid without power/span becomes Smart). `limit`: plus lowers the range, minus raises it; `min`/`max` when a ±5 bpm step would cross 50/200.

`speed` (since 2.5): the mirrored trainer's wheel revolutions from Cycling Power Measurement `0x2A63`, times a fixed 2096 mm (700x23c), like the Wahoo app. It depends on the gear and is not the Zwift speed (Zwift computes its own from power). `valid` is `1` once the trainer has sent wheel data on the current link and `0` again when the link drops (like the trainer's `power`); the value is `0` after 3 s without a new wheel event. `0,0` without a trainer mirror or wheel data. Older firmware has no `speed` line; clients ignore unknown keys and extra fields.

---

#### Ride Control settings
```
POST /api/v1/action/ridecontrol/settings?enable=0|1
POST /api/v1/action/ridecontrol/settings?input=touch|karoo
POST /api/v1/action/ridecontrol/settings?gyro=0|1
POST /api/v1/action/ridecontrol/settings?gyro_rotation=0|180
POST /api/v1/action/ridecontrol/settings?dead_zone=3|6|9|12
POST /api/v1/action/ridecontrol/settings?protocol=obc|zwift
POST /api/v1/action/ridecontrol/settings?zwift_reset=1
```
In release builds (`HW_ENABLE_RIDE_CONTROL`), header `X-Homewind: 1` required. Exactly one parameter in total (query or form); a second parameter, an unknown name or a repeated name is `400`. Not allowed during maintenance (`503`, like every non-whitelisted action).

- `enable` and `input` apply at once and are saved. On the Basic the input is always the Karoo: `input` answers `409` `ERR:input_fixed`.
- `gyro` (Touch only; the Basic answers `400` `ERR:bad_input`): gyro steering switch, applies at once and is saved (NVS key `ride_gyro` next to the `ride_ctl` blob; missing = off). Gyro steering runs only with the feature on, input `touch` and this switch on: the owner task then switches the IMU's steering on (display in the `gyro_rotation` orientation, auto-rotation locked) and feeds the bar angle through the same angle-to-steer mapping as the Karoo's angle (start `dead_zone`, default 3°; release 1° below it; full 8° above it). During the warm-up (1.5 s, starting when no finger is on the screen) and without IMU samples for 500 ms there is no angle: a held steer is released once and nothing else is sent; while a finger is on the screen the last angle is held and keeps steering. Gyro steering going off (switch, input, feature) releases everything (`releaseAll()`). On the Touch's control page a long press on the steer bar toggles the switch too. State: the `gyro` byte of the `RIDE_CONTROL` WebSocket frame.
- `gyro_rotation` (Touch only; the Basic answers `400` `ERR:bad_input`): display orientation while gyro steering runs, `0` normal (default), `180` turned by 180°; saved in NVS key `ride_rot` (uint8 0|1, missing = normal). When gyro steering goes on, the IMU task turns the display to it; a change while gyro steering runs applies at once (within 20 ms). Auto-rotation stays locked while gyro steering runs and starts again from the orientation shown when it goes off. State: the `gyro_rotation` byte of the `RIDE_CONTROL` frame.
- `dead_zone` (both boards): bar angle in degrees where steering starts, `3`, `6`, `9` or `12` (also `3.0` etc.; anything else is `400` `ERR:bad_input`), default `3`. An active steer ends 1° below it (start 3, release 2); full steer is 8° above it (11°, 14°, 17°, 20°). One setting for both inputs, the Karoo and the Touch gyro (the same mapping; the owner task tells the Touch's gyro logic whether a steer is held: its safety recentre runs while one is, its slow recentre while none is and the bar is still for 3 s, at any angle below the start angle). Applies at once: the owner task's next pass sets it and releases a held steer once; the next angle steers with the new value. Saved in NVS key `ride_dz` (uint8, 0.1°, outside the `ride_ctl` blob, which stays version 1); missing or any other value = 3. State: the `dead_zone` byte of the `RIDE_CONTROL` frame.
- `protocol` and `zwift_reset` (new serial base) are saved, then the device restarts by itself; the answer `200` comes before the restart. A `protocol` equal to the running one answers `200` without a restart while no protocol change or Zwift reset waits for its restart; the refusals below still apply.
- They work with the feature off. The refusals `409` `ERR:restart_pending` and `ERR:maintenance_active` follow the rules given for the test entry below. State: the `rc*` keys of `GET /api/v1/state` and the `RIDE_CONTROL` WebSocket frame.

| Answer | Meaning |
|--------|---------|
| `200` `OK` | done |
| `400` `ERR:bad_input` | no or several parameters, unknown or repeated name, bad value |
| `409` `ERR:input_fixed` | `input` on the Basic |
| `409` `ERR:maintenance_active` | maintenance admission is closed |
| `409` `ERR:restart_pending` | a restart has been requested |
| `503` `ERR:not_started` | the module is not started |
| `503` `System not ready` | system not ready |

#### Ride Control companion session (Karoo)
```
POST /api/v1/action/ridecontrol/session
```
In release builds (`HW_ENABLE_RIDE_CONTROL`), header `X-Homewind: 1` required, no parameters. Starts the Karoo companion session for the caller and replaces any other; the Karoo then sends its UDP packets to port 47112. Channel, packet and session rules: `docs/RIDE_CONTROL_COMPANION.md`.

- The token is random (never 0) and bound to the caller's IPv4 address; packets from another address are dropped. A new session, from any address, resets the steer seq, the event ids and the 3 s liveness.
- The session ends when the feature is switched off, the input changes, maintenance is admitted or a restart is requested, at once when a protocol change or Zwift reset is accepted (`rc_restart=1`, also before it is saved), and with every reboot. Shifts and turns of an ended or replaced session that are still queued are dropped (`rc_d_stop` in `--rc-cmd` builds).
- The UDP socket is open only while the feature is on, the input is the Karoo and Wi-Fi is up.
- Not behind the maintenance gate: during maintenance it answers `409` itself.

| Answer | Meaning |
|--------|---------|
| `200` `token=<8 lowercase hex>\nport=47112\n` | session started |
| `403` | header `X-Homewind` missing |
| `409` `ERR:ridecontrol_off` | feature switch off |
| `409` `ERR:input_touch` | input is the Touch |
| `409` `ERR:maintenance_active` | maintenance admission is closed, or the fan setup mode is about to start |
| `409` `ERR:restart_pending` | a restart has been requested, or a protocol change or Zwift reset waits for its restart (`rc_restart=1`) |
| `409` `ERR:ipv4_only` | the caller's address is not IPv4 (no session without one) |
| `429` `ERR:wait` | less than 2 s since the last accepted call; `Retry-After` header in seconds |
| `503` `ERR:not_started` | the module is not started |
| `503` `System not ready` | system not ready |

#### Ride Control test entry (test build only)
```
POST /api/v1/action/ridecontrol/cmd?shift=up|down
POST /api/v1/action/ridecontrol/cmd?turn=left|right
POST /api/v1/action/ridecontrol/cmd?steer=left|right|none
POST /api/v1/action/ridecontrol/cmd?enable=0|1
POST /api/v1/action/ridecontrol/cmd?input=touch|karoo
POST /api/v1/action/ridecontrol/cmd?gyro=0|1
POST /api/v1/action/ridecontrol/cmd?gyro_rotation=0|180
POST /api/v1/action/ridecontrol/cmd?dead_zone=3|6|9|12
POST /api/v1/action/ridecontrol/cmd?protocol=obc|zwift
POST /api/v1/action/ridecontrol/cmd?zwift_reset=1
```
Only in builds made with `tools/build.sh --rc-cmd` (`HW_DEBUG_RIDE_CONTROL_CMD=1`); release builds have no such route. Exactly one parameter in total (query or form), header `X-Homewind: 1`; a second parameter, an unknown name or a repeated name is `400`.

- `shift`, `turn`, `steer`: a command, posted as its own source, which the input filter never drops. `steer=left|right` is full strength and is held until `steer=none`. They need the feature switch on.
- `enable`, `input`, `gyro`, `gyro_rotation`, `dead_zone`, `protocol`, `zwift_reset`: the same settings, with the same answers, as `ridecontrol/settings` above (which release builds have too).
- The Touch build also logs the gyro angle at 10 Hz: `[Steer] <uptime ms> <angle 0.1°, right +> off|warmup|ok|held <yaw rate before bias 0.1°/s> <gyro x y z 0.1°/s> <low-passed accelerometer x y z 0.001 g>` (the last six in the sensor's axes).

Settings answer `409` `ERR:restart_pending` only once a restart is actually requested through the maintenance module: Ride Control's own, after `protocol` or `zwift_reset` is saved, or another one such as `system/restart` or the restart after the AP phase. `rc_restart=1` alone does not refuse settings. Only Ride Control's own restart waits until every change accepted before is saved; any other restart (e.g. `system/restart`, the restart after the AP phase, the Wi-Fi manager) can lose a change not yet saved, as can any restart while a failed write waits for its retry (5 s).

The same builds add the module's counters and save state to `system/info`: drops `rc_d_input` (not the selected input), `rc_d_age` (Karoo command too old), `rc_d_burst` (4 taps pending, or refused), `rc_d_queue` (queue full), `rc_d_stop` (no target running, or a Karoo shift or turn of an ended session), `rc_d_notsent` (shift or turn with no app, or a shift the library did not send; not the shifts an input change or a stop drops); `rc_stack_min` (owner task stack high-water mark), `rc_gap_ms` (longest gap between two library loops), `rc_save_fail`, `rc_restart` (a protocol change or Zwift reset waits for its restart, saved or not yet saved; maintenance may own the restart). Companion channel (since boot): `rc_k_ok` (valid packets), `rc_k_drop` (dropped packets by reason: length, magic, version, type, token, source address), `rc_k_dup` (event id received again within 2 s, a new event id while all 16 ids of the last 2 s are kept, or a steer seq not newer than the last), `rc_k_sess` (sessions started), `rc_k_delay_ms` (longest time from receiving a shift or turn until the owner task took it and called the library).

| Answer | Meaning |
|--------|---------|
| `200` `OK` | done or posted |
| `400` `ERR:bad_input` | no or several parameters, unknown or repeated name, bad value |
| `409` `ERR:ridecontrol_off` | command while the feature switch is off |
| `409` `ERR:input_fixed` | `input` on the Basic |
| `409` `ERR:maintenance_active` | a setting was refused because maintenance admission is closed |
| `409` `ERR:restart_pending` | a setting was refused because a restart has been requested |
| `503` `ERR:queue_full` | command queue full |
| `503` `ERR:not_started` | a setting was refused because the module is not started |
| `503` `System not ready` | system not ready |
| `503` (maintenance answer) | the route is behind the maintenance gate; while maintenance runs it answers as every action endpoint |

#### Fan step (HR range shift)
```
POST /api/v1/action/fan/step?dir=up|down
```
Same path as Touch plus/minus (since 2.3). `up` = more wind (range −5 bpm), `down` = less wind (+5 bpm). Header `X-Homewind: 1` required.

**Response**: `200` `min=<bpm>\nmax=<bpm>`; `409` `ERR:limit_min` / `ERR:limit_max` when the step would cross 50/200.

#### Fan mode cycle
```
POST /api/v1/action/fanmode/cycle
```
Pure → Smart → Hybrid → Pure; skips Hybrid when not allowed (same as Touch long-press). Header `X-Homewind: 1`.

**Response**: `200` `mode=pure|smart|hybrid`.

---

#### Device Restart
```
POST /api/v1/action/system/restart
```
Reboot the device. No parameters. Settings are preserved. Also allowed during maintenance (it is the way out of maintenance).

**Response**: `202` `{"ok":true,"job":"restart"}`

**Note**: The main loop restarts the device about 250 ms after the response; after an accepted WiFi reset it waits for that reset (at most 6 s).

---

#### WiFi Reset
```
POST /api/v1/action/system/wifi_reset
```
Clear WiFi credentials (NVS) and reboot. Other settings (sensors, fans, etc.) are preserved. Available only when using the WML WiFi backend (Production mode).

**Implementation**: The handler queues the reset; the main loop calls `WiFiManagerLite::factoryReset(clearCallback, true)`, which clears the credentials and schedules the restart. The reset ends mDNS, so with Virtual Ride Control (`HW_ENABLE_RIDE_CONTROL`) the loop first tells Ride Control that mDNS goes down and calls it only once Ride Control has withdrawn its mDNS services (normally within one 5 ms pass; after 5 s it logs an error and resets anyway). An accepted reset claims the restart (as a Ride Control restart does): from then on every maintenance admission answers `409 maintenance_active`, and a restart requested meanwhile (`system/restart`, Ride Control) waits until the reset has run, at most 6 s. The setup page's `/wml/reset` and `/wml/factoryreset` do not wait (see `08_OPEN_TOPICS.md`).

**Response**: `202` `{"ok":true,"job":"wifi_reset","rebooting":true}`

**Status Codes**:
- `202 Accepted`: Reset queued
- `409 Conflict`: Maintenance active, or a restart already requested (`maintenance_active`)
- `503 Service Unavailable`: System not ready, or WiFi reset not available (e.g. fixed WiFi backend)

**Note**: Device restarts shortly after. On boot, WiFi setup portal (AP) is shown until new credentials are configured.

**BOOT key:** holding GPIO0 for 10 s while Homewind runs queues the same reset (`App.cpp`, `pollWifiResetButton()`). A press counts only after the key was released once since boot; while maintenance is active or a restart is requested it is ignored. Feedback: Touch dims the UI by 80 % after 1 s and grows a pink area from the bottom, 10 % per second (`DisplayManager::setResetProgress()`, LVGL top layer), kept full until the restart; Basic blinks the XIAO user LED (GPIO21) faster and faster, 400 ms down to 40 ms, and keeps it lit at 10 s. Touch with Virtual Ride Control: a press released within 1 s while the control page is shown, and the settings overlay is closed, sets the gyro steering straight (`DisplayManager::bootKeyTap()`); on any other screen, and while the settings overlay covers the page, it does nothing. Holding 10 s does the reset on every screen.

---

#### Factory Reset
```
POST /api/v1/action/system/factory_reset
```
Clear all settings and reboot.

Enters maintenance (reason `factory_reset`). After the main loop has stopped fans and BLE, it clears the Preferences namespace `homewind` (sensors, fans, HR settings) and, with the WML backend, the WiFi credentials (`hwwifi`), then reboots. If stopping fails, nothing is erased and the status shows `restart_required`.

**Response**: `202` `{"ok":true,"job":"factory_reset"}`; with the WML backend `{"ok":true,"job":"factory_reset","ap_mode_after_reboot":true}` (the WiFi credentials are erased, the device comes back as access point).

**Status Codes**:
- `202 Accepted`: Admitted (also when already admitted)
- `409 Conflict`: Other maintenance running (e.g. OTA download), or a Ride Control restart pending

**Result**: Only known after the reboot: `maintenance/status` reports `factory_reset.attempted` and `factory_reset.failed_mask` (bit 0 settings, bit 1 WiFi, bit 2 trainer table: `trainerForget()` failed, trainer firmware only). The report stays for two boots: the access-point boot right after the reset and the boot after the WiFi setup; a power cut clears it.

---

### Maintenance Mode (Debug)

Maintenance is one-way since 1.6.0: once admitted, BLE and fans stay stopped until reboot. Ride Control's own restart (after `protocol` or `zwift_reset` is saved) and maintenance exclude each other: once that restart is requested, OTA download, factory reset, fan reset and maintenance begin answer `409` `maintenance_active`; if maintenance was admitted first, Ride Control requests no restart (maintenance ends in a reboot).

#### Begin Maintenance Mode
```
POST /api/v1/action/system/maintenance/begin
```
Begin manual maintenance (debug endpoint, reason `manual`). The `reason` parameter is ignored; OTA and factory reset have their own endpoints.

**Response**: `202` `{"ok":true,"job":"maintenance"}`; `409` `{"ok":false,"error":"maintenance_active"}` if another reason is active or a Ride Control restart is pending.

---

#### End Maintenance Mode
```
POST /api/v1/action/system/maintenance/end
```
No-op since 1.6.0: maintenance ends with a reboot (`system/restart`).

**Response**: `409` `{"ok":false,"error":"restart_required"}`

---

#### Maintenance Status
```
GET /api/v1/action/system/maintenance/status
```
**Response** (`application/json`):
```
{"state":"idle|requested|stopping_discovery|stopping_scans|removing|acked|failed",
 "reason":"none|ota|factory_reset|manual|fan_reset","result":"pending|ack|failed|aborted",
 "restart_required":false,
 "failed_step":"requested|stopping_discovery|…",
 "failed_elapsed_ms":1234,
 "factory_reset":{"attempted":1,"failed_mask":0}}
```
`failed_step` / `failed_elapsed_ms` only when `result` is `failed`.  
`factory_reset` is present only after a reboot that followed a factory reset.

---

## Settings API (`/api/v1/settings/*`)

**File**: `src/web/ApiSettings.cpp`

Settings API for persistent configuration.

### Get Setting
```
GET /api/v1/settings/get?key=<setting-name>
```
Get a setting value.

**Parameters**:
- `key` (required): Setting name

**Response**: Setting value or empty string if not found

---

### Set Setting
```
POST /api/v1/settings/set?key=<setting-name>&value=<value>
```
Set a setting value.

**Parameters**:
- `key` (required): Setting name
- `value` (required): Setting value

**Response**: `"OK"` or `"ERR:<message>"`

---

### List Settings
```
GET /api/v1/settings/list
```
List all settings.

**Response**: Comma-separated list of setting keys

---

## WebSocket Protocol

**File**: `src/web/WebSocketTelemetry.h`, `src/web/WebSocketTelemetry.cpp`

**Endpoint**: `ws://<device-ip>/ws`

**Protocol**: Binary (not text)

**Direction**: Server → Client only (observation)

**Full Documentation**: See `src/web/WEBSOCKET_PROTOCOL.md`

---

### Frame Format

All frames follow: `[type:uint8][payload:variable]`

- **type**: Frame type identifier (1 byte)
- **payload**: Frame-specific binary data (variable length)

---

### Frame Types

#### Snapshot Frames (Full State)

Sent on client connect and periodically (every 30 seconds).

| Type | ID | Description | Payload |
|------|-----|-------------|---------|
| `SYSTEM_STATUS` | `0x01` | System health | `[uptime_ms:uint32][free_heap:uint32][largest_free_block:uint32][wifi_rssi:int8][wifi_connected:uint8]` |
| `SENSORS_SNAPSHOT` | `0x02` | All configured sensors | `[count:uint8][sensor1...sensorN]` |
| `FANS_SNAPSHOT` | `0x07` | All configured fans | `[count:uint8][fan1...fanN]` |

#### Delta Frames (Incremental Updates)

Sent only when state changes (marked dirty).

| Type | ID | Description | Payload |
|------|-----|-------------|---------|
| `SENSOR_CONN_STATE` | `0x03` | Sensor connection state change | `[name_len:uint8][name:bytes][connected:uint8]` |
| `DISCOVERY_STATUS` | `0x04` | Discovery state change | `[active:uint8][type:uint8]` |
| `DISCOVERY_RESULTS` | `0x05` | New discovery results | `[count:uint8][result1...resultN]` |
| `HEART_RATE` | `0x06` | Heart rate value update | `[value:uint16]` |
| `FIRMWARE_VERSION` | `0x08` | Firmware version update | `[version_len:uint8][version:bytes]` |
| `FIRMWARE_PROGRESS` | `0x09` | Firmware update progress | `[percent:uint8]` |
| `FIRMWARE_SEARCH_RESULT` | `0x0A` | Firmware search result | `[has_update:uint8][version_len:uint8][version:bytes][notes_len:uint16][notes:bytes]` |
| `HEART_RATE_SETTINGS` | `0x0B` | Heart rate min/max settings | `[min:uint16][max:uint16][flags:uint8]` (flags: bit0=limit_min, bit1=limit_max; since 2.4.0) |
| `BIKE_METRICS` | `0x0D` | Power and cadence | `[power_w:int16][cadence_rpm:uint16][flags:uint8]` |
| `FAN_CONTROL` | `0x0E` | Fan mode and target (`HW_ENABLE_FAN_POWER_MODE`, on in release builds) | `[mode][effective][reason][target_on][target_pct][dominant][power_state][ftp_w:uint16][cooldown:int8]` |
| `TRAINER_STATUS` | `0x0F` | Trainer mirror status (trainer firmware only) | `[state:uint8][flags:uint8][setup:uint8][name_len:uint8][name:bytes]` |
| `APP_STATUS` | `0x10` | Apps (BLE centrals) connected to Homewind, relay or mirror (BLE firmware) | `[apps:uint8]` |
| `RIDE_CONTROL` | `0x11` | Virtual Ride Control status | `[enabled][state][protocol][input][input_selectable][companion][restart_pending][app_len:uint8][app:bytes][gyro][dead_zone]`, Touch: `[gyro_rotation]`, then `[save_failed]` |

---

### Frame Details

#### SYSTEM_STATUS (0x01)

**Payload** (14 bytes):
```
[uptime_ms:uint32]        // System uptime in milliseconds (little-endian)
[free_heap:uint32]        // Free heap in bytes (little-endian)
[largest_free_block:uint32] // Largest free block in bytes (little-endian)
[wifi_rssi:int8]          // WiFi signal strength in dBm (signed)
[wifi_connected:uint8]    // WiFi connection status (0=disconnected, 1=connected)
```

**Example**:
```javascript
const frame = new Uint8Array([0x01, ...]);  // First byte is type
const view = new DataView(frame.buffer, 1);
const uptime = view.getUint32(0, true);     // little-endian
const freeHeap = view.getUint32(4, true);
const largestBlock = view.getUint32(8, true);
const rssi = view.getInt8(12);
const connected = frame[13];
```

---

#### SENSORS_SNAPSHOT (0x02) ✅ **Implemented**

**Status**: Fully implemented via `BLERelayManager::getConfiguredSensors()`

**Payload**:
```
[count:uint8]             // Number of sensors
[sensor1...sensorN]       // Sensor entries
```

**Sensor Entry**:
```
[name_len:uint8]          // Sensor name length
[name:bytes]              // Sensor name (UTF-8, not null-terminated)
[type:uint8]              // Sensor type (0=HR, 1=CSC, 2=PWR)
[mac_len:uint8]           // MAC address length
[mac:bytes]               // MAC address string (not null-terminated)
[connected:uint8]         // Connection status (0=disconnected, 1=connected)
[battery:uint8]           // Battery level (0-100, 255=unknown)
```

**Sent**: On WebSocket connect and when sensor configuration changes.

---

#### FANS_SNAPSHOT (0x07)

**Payload**:
```
[count:uint8]             // Number of fans
[fan1...fanN]             // Fan entries
```

**Fan Entry** (fixed 35 bytes):
```
[slot:uint8]              // NVS slot 0-3, the fan's address for fan/control
[ip:4]                    // IPv4, 0.0.0.0 while unknown
[label:27]                // Xiaomi model or Dyson serial, null-padded
[connected:uint8]         // Connection status (0=disconnected, 1=connected)
[control_active:uint8]    // Control active status (0=inactive, 1=active)
[recovery:uint8]          // 0=normal, 1=recovering, 2=exhausted, 3=credential rejected
```
The Xiaomi token is not sent (before: `[token:32]` in place of slot, IP and label). After all entries follows `[name:32]` per fan in the same order (name from `fan_names`, UTF-8, null-padded, empty when none); decoders that stop after the entries ignore it.

**Fan State Interpretation**:

| connected | control_active | UI State | Description |
|-----------|----------------|----------|-------------|
| `0` | `0` | **ERROR** | Fan not discovered or handshake failed |
| `1` | `0` | **INACTIVE** | Fan connected but not participating in HR control |
| `1` | `1` | **ACTIVE** | Fan connected and participating in HR control |

**State Transitions**:
1. **Add Fan**: `connected=0` → ERROR (until discovery + handshake)
2. **Restart**: `connected=0` → ERROR (until Smart Connect + handshake)
3. **Handshake Success**: `connected=1`, `control_active=1` → ACTIVE
4. **User Disables**: `connected=1`, `control_active=0` → INACTIVE
5. **Connection Lost**: `connected=0` → ERROR

**Note**: Freshly added fans (IP = 0.0.0.0) always show ERROR state until discovery completes. This prevents stale state from deleted fans affecting re-added fans.

---

#### SENSOR_CONN_STATE (0x03) ✅ **Implemented**

**Status**: Fully implemented via `BLERelayManager` connection callbacks

**Payload**:
```
[name_len:uint8]          // Sensor name length
[name:bytes]              // Sensor name (UTF-8, not null-terminated)
[connected:uint8]         // Connection status (0=disconnected, 1=connected)
```

**Sent**: When a sensor connects or disconnects.

---

#### DISCOVERY_STATUS (0x04) ✅ **Implemented**

**Status**: Fully implemented via `BLERelayManager::startDiscovery()` / `stopDiscovery()`

**Payload** (2 bytes):
```
[active:uint8]            // Discovery active (0=inactive, 1=active)
[type:uint8]             // Sensor type being discovered (0=HR, 1=CSC, 2=PWR, 0xFF=all)
```

**Sent**: When discovery starts or stops.

---

#### DISCOVERY_RESULTS (0x05) ✅ **Implemented**

**Status**: Fully implemented via `BLERelayManager::getDiscoveryResults()`

**Payload**:
```
[count:uint8]            // Number of discovered sensors
[result1...resultN]     // Discovery result entries
```

**Discovery Result Entry**:
```
[name_len:uint8]        // Sensor name length
[name:bytes]            // Sensor name (UTF-8, not null-terminated)
[type:uint8]            // Sensor type (0=HR, 1=CSC, 2=PWR)
[mac_len:uint8]         // MAC address length
[mac:bytes]             // MAC address string (not null-terminated)
```

**Sent**: When discovery completes and results are available.

---

#### HEART_RATE (0x06) ✅ **Implemented**

**Status**: Fully implemented via `BluetoothBikeSensorServerSetHeartRateCallback()`

**Payload** (2 bytes):
```
[value:uint16]            // Heart rate in BPM (little-endian)
```

**Sent**: When heart rate value changes (from connected HR sensor).

---

#### BIKE_METRICS (0x0D) ✅ **Implemented** (1.7.0)

**Status**: Latched by `BLERelayManager::loop()` from BikeSensor `lastPower()`, `lastCadence()` and `info(POWER).providesCadence`; encoded by `hw::encodeBikeMetrics()` (`src/core/BikeMetrics.h`)

**Payload** (5 bytes):
```
[power_w:int16]           // Power in watts (signed, little-endian), 0 if invalid or older than 3 s
[cadence_rpm:uint16]      // Cadence in rpm (little-endian), 0 if invalid or older than 3 s
[flags:uint8]             // bit0 power valid, bit1 cadence valid, bit2 cadence from power meter,
                          // bit3 power from the trainer (trainer firmware, no power meter connected)
```

**Sent**: When the encoded value changes (power/cadence sample or validity change, checked at least once per second), and once per client after connect. Cadence source: the CSC sensor while it is connected, otherwise the power meter. A value older than 3 s (power: last packet; cadence: last crank event or CSC packet) is sent as 0 with its valid bit set. Details: `src/web/WEBSOCKET_PROTOCOL.md`.

---

#### FAN_CONTROL (0x0E) (`HW_ENABLE_FAN_POWER_MODE`, on in release builds)

**Status**: Only with `HW_ENABLE_FAN_POWER_MODE=1`. Built from `FanHRAdapter::fanControlStatus()`, encoded by `hw::encodeFanControl()` (`src/core/FanControlFrame.h`)

**Payload** (10 bytes):
```
[mode:uint8]              // stored mode: 0 Pure, 1 Smart, 2 Hybrid
[effective:uint8]         // mode in effect (Hybrid can run as 1 Smart)
[reason:uint8]            // why effective != mode: 0 none, 1 no power, 2 HR span < 30 bpm
[target_on:uint8]         // 0 OFF, 1 ON (FanHRAdapter's per-fan state)
[target_pct:uint8]        // speed last acknowledged, 0..95; 0 while OFF and until the first speed acknowledgement after ON
[dominant:uint8]          // 0 HR, 1 power, 2 hold (fall-rate limit), 3 fail-safe
[power_state:uint8]       // 0 none, 1 idle, 2 pedalling
[ftp_w:uint16]            // stored FTP in watts (little-endian)
[cooldown:int8]           // stored cool-down -2..+2, 0 default
```

**Sent**: On change, at most once per 3 s (a mode, FTP or cool-down change at once), on client connect and on `telemetry/refresh`. Before fan control runs (fans and BLE still starting), only `mode`, `effective` = `mode`, `ftp_w` and `cooldown` are set. Details: `src/web/WEBSOCKET_PROTOCOL.md`.

---

#### TRAINER_STATUS (0x0F) (trainer firmware only)

**Status**: Only with `HW_ENABLE_TRAINER_MIRROR=1`. Built from `BLERelayManager::trainerStatus()`

**Payload** (4 + name_len bytes):
```
[state:uint8]             // TrainerState: 0 off, 1 waiting, 2 connecting, 3 discovering, 4 ready, 5 changed, 6 setup
[flags:uint8]             // bit0 app connected, bit1 mirror (this boot), bit2 enabled (next boot), bit3 set up
[setup:uint8]             // TrainerCheck 0..8, 0xFE running, 0xFD busy, 0xFC device rule, 0xFF idle
[name_len:uint8][name:bytes]
```

**Sent**: On change, once per client after connect and on `telemetry/refresh`. Details: `src/web/WEBSOCKET_PROTOCOL.md`.

---

#### RIDE_CONTROL (0x11)

**Status**: Only with `HW_ENABLE_RIDE_CONTROL=1`. Built from `RideControl::status()`, polled every 250 ms.

**Payload** (11 + app_len bytes, app_len ≤ 32; Touch: one more byte):
```
[enabled:uint8]           // feature switch 0|1
[state:uint8]             // 0 off (also when the switch is off), 1 nowifi, 2 waiting, 3 app, 4 lost
[protocol:uint8]          // running protocol: 0 obc, 1 zwift
[input:uint8]             // 0 touch, 1 karoo (Basic: always 1)
[input_selectable:uint8]  // 1 Touch, 0 Basic
[companion:uint8]         // Karoo companion live 0|1
[restart_pending:uint8]   // protocol change or Zwift reset waits for its restart 0|1
[app_len:uint8][app:bytes]  // as state key rc_app, empty unless state = 3
[gyro:uint8]              // gyro steering switch 0|1; Basic: always 0 (no gyro steering)
[dead_zone:uint8]         // steer start in 0.1 degrees: 30, 60, 90 or 120 (setting dead_zone)
[gyro_rotation:uint8]     // Touch only: display while gyro steering runs, 0 normal, 1 180 degrees
[save_failed:uint8]       // last settings write failed, 0|1; Homewind retries every 5 s
```
Older firmware ends earlier: after `app` (both boards, before gyro steering), on the Touch after `gyro` (before `dead_zone`), or, on both boards, before `save_failed`. The web UI shows a failed save on the card, also while the feature is off; while a restart waits for that save it closes the "Restarting" dialog and leaves the card usable, and it reloads once the save succeeds and Homewind restarts. Only trailing bytes were added, so a decoder that reads the fixed part and `app` still works. A decoder must take `gyro` as present only with `input_selectable` = 1 (Touch): older web UIs shown against this firmware on a Basic would offer a "Gyro steering" switch (its setting answers `400`).

**Sent**: On change, to all clients. On client connect it is broadcast to all clients, like `APP_STATUS`. `telemetry/refresh` without `client_id` also broadcasts it; `telemetry/refresh?client_id=` sends it to that client, and the next poll broadcasts the current state to all clients. A broadcast that reached no client is retried by the next poll. Details: `src/web/WEBSOCKET_PROTOCOL.md`.

---

#### FIRMWARE_PROGRESS (0x09)

**Payload** (1 byte):
```
[percent:uint8]           // Update progress (0-100)
```

---

#### FIRMWARE_SEARCH_RESULT (0x0A)

**Payload**:
```
[has_update:uint8]        // Whether update is available (0=false, 1=true)
[version_len:uint8]       // Version string length (0-32, only if has_update=1)
[version:bytes]           // Version string (UTF-8, max 32 chars, only if has_update=1)
[notes_len:uint16]        // Release notes length (little-endian, 0-160, only if has_update=1)
[notes:bytes]             // Release notes text (UTF-8, max 160 chars, only if has_update=1)
```

**Limits**:
- Version: Maximum 32 characters
- Release notes: Maximum 160 characters

**Note**: If `has_update=0`, only the first byte is sent. Version and notes are only present when `has_update=1`.

---

### Architecture: Dirty-Flag + Loop-Flush

1. **Mark Dirty**: Call `markDirty(frameType)` from async contexts (BLE callbacks, etc.)
2. **Loop Flush**: Call `loopFlush()` from main `loop()` to send all dirty frames
3. **No Async Sending**: Never send frames directly from async callbacks

**Example**:
```cpp
// From async context (BLE callback)
telemetry->markDirty(TelemetryFrameType::HEART_RATE);

// From main loop
telemetry->loopFlush();  // Sends all dirty frames
```

---

### Reconnect Safety

- On client connect, all snapshot frames are automatically marked dirty
- `loopFlush()` sends full snapshot on next loop iteration
- Ensures clients always receive complete state after reconnection

---

### Endianness

All multi-byte integers are **little-endian** (LSB first).

---

### String Encoding

All strings are **UTF-8** encoded, **not null-terminated**. Length prefix indicates exact byte count.

---

## Example Requests

### Set/Add Sensor
```bash
curl -X POST "http://192.168.1.100/api/v1/action/sensor/set?name=TICKR%20FIT&type=HR&mac=00:1A:2B:3C:4D:5E&addrType=0"
```

### Connect Sensor
```bash
curl -X POST "http://192.168.1.100/api/v1/action/sensor/connect?name=TICKR%20FIT"
```

### Start Discovery
```bash
curl -X POST "http://192.168.1.100/api/v1/action/discovery/start?type=HR"
```

### Delete Sensor
```bash
curl -X POST "http://192.168.1.100/api/v1/action/sensor/delete?name=TICKR%20FIT"
```

### Device Restart
```bash
curl -X POST "http://192.168.1.100/api/v1/action/system/restart"
```

### WiFi Reset
```bash
curl -X POST "http://192.168.1.100/api/v1/action/system/wifi_reset"
```

### Set Setting
```bash
curl -X POST "http://192.168.1.100/api/v1/settings/set?key=hr_min&value=60"
```

### Get Setting
```bash
curl "http://192.168.1.100/api/v1/settings/get?key=hr_min"
```

### WebSocket Connection
```javascript
const ws = new WebSocket('ws://192.168.1.100/ws');
ws.binaryType = 'arraybuffer';

ws.onmessage = (event) => {
  const data = new Uint8Array(event.data);
  const frameType = data[0];
  const payload = data.slice(1);
  
  switch (frameType) {
    case 0x01:  // SYSTEM_STATUS
      const view = new DataView(payload.buffer);
      const uptime = view.getUint32(0, true);
      const freeHeap = view.getUint32(4, true);
      // ... process system status
      break;
    case 0x06:  // HEART_RATE
      const hr = new DataView(payload.buffer).getUint16(0, true);
      updateHeartRate(hr);
      break;
    // ... handle other frame types
  }
};
```

---

## Related Documentation

- `src/web/ENDPOINT.md` - Endpoint reference (legacy)
- `src/web/WEBSOCKET_PROTOCOL.md` - Detailed WebSocket protocol specification
- [04_COMPONENTS.md](./04_COMPONENTS.md) - Component documentation

