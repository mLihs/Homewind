# Homewind UI Demo

Local page for exercising the current Homewind WebUI without an ESP32. It loads `webui_src/app.css` and `webui_src/app.js` and replaces the WebSocket and `fetch` calls with fake data.

Firmware shown in the demo: 2.7.0.

## Quick start

1. Open `demo.html` in a browser (a local static server works too).
2. Use the toolbar to change heart rate, sensors, fans, and the fan manufacturer.
3. **Setup Fans** opens `setup-demo.html`, the fan setup page.
4. Edit `../webui_src/app.css`, `app.js`, or `setup.js` and refresh.

`Demo.getState()` in the browser console returns the fake device state.

## Toolbar

| Button | Action |
|--------|--------|
| **75 / 95 / 120** | Set the heart rate. Connects a demo HR sensor if none is connected. |
| **OFF** | Marks the HR sensor offline. The value becomes "--". |
| **Sim / Stop** | Runs a short warm-up, climb, plateau, and cool-down. |
| **HR on / HR off** | Connect or disconnect the demo HR sensor. |
| **CSC** | Connect a cadence sensor. The power and cadence card appears. |
| **PWR** | Connect a power sensor. Cadence is then marked as coming from the power meter when no CSC sensor is connected. |
| **+ Xiaomi** | Add a Xiaomi fan (asks for a name). Model and `192.168.1.50` (then .51, .52, .53 by slot). |
| **+ Dyson** | Add a Dyson fan (asks for a name). Serial `XXX-EU-DEMO0001A` on the first slot. |
| **Active / Inactive / Error** | Set the first fan's participation state. |
| **Rejected** | First fan rejected the token or password ("Token rejected" or "Password rejected", depending on the maker). |
| **Toggle** | Switch the first fan between active and inactive. |
| **None / Xiaomi / Dyson** | Sets `fan_type` and reloads. This updates the "Setup … Fans" label and the manufacturer line above the fans. |
| **FW: current / FW: 2.8.0** | Chooses the result of the next **Update Firmware** check. |
| **Setup failed** | Sets `sessionStorage` `hw_fan_setup_saved` and reloads. The UI shows "Fans Not Saved" once, because `system/info` then contains `fan_setup_result=failed`. |
| **Console** | Show or hide the mock log. |
| **Reset** | Clear the demo state and reload. |
| **Hide (H)** | Hide the toolbar for screenshots. Key **H** toggles it, `?bar=0` / `?bar=1` hides or shows it on load; the choice holds for the tab and also applies to `setup-demo.html`. |

Demo state (fans, sensors, maker, firmware flag) is kept in `sessionStorage` under `hw_ui_demo_v1`, so a reload keeps the fans.

The manufacturer line is hidden until at least one fan card exists. "Password rejected" is the Dyson text; Xiaomi says "Token rejected". If you add a Dyson fan while the maker is still Xiaomi, switch the maker to Dyson to match the card.

## Fan setup

`setup-demo.html` loads `webui_src/app.css` and `webui_src/setup.js`. **Setup Fans** on the main demo posts the fan setup, then opens this page. The draft starts from the fans already in the demo (`hw_ui_demo_v1`), including the `open` value (`add`, or a slot number). **Done** writes the resulting fans back into that store. After the restart wait inside `setup.js` (about 8 seconds) the page returns to `demo.html`, which shows those fans.

The flows use short timers. Xiaomi: region, a fake QR picture, then "Login confirmed. Getting access…", then the region search and a device list. Automatic walks the eight regions in a few seconds; one region is shorter. Dyson: e-mail, code, password, then a device list. Adding a fan runs a connection check for about 2 seconds. Bedroom Fan, Desk Fan, Living Room, and Office finish `ok`. Hall Fan and Loft finish `unreachable`, so **Save Anyway** is available. **Discard** undoes that add. A stored fan can be removed. **Enter Manually** takes a Xiaomi token or a Dyson serial, product type, MQTT password, and IP. The token and password are checked, then dropped. Only `secret_len` is kept.

### Setup toolbar

| Button | Action |
|--------|--------|
| **Xiaomi / Dyson** | Sets the maker and rebuilds the draft from the demo fans of that maker. |
| **Other device** | The next `GET /setup/state` is `403` `{"ok":false,"error":"no_session"}`. The page shows "Running on Another Device". |
| **Save failed** | `save_failed` is true, so the "Fans Not Saved" dialog appears. **Done** does not write the fans back. |
| **Login error** | The next Xiaomi or Dyson login is accepted (`202`), then finishes with the firmware error text (`Xiaomi rejected the login. Try again.`, or `Dyson request code: HTTP 401 (code or password wrong)` / `Dyson login: HTTP 401 (code or password wrong)`; the page replaces the two Dyson texts with a hint what to check). |
| **Console** | Show or hide the mock log. |
| **Reset** | Clear the demo state and return to `demo.html`. |
| **Hide (H)** | Same as on the main demo. |

### Setup routes

Answers follow `FanSetupServer`: `202 {"ok":true}` for a queued login, `200 {"ok":true}` for a draft change, `202 {"ok":true,"job":"restart"}` for **Done**. Failures use the firmware error names: `400` `bad_input`, `unsupported`, or `secret_required`; `403` `no_session` or `session_rejected`; `409` `busy`, `checking`, `list_changed`, `full`, `in_other_slot`, or `ending`; `429` `{"ok":false,"error":"wait","wait_s":N}` when a second Dyson code is requested within 60 seconds; `503` `not_ready`. Any other `/api/` call during setup is `503` `{"ok":false,"error":"fan_setup"}`.

`GET /setup/state` uses the firmware fields: `idle_left_s`, `save_failed`, `heap`, `heap_min`, `block`, `psram`, `login` (`ready`, `busy`, `seq`, `task`, `msg`, `error`, `time_ok`, `selftest`, `stack_free`, and `qr`, `login_url`, `qr_left_s` only while the QR is up, then `dyson_code_sent`, `dyson_wait_s`, `xiaomi_logged_in`, the `dyson` and `xiaomi` lists, `xiaomi_full`), and `draft` (`type`, `slots` with `status`, `enabled`, `name`, `model`, `id`, `product`, `ip`, `secret_len`, `check` when a check exists, `was` when the stored fan differs, plus `changed`, `free`, `in_slot`). The first state also includes `open` when the main demo asked for it. Check values are `pending`, `running`, `ok`, `unreachable`. `rejected` and `no_ip` are accepted by the same paths; this demo's scripted fans finish `ok` or `unreachable`.

## What is mocked

Telemetry is binary WebSocket frames, the same ones `app.js` parses (`WEBSOCKET_PROTOCOL.md`): client id, system status, firmware version, heart-rate settings, fan control, sensors, fans (including the 32-byte name after each fan), bike metrics, trainer status, and app count. A system-status frame is repeated every 20 seconds so the page does not treat the socket as stalled.

| Call | Demo behaviour |
|------|----------------|
| `GET /api/v1/system/info` | `text/plain` key=value: version `2.7.0`, fake `device_id=deadbeef0001`, `hostname=homewind-beef0001`, `fan_setup=1`, `fan_type=none\|xiaomi\|dyson`. |
| `POST /api/v1/action/fan/setup` | `{"ok":true,"job":"fan_setup","token":"0123456789abcdef0123456789abcdef"}`. `system/info` reports `mode=fan_setup` until the setup page opens. The fan type and `open` intent are carried in `hw_ui_demo_v1` / `hw_setup_open`. |
| `POST /setup/session` | `200 {"ok":true}` for that token, then the demo opens `setup-demo.html`. A wrong token is `403 {"ok":false,"error":"session_rejected"}`. |
| `POST /api/v1/action/fan/control` | `OK`, and a new fans snapshot. |
| `POST /api/v1/action/fan/reset` | Clears fans, sets the maker to `none`, then the normal reboot check reloads the page. |
| `POST /api/v1/action/fanmode/set` | `{"ok":true}` (or `409` with `no_hr_sensor`, `no_power_source`, or `hr_span_too_small`). A fan-control frame follows. |
| `POST /api/v1/action/heartrate/setmin` and `setmax` | `{"min":…,"max":…}` plus a heart-rate settings frame. |
| `POST /api/v1/action/firmware/search` | `OK`, then a search-result frame. With **FW: 2.8.0** the result is an update; otherwise the device is current. |
| `GET /api/v1/action/firmware/status` | `state=…` and `progress=…`. A started download advances on its own, then the page reloads. The version stays 2.7.0. |
| `POST` firmware download / install / abort | Accepted. Download progress is fake. |
| `POST /api/v1/action/telemetry/refresh` | `OK`, and the snapshots are sent again. |
| `POST` restart, `wifi_reset`, `factory_reset` | Accepted. Restart and Wi-Fi reset reload after the usual reboot wait. Factory reset clears the demo state and then shows the success report. |
| `GET /api/v1/action/system/maintenance/status` | Idle JSON. After a factory reset it includes `factory_reset: {attempted:1, failed_mask:0}`. |
| Sensor connect / disconnect / delete / set, discovery start / stop | `OK`. Discovery returns a few fake names; saving one updates the sensor snapshot. |
| Trainer setup / enable / forget | `OK`, then a trainer-status frame. Saving a trainer follows the real UI into a restart. |
| BLE server pause / resume, sensor reload | `OK`. |

All addresses, ids, and secrets in the demo are fake (`192.168.1.50`, serial `XXX-EU-DEMO0001A`, device id `deadbeef0001`).

## Limitations

- Nothing is wired to a device or to Xiaomi or Dyson. Restart, Wi-Fi reset, factory reset, fan reset, and a finished firmware update reload `demo.html`.
- **Done** waits about 8 seconds because that delay is inside `setup.js`, then the page returns to `demo.html`. The version stays 2.7.0.
- The QR `qr` value is a decorative picture, not a Xiaomi image. `login_url` is `https://example.invalid/mi-home-login`. After the QR, the page says "Login confirmed. Getting access…", which is the firmware text for a confirmed scan.
- The setup session lives in `sessionStorage` (`hw_setup_session`). A `Set-Cookie` on a scripted response is not stored by the browser. Opening `setup-demo.html` without that session shows "Running on Another Device".
- `app.js` and `setup.js` both assign `location.href = "/"`. This browser does not allow the demo to replace that assignment, so the mock opens `setup-demo.html` itself when the session is accepted, and opens `demo.html` itself when **Done** has finished.
- A token or MQTT password typed into the setup page is not stored. Entering the same Xiaomi token again is treated as a new token. Leaving the field empty keeps the previous fan.
- A Dyson fan saved with no IP is given `192.168.1.50` (then .51, .52, .53 by slot) when it returns to the main demo. A Dyson fan that was added from the main toolbar is shown in setup with product type `438E`.
- Completing trainer setup follows the production UI and reloads to "apply" the trainer.
- A `file://` page has no valid URL origin. The demo rewrites that so `app.js` can still build its action URLs. Prefer a local static server if the browser blocks the linked CSS or script.

## Files

```
UiDemo/
├── demo.html         # Main page: toolbar, production markup, and the mock
├── setup-demo.html   # Fan setup page: toolbar, production markup, and the setup mock
├── AGENT_TESTING.md  # Brief for an agent: every test option, scripted fans, screenshots
└── README.md

webui_src/            # Linked, not copied
├── app.css
├── app.js
├── setup.js
├── index.html
└── setup.html
```
