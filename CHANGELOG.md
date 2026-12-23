# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [3.1.0] - 2026-12-23
Virtual Ride Control: Homewind offers itself to Zwift or an OBC app (MyWhoosh) as the controller for shifting and steering. Off by default. Touch needs HomeWindWSAmoled 1.14.0. Needs homewind-ride-controler-lib 0.3.0 at commit 76c941a.

### Added
- **Virtual Ride Control**, section in the web UI: feature switch, protocol Zwift or OBC (a change restarts Homewind), and on the Touch the input Touch or Karoo Companion. Status of the app. Zwift Reset makes Zwift see a new device. Settings: `POST /api/v1/action/ridecontrol/settings`. State: the `rc*` keys of `GET /api/v1/state` and the `RIDE_CONTROL` WebSocket frame.
- Steering starts at 3, 6, 9 or 12 degrees (`dead_zone`, default 3). An active steer ends 1 degree below that; full steer is 8 degrees above it. One setting for the Karoo and the Touch gyro.
- Touch: badge "VRC Off", "VRC Touch" or "VRC Karoo". A left swipe opens the control page while an app is connected: shift, turn, and the steer bar. With input Touch the tiles send; with Karoo Companion they are grey.
- Touch gyro steering, with the Touch on the handlebar: the bar angle steers. A tap on the steer bar, or a short press of the BOOT key while the control page is shown and the settings overlay is closed, sets straight. A 700 ms press on the bar switches gyro steering. The display can be turned by 180 degrees while gyro steering runs (`gyro_rotation`). A finger on the screen holds the last angle.
- Karoo Companion channel: the Karoo opens a session and sends the bar angle and the buttons over UDP. Documented in `docs/RIDE_CONTROL_COMPANION.md`. The Karoo app itself is not part of this release.
- The card shows when a settings write failed, also while the feature is off. A restart whose write failed closes the "Restarting" dialog and leaves the card usable. The page reloads once that save succeeds and Homewind restarts.

### Changed
- README: Dyson tested with the PH01 as well (Homewind Dyson Check, 6/6 steps); humidifying can stay on.
- Holding BOOT for 10 s still resets the Wi-Fi, on every screen.

## [3.0.10] - 2026-12-11
A phone on the setup network no longer keeps Homewind there after a router outage; Fan Setup also marks the Dyson DP01 as not supported. No API or setting changes; needs wifiMangerLite 3.3.0.

### Changed
- Wi-Fi: when the home Wi-Fi returns while a phone is connected to the setup network, the setup page says "Your Wi-Fi … is back" and Homewind joins it 10 s later, without a restart ("Not now" keeps the setup network while the phone stays). Without an open page it joins as well. Before, Homewind waited until the phone had left. Depends on wifiMangerLite 3.3.0; tested on the Touch.
- `library.properties`: url points to the GitHub repository (was github.com/mLihs/PulseFanSync).
- LICENSE: the contact link points to github.com/mLihs/Homewind (PulseFanSync is private now).
- Fan Setup: Dyson Pure Cool Link Desk (product type 469, e.g. DP01) is listed as not supported instead of experimental. Like 475 and 455 it switches with `fmod`.

## [3.0.9] - 2026-12-10
Wi-Fi is back sooner after a router outage and fans reconnect by themselves; Fan Setup no longer offers the Dyson Link models. No API or setting changes; needs wifiMangerLite 3.2.0.

### Added
- **Test builds:** `tools/build.sh build touch --no-deploy --demo-ui` (`HW_DEBUG_DEMO_UI`) shows fixed values on the Touch main screen for product photos (HR, power, cadence, badges, three fans, Smart 63 %). Live data and touch input are ignored; the panel stays on.

### Changed
- Depends on wifiMangerLite 3.2.0 (rewritten connection logic, portal helpers and setup page; tested on the Touch, including router outages).
- Fan Setup: Dyson Pure Cool Link (product type 475, e.g. TP02/TP03) and Pure Hot+Cool Link (455, e.g. HP02/HP03) are listed as not supported. They switch with `fmod`, not the `fpwr` that DysonFanAsync sends, so they would not react.
- README: Hot+Cool models keep heating; turn heating off in the Dyson app first.
- Wi-Fi: while the setup AP is open because the home network was gone (for example a router outage), Homewind looks for the home network every 30 s instead of every 5 minutes, so it is back shortly after the router. While a phone is connected to the setup AP, wifiMangerLite still postpones the attempts.
- Wi-Fi: after a setup-AP phase (for example a router outage) Homewind restarts once, 60 s after the home Wi-Fi is back and only while nobody is riding (no power, cadence or speed, no app, no connected sensor, no sensor search, trainer setup, update, maintenance or fan setup). The captive-portal DNS task of the ESP32 core stays in memory otherwise; the restart frees about 5 KB of heap. Fans run briefly on this boot as on every start.

### Fixed
- Fans: after a longer Wi-Fi outage a fan stayed disconnected (red) until reboot, because the three recovery attempts and the one Dyson address lookup were used up while the router was gone. They now start over as soon as the station is back online.

## [3.0.8] - 2026-12-04
Touch update screen with a larger gear and animated dots; no second success dialog after an update. No API or setting changes; Touch needs HomeWindWSAmoled 1.13.1.

### Changed
- Touch (HomeWindWSAmoled 1.13.1): the update screen shows a larger gear (it was missing in 3.0.7) and three dots after "Updating" that fill in a loop.
- Depends on HomeWindWSAmoled 1.13.1.
- WebUI: the trainer icons (colour and grey) and the green check icon in `app.css` are SVGO-compressed (about 3.6 KB smaller); they look the same.

### Removed
- WebUI: the “Update Complete” dialog after the reboot. “Restarting Homewind… / Update installed” before the reboot already confirms the update; the page now just reloads.

## [3.0.7] - 2026-12-04
Touch shows when it is updating; plus/minus wait for a heart-rate strap; the "Update Complete" dialog closes again. No API or setting changes; Touch needs HomeWindWSAmoled 1.13.0.

### Added
- Touch (HomeWindWSAmoled 1.13.0): during a firmware update the display shows "Updating" / "Do not power off" (no progress bar) until the reboot.

### Changed
- Touch: plus/minus in the fan control field are greyed out and ignore taps while no HR strap is connected (not set up or disconnected); the mode long press still works.
- Depends on HomeWindWSAmoled 1.13.0.

### Fixed
- WebUI: Close on the “Update Complete” dialog did nothing (unknown button type since 3.0.5); clicking beside the dialog was the only way out.

## [3.0.6] - 2026-12-04
Captive-portal success page shows the device address so you can open Homewind after Wi-Fi setup. No API or setting changes; Touch stays on HomeWindWSAmoled 1.12.0.

### Added
- Wi-Fi captive portal (wifiMangerLite 3.1.2): after saving Wi-Fi, the success page shows `http://homewind-xxxxxxxx.local/` (selectable + Copy) and Restart Now (auto-restart after 45 s). No downloads in that screen — iOS captive portal blocks them.

### Changed
- Depends on wifiMangerLite 3.1.2.

## [3.0.5] - 2026-12-04
More reliable OTA updates (GitFirmwareUpdate 1.0.5) and a clear success message after the reboot. No API or setting changes; Touch stays on HomeWindWSAmoled 1.12.0.

### Fixed
- OTA: download stall no longer spins forever (idle timeout); progress reaches 100% only after the image is committed; retries keep `isUpdating` coherent.
- OTA: skip fan WebSocket snapshots and the fan loop during maintenance (LoadProhibited after download); placement-new cleanup on FirmwareUpdateManager init failure.
- WebUI: after a successful update, show “Update Complete” once the page reloads; start the installing/restart flow from 99% and keep status polling fast near the end so the UI does not miss the reboot.
- WebUI: “Update installed” / “Update Complete” use the green check icon again (not the spinner).

### Changed
- Depends on GitFirmwareUpdate 1.0.5.

## [3.0.4] - 2026-12-03
Small WebUI JavaScript cleanup after 3.0.1. No API or setting changes; Touch stays on HomeWindWSAmoled 1.12.0.

### Changed
- WebUI JavaScript cleanup (follow-up): removed the unused firmware poll-timer leftover and `INPUT_DEBOUNCE_MS`, dropped unused default button types, demoted `layoutModal` off `window`, emptied the modal footer placeholder and the unused `.icon-edit-inner` in `index.html`, and removed the obsolete AppModal essay. Main page 28.9 KB gzipped (was 29.0); setup page unchanged at 16.0 KB.

## [3.0.3] - 2026-12-03
Clearer feedback while the BOOT key is held for the Wi-Fi reset. No API or setting changes; Touch stays on HomeWindWSAmoled 1.12.0.

### Changed
- BOOT key Wi-Fi reset feedback: on the Touch the UI dims by 80 % after 1 s and a pink area grows from the bottom, 10 % per second, full at 10 s; it stays until the restart into Wi-Fi Setup. On the Basic the XIAO LED blinks faster and faster (400 ms down to 40 ms) and stays lit at 10 s. Releasing the key earlier clears both.

## [3.0.2] - 2026-12-03
Wi-Fi reset with the BOOT key: hold it 10 s while Homewind runs. No API or setting changes; Touch stays on HomeWindWSAmoled 1.12.0.

### Added
- Wi-Fi reset with the BOOT key: hold it 10 s while Homewind runs, same reset as Restart & Reset › Reset Wi-Fi (fans, sensors and settings stay). Touch shows the Wi-Fi Setup screen at 10 s; on the Basic the XIAO LED blinks while the key is held. Ignored during an update or reset, and a key held since power-on does not count.

## [3.0.1] - 2026-12-03
WebUI and setup page design pass: clearer buttons and dialogs, fan cards and sensor tiles on outlined grey surfaces, reordered Restart & Reset menu, cadence and power icons in the Touch colours. Power and cadence show 0 until the first value. No API or setting changes; Touch stays on HomeWindWSAmoled 1.12.0.

### Changed
- WebUI power and cadence tile: shows 0 instead of "–" until the first valid value, like the Touch; a negative power reading shows 0.
- WebUI and setup page design review: one token set (colour, type scale, spacing, radius, heights, shadow, motion); pink text and filled buttons in a darker pink (#E3085C) for contrast; fan card with the name on its own line and the switch beside it; switch shows on/off by the track (green/grey) with a white knob; status as chips; button heights 36/44/52 with a 44 px touch area; danger levels (tinted entries, filled Erase Everything, Factory Reset set apart); dialogs without blur, with a short fade, left-aligned forms and lists, and the close button only when no Close or Cancel button is shown; fan details as label/value rows; picker with a selection band and live highlight; update dialogs with info/check icons, Update Now as main action; setup page slots on one card. Pinch zoom allowed, visible keyboard focus, reduced motion respected (waves stop, blades capped), waves pause in a hidden tab. Setup page: "Checking…" without an extra period; the Dyson HTTP 401 texts become a hint what to check. Main page 30.4 KB gzipped (was 30.9), setup page 15.9 KB (was 16.2).
- WebUI dialogs: title and subline always centered; even spacing (title to subline 4 px, to the content 12 px, content to the buttons 20 px); the heart rate picker shows exactly three rows, so less empty space above and below.
- WebUI and setup page fan details: the label/value rows sit on one shared surface like the sensor list; the note below them is centered. On the fan card, name, switch and details sit on the same grey surface, with the name 4 px above the details. The fan maker heading above the fan cards is gone (the setup button and the fan details already name it). Switch track when off in #A0AABB, so it stands out on the grey surface. Primary buttons in #BBC8E0, a step darker than secondary (#D1DAEB); hover and press darken both in the same hue instead of a brightness filter.
- WebUI Restart & Reset menu: the reset entries come first (Factory Reset, Reset Wi-Fi, Reset Fan Setup), then Restart Homewind and Cancel, set apart by a gap instead of a line. Danger buttons are tinted without a border.
- WebUI fan card shows the IP only (model or serial stay in the fan details); a tap on the grey area opens the fan details like the fan picture. Fan details on the main page and in the fan setup show label and value on one line ("IP: 192.168.1.50").
- WebUI grey surfaces: Min/Max HR on grey; grey areas (fan card details, fan details, sensor tiles and sensor list entries) get the same 1 px outline.
- WebUI sensor overview: tiles with 20 px vertical padding; Remove (sensor and trainer) as a danger button. Cadence and power icons in the Touch colours (#0E7FA3, #7A5AF8); heart rate and trainer stay pink.
- WebUI JavaScript cleanup: removed the unused window aliases and "Arduino" callbacks of the firmware update (and the INSTALLING state nothing set), `hrPicker`, `onSensorDiscoveryResult`, the modal template fallback, unstyled wrapper elements and a doubled restart dialog; one error-text helper for both error dialogs; HTML templates without indentation whitespace. Main page 29.2 KB gzipped (was 30.4).

### Documentation
- UiDemo: the toolbar can be hidden for screenshots (Hide button, key H, `?bar=0`); `UiDemo/AGENT_TESTING.md` lists every test option for an agent. The unsupported demo Dyson uses product type 999 (475 is supported).
- README: new feature line "No extra app (since 3.0)"; Get started says the Token Extractor is no longer needed.
- README, `ARDUINO_SETUP.md`, `docs/07_DEVELOPMENT.md`: ESP32 core 3.3.13, the version the 3.0.0 release was built with (3.3.12 and 3.3.7 also work; not 3.3.11).
- `THIRD_PARTY_NOTICES.md`: licenses and copyrights of the components in the firmware (Arduino core, ESP-IDF, ESP Async WebServer, Async TCP, ArduinoJson, NimBLE-Arduino, LVGL, Inter) and of the Xiaomi login source (Xiaomi-cloud-tokens-extractor, MIT); README section "Credits".

## [3.0.0] - 2026-12-02

Fans are set up on Homewind itself: Setup Fans restarts into Fan Setup (Wi-Fi and the setup page only; fans and sensors off), where Xiaomi fans come from a QR-code login with Mi Home and Dyson fans from an email-code login. Homewind checks each fan before it stores it. No Token Extractor or opendyson needed; manual entry stays. One wording across WebUI, setup page and Touch.

**Why a major version:** `fan/add`, `fan/update`, `fan/remove` and `fan/type` answer `409 fan_setup_required` in normal mode, `fan/control` takes `slot=` only, `FANS_SNAPSHOT` carries no fan key and `GET fan/info` is gone. Scripts or apps that managed fans over the API must use Fan Setup. The WebUI and the Karoo 3 app (1.1.11 or newer shows "Fan setup running") are not affected. Stored fans and settings stay across the update; Touch needs HomeWindWSAmoled 1.12.0.

### Added
- **Fan setup mode, start path (#27, U2):** `POST /api/v1/action/fan/setup` switches the fans off and restarts into a mode with WiFi and web server only (no BLE, fans, OTA, WebSocket). One-time token → session cookie, host check, `503` for the normal API, end by cancel, 10 min idle or no WiFi; see `docs/05_APIS.md`.
- **Fan setup mode, cloud logins (#27, U1):** in the mode a background task (`src/core/FanSetupLogin.*`, cloud code in `src/fansetup/`) logs in to Dyson (e-mail code and password) and Xiaomi (QR code with Mi Home) and lists the found fans with name, model, IP or serial; credentials and tokens stay on the device, the state shows only their length. HTTPS with certificate check only, fixed buffers, task stack and TLS memory in PSRAM, nothing stored yet. A crypto self-test and SNTP run at the start; ending the mode wipes all login secrets. A temporary test page drove the logins until the setup page (U4). Host tests against a fake cloud in `tools/fan_setup_host/`.
- **Fan setup mode, setup page and slots (#27, U4):** the mode serves its own page in the WebUI design (`webui_src/setup.html` and `setup.js` with `app.css`, built by `tools/build_webui.py`, 15 KB gzipped). It shows the 4 fan slots and walks through the login of the one manufacturer as dialogs like Setup Sensors: Xiaomi region, QR code, fan list; Dyson e-mail, code and password, fan list; manual entry under the list. Add, replace, update, remove and undo change only a draft in RAM (`src/core/FanSetupDraft.*`), which starts from the stored fans; a removed fan added again gets its old slot, on/off state and IP back. Save follows in U6. `fan/setup` takes `type=xiaomi|dyson` while no manufacturer is set. A running cloud login now counts as activity for the 10 min timeout.
- **Fan setup mode, WebUI entry (#27, U5):** with firmware that has the mode (`system/info` `fan_setup=1`), "Add Fan" asks for the manufacturer while none is set, then whether Homewind may restart into the fan setup, calls `fan/setup`, waits for the mode and opens the setup page; busy, update and app-connected errors are shown as text. "Edit in Fan Setup" in a fan's Edit dialog (also reached from a rejected-login tile) opens the setup page at that fan's slot. `fan/setup` takes `open=add` or `fan=<token or serial>` for that, kept in RTC RAM and reported once as `open` in `/setup/state` (instead of a URL hash, so no token ends up in a URL). "Switch Manufacturer" in Reset All Settings lists the manufacturers with the current one locked and asks "Your N … fans will be deleted." before `fan/reset` with the new `type`, which stores that type instead of clearing it.
- **Fan setup mode, Save (#27, U6):** Save on the setup page stores the draft and restarts into normal mode. The loop writes after the login task has ended, in a fixed order: `fan_type` if not set yet, the fan blob of the one manufacturer, then the new key `fan_names` (cloud name or model and Xiaomi did per slot, `src/core/FanNamesBlob.h`; firmware without the key ignores it, Fan Reset erases it). A power cut in between leaves the old fans or the new fans without names. A Dyson saved without IP is looked up via mDNS/DNS right after the start instead of after the reconnect retries. At boot a valid `fan_type` removes a leftover blob of the other manufacturer. `HW_ENABLE_FAN_SETUP` now requires `HW_ENABLE_FAN_DYSON`. Test builds: `tools/build.sh --save-stop 1|2|3` restarts after that NVS write.
- **Fan setup mode, connection check (#27, U6a):** every new or changed slot (IP, key, Dyson serial or product type) is connected once in the mode before Save (`src/core/FanSetupCheck.*`): the driver of the one manufacturer runs through FanBus for that fan only, while the cloud login is paused, and stops again; the fan is not switched. Dyson: a slot without IP is looked up via mDNS/DNS first, then MQTT CONNECT. Xiaomi: hello and an encrypted `miIO.info`, retried once. The slot shows Checking, Connected, Password/Token rejected, Not reachable or No IP found. Save waits for running checks (`409 checking`) and refuses a rejected key (`409 rejected`); an unreachable fan can be saved after a question. A cloud login during a check gets `409 checking`.
- **Fan setup mode, Touch screen (#27, U7):** in the mode the Touch display shows its own screen instead of the main screen: wind icon, "Fan Setup", "Fans and Sensors are off!", a QR code of `http://<IP>` and the IP ("Connecting to Wifi..." without QR code until the station is online). Power save stays off. Requires HomeWindWSAmoled 1.9.0.
- **UI text pass (3.0):** one wording for the WebUI, the fan setup page, the login messages and the Touch, from the owner's text review checked by two reviewers (`Refactoring/UI_TEXT_REVIEW_MERGED.md`, not in the repo). "Reset All Settings" is now **Restart & Reset** (Restart Homewind, Reset Wi-Fi, Reset Fan Setup, Factory Reset, whose confirmation reads "Erase Everything"); dialogs close with "Close"; "Wi-Fi" and "email" everywhere; "Homewind" instead of "the device"; HTTP failures show as "Error code: <n>" instead of a "Reason" line; one "not reachable" and one "busy" sentence. The fan button starts with "Start Fan Setup?" / "Start Fan Setup". Fan cards say "Tap the fan" under a rejected key. Trainer results 3–7 show "Trainer not supported (code n)." on the tile, the dialog adds the reason. Setup page: "Checking Fan…", "Token Rejected" / "Password Rejected", "Fan Not Reachable", "End Fan Setup" in the not-saved dialog; the "Remove Fan?" dialog now shows an error instead of dropping it. Touch: "Starting Homewind...", "Wi-Fi Setup", "Scan to Open Homewind" (HomeWindWSAmoled 1.11.0); the Touch QR modal shows the IP below it (HomeWindWSAmoled 1.12.0). API error codes and machine-read strings are unchanged.
- **Touch without fans:** with no fan stored, the fan control field shows a grey fan icon and "Setup Fans" instead of mode, speed and dots; plus, minus and the long press do nothing. Requires HomeWindWSAmoled 1.10.0.
- **Fan setup mode, normal-mode lock (#27, U8):** `fan/add`, `fan/update`, `fan/remove` and `fan/type` (and paths below them) answer `409 fan_setup_required`; fans and the manufacturer are set in the fan setup mode only. The lock table sits in `src/core/FanSetupLock.h`, checked in the maintenance gate before every gated action; host test `tests/fan_setup_lock_test.cpp`. `fan/control`, `fan/step`, `fanmode/*`, `fan/reset` and `factory_reset` stay. The WebUI's old Add/Edit dialogs still call the locked endpoints until U10.
- **Fan setup mode, save result (#27):** the mode stores how it ended in RTC memory; the next normal boot reports it in `system/info` as `fan_setup_result=saved|unchanged|failed|ended`. After Done the WebUI shows "Fans Not Saved" once in that tab when a write failed (the setup page confirms every stored fan itself).

### Changed
- **No fan tokens in the browser (#27, U9):** `FANS_SNAPSHOT` sends per fan `[slot:1][ip:4][label:27]` (label = Xiaomi model or Dyson serial) in place of the 32-byte token; entries stay 35 bytes. `fan/control` takes `slot=` (0–3) only; `token=` or `id=` answer `400`. `fan/setup` takes `fan=<slot>`. The WebUI fan cards show model or serial and IP and are keyed by slot.
- **WebUI fans (#27, U10):** tapping a fan opens a detail dialog (model or serial, IP, a rejected key) with Edit, which opens the fan setup at that slot; Add Fan opens the fan setup. Cards show the fan's name from the fan setup (Mi Home or Dyson app name, else the model; `FANS_SNAPSHOT` appends `[name:32]` per fan after the entries) or "Fan N" for slot N; the switch no longer gets squeezed next to a long line. Edit in the detail dialog switches to the fan setup at once; Add Fan still asks first (dialog "Switch to Fan Setup", button "Fan Setup"). The setup page offers only the first free slot for adding, so new fans fill the slots in order. Firmware without the mode (`HW_ENABLE_FAN_SETUP=0`) has no add or edit path in the WebUI.
- **WebUI Setup Fans and Reset Fan Setup (#27):** the fan button reads "Setup Xiaomi Fans" / "Setup Dyson Fans" ("Setup Fans" without manufacturer); without fans it opens adding a fan, otherwise the slot overview, and it stays usable with all four slots full. Reset All Settings has one "Reset Fan Setup" (formerly Fan Reset: deletes the fans and the manufacturer; Setup Fans asks for the manufacturer again); Switch Manufacturer is gone, as it did the same with the new manufacturer preset. After Done the WebUI no longer shows "Fans Saved". On the setup page the Xiaomi region is a scroll wheel like the Dyson country, the button reads "Get QR Code" and dialog texts are centered.
- **Fan setup stores every change at once (#27):** Remove (after a confirmation), Add, Replace and manual entry are written to NVS as soon as the fan has connected; a fan that was not reached or a Dyson without IP is stored after "Save Anyway", "Discard" drops the change. The setup page has a single Done button that ends the mode and restarts into normal mode (Save, Cancel and the bottom Add Fan button are gone; Done asks first while a change is not stored yet). The fan list hides fans that are in another slot already and marks the fan of the slot being replaced as Current. API: `POST /setup/save` and `POST /setup/cancel` are replaced by `POST /setup/done` and `POST /setup/draft/accept`; `/setup/state` reports `save_failed`.
- **Faster connection check (#27):** the Dyson IP lookup asks the router's DNS first (the fan's DHCP hostname is its serial; about 20 ms on a FritzBox; 2 s timeout) and then mDNS (two 1.5-s queries instead of two 3-s ones); this also applies to the IP recovery in normal mode. A DNS or mDNS answer outside the station's subnet is ignored: some providers answer unknown names with a public address, and the check sends the Dyson password there in plain text. After Add or Apply (manual entry) the dialog stays open with a spinner until the fans are checked ("Continue in Background" closes it), closes itself when all connected and otherwise shows the result. The setup page polls every 0.5 s while a check runs. The spinner shows at least 1 s and ends with a short "Fan Saved".

### Fixed
- **Fan setup mode, review (#27, unreleased):** a Dyson manual entry that keeps the stored credential but changes the IP answers `400 secret_required` (the connection check would send the credential in plain text to the new address). An accepted Save freezes the draft; later changes answer `409 ending`, so nothing unchecked is stored. `fan/setup` refuses a request that did not come via the device IP or hostname (`403 host_not_allowed`) instead of restarting into a mode that would lock that browser out. Ending the mode wipes the login secrets in the login task when a cloud request was still running; the setup page clears the dialog with entered keys when it closes, and the Dyson e-mail, code and password fields get their intended `autocomplete` hints (a duplicate `autocomplete="off"` overrode them). The connection check pauses the cloud login only while a slot waits for its check (a login no longer got a stray `409 checking`), and no login or check starts once the mode ends. The Touch shows the setup screen from the first loop even if the display lock failed once. Secret buffers are cleared with a wipe the compiler keeps. The first boot after the mode, also after a crash in it, zeroes the free PSRAM and internal RAM once before any other task: a restart keeps both, and a cloud request that outlived the close wait or the HTTP client's freed buffers may have left secrets there. The encrypted Dyson credential is wiped after decryption. A fast error answer to the Xiaomi QR long poll is retried after 1 s instead of at once. The setup page names a lost session (`no_session`).

### Documentation
- Docs checked against the code: library versions, boards, build with `tools/build.sh` on core 3.3.12, web server 3.12.0 with `AsyncWebSocket`, OTA from `latest.json`, `SettingsStore` status, update states `QUIESCING`/`ABORTED`, fan setup routes in `src/web/ENDPOINT.md`; dead links removed from `docs/00_INDEX.md`.

### Removed
- `tools/build.sh --no-ble` and `HW_DIAG_NO_BLE`: the fan setup mode is the real boot path without BLE now.
- `GET /api/v1/action/fan/info`: it returned the first 12 characters of the Dyson credential for the old Edit dialog; editing moved into the fan setup mode (#27, U8).
- WebUI Add Fan, Edit Fan and manufacturer dialogs of normal mode (token, Dyson serial, credential and IP entry, remove); they called the endpoints locked in U8 (#27, U10).

## [2.7.0] - 2026-11-30

Homewind Basic (XIAO) uses its PSRAM: about 40 KB more free internal RAM during a ride (89 KB vs 48 KB), largest free block never below 43 KB.

### Changed
- **Basic (XIAO) builds with PSRAM on (#26):** every XIAO ESP32-S3 has 8 MB OPI PSRAM, yet the build had it off. `tools/build.sh` now uses `PSRAM=opi` and puts the trainer mirror runtime in PSRAM on both variants (`-DBBS_TRAINER_PSRAM=1`; the Touch-only `static_assert` in `BLERelayManager.h` is gone). Basic static RAM 110,376 → 91,484 B.

### Fixed
- **Add Fan after a factory or fan reset:** a WebUI tab left open across the reset still held the old manufacturer, so "Add Dyson Fan" / "Add Fan" failed with the raw text `fan_type_not_set`. On that error the page now switches to the manufacturer choice.

## [2.6.0] - 2026-11-30

Dyson fans in release builds (local MQTT, tested with a TP09): each Homewind drives either Xiaomi or Dyson fans. Devices with stored Xiaomi fans stay Xiaomi after the update; a device without fans asks for the manufacturer at the first "Add Fan". The Homewind name changes once (see Fixed).

### Added
- **Dyson fans P2 step 2 (behind `HW_ENABLE_FAN_DYSON`, default 0):** `FanBus` drives DysonFanAsync next to Xiaomi; NVS `fan_type` (1 Xiaomi, 2 Dyson) picks the driver at boot; Dyson fans in the `fans_dys` blob (`src/core/DysonFanBlob.h`, credential never leaves NVS and the library); `FanController::addDysonFan`. `tools/build.sh --dyson` for test builds. New `src/core/FanTypeDecision.h` and `tests/fan_type_decision_test.cpp`. See `Refactoring/AGENT_DYSON_P2.md`.
- **Dyson fans P2 step 3 (same flag):** `POST fan/type?type=xiaomi|dyson` (once, reboots; 409 when set), `POST fan/reset` (maintenance reason `fan_reset`: erases `fan_type`, `fans_data`, `fans_dys`, reboots; nothing erased if stopping fails), `fan/add` with `serial`, `ptype`, `cred`, `ip` for Dyson and `409 fan_type_not_set` while no type is set, Dyson `id` = last 8 serial characters for `fan/control` / `fan/remove`, `system/info` `fan_type=`. See `docs/05_APIS.md`.
- **Dyson fans P2 step 4, WebUI (same flag; firmware without `fan_type` keeps the old UI):** with type `none` the add button opens a manufacturer choice (Xiaomi/Dyson, reboots); with Dyson "Add Dyson Fan" asks for serial, product type, MQTT credential and IP; Dyson tiles show the serial and are identified by its last 8 characters; manufacturer name above the tiles; "Fan Reset" in Reset All Settings switches the fans off, calls `fan/reset` and waits for the reboot.
- **Dyson IP recovery (same flag):** when the retries on the stored IP are exhausted, Homewind looks the serial up once via mDNS (`_dyson_mqtt._tcp`, instance `<prefix>_<serial>`; two 3-s queries, multicast gets lost on Wi-Fi repeaters) and then via the router's DNS (the Dyson's DHCP hostname is its serial); both non-blocking. Only an exact serial match counts; a new IP is set with `FanBus::setIp` (DysonFanAsync 0.2.0), saved in `fans_dys` and gets a fresh recovery round. A rejected login (`AUTH`) is no longer retried. If the lookup finds the same IP, the fan gets one more recovery round: after Homewind lost power a Dyson refuses the new session for up to ~70 s, longer than the first round. New `src/core/DysonLocator.*`, `src/core/DysonMdnsName.h` and `tests/dyson_mdns_name_test.cpp`. See `Refactoring/DYSON_MDNS_SETUP.md`.
- **Dyson IP and password edit (same flag):** `POST fan/update` with `id` and `ip=<IPv4>` and/or `cred` (form body) sets a new IP and/or MQTT credential for a stored Dyson (saved in `fans_dys`, reconnects at once); the Dyson tile's Edit dialog has "New IP address" and "New MQTT password" fields (empty = unchanged) next to Delete. Their placeholders show the stored IP and the first 12 password characters (`GET fan/info?id=<serial>`); the password fields in Add and Edit are plain text fields.
- **Rejected login shown (same flag):** the fans snapshot `recovery` byte has a new value 3 = credential rejected (`FanErr::AUTH`); the tile then reads "Password rejected · tap the fan" (Xiaomi: "Token rejected") instead of only turning red. Before, a wrong Dyson password at Add only showed a red tile, and fixing it meant deleting and re-adding the fan.
- **Test builds:** `tools/build.sh --fake-hr` (`HW_DEBUG_FAKE_HR`, needs `--no-deploy`) feeds a built-in 5-min HR profile into the fan control instead of a strap, for long simulated rides.

### Fixed
- **Two Homewinds had the same name:** hostname / mDNS name, setup access point and Bluetooth name used the first 4 MAC bytes (3 of them the Espressif prefix), so boards that differ only in the last bytes collided (XIAO and Touch were both `homewind-f34eb580`). The 8 hex are now the last 8 of `device_id` (e.g. `80b54ef33560` → `homewind-4ef33560`); `hw::formatHostname` takes the full MAC. Needs wifiMangerLite 3.1.1 and BluetoothBikeSensorServer 3.3.5. **The names change once after the update:** bookmarks with the old `homewind-….local` stop working; Zwift and other apps that pair by Bluetooth address reconnect and show the new name.
- **Fans left running after a restart (Xiaomi and Dyson):** a fan that missed the boot sequence (connected later via auto recovery) now gets the sequence's final OFF once; if the boot power-on fails for one fan, the others are switched off instead of staying on; during HR control a fan that comes back gets the current target once, OFF included. Found when the TP09 kept running after the simulated ride.
- **Dyson (unreleased, review):** `fan/add` checks the characters of `serial`, `ptype` and `cred` and answers `409 fan_exists` / `409 no_free_slot` / `503 busy` instead of `200` / `400`; Fan Reset erases `fan_type` last and does not reboot after a failed erase; removing a Dyson fan no longer switches it on briefly; `FanBus::slot()` reports unused Dyson slots as missing like Xiaomi; `system/info` `fan_type=unknown` until the fan controller has started (WebUI retries).

### Changed
- **`HW_ENABLE_FAN_DYSON` is on in release builds** (default 1 in `Config.h`); `tools/build.sh` always compiles DysonFanAsync, `--dyson` is only a test stamp. Verified with a 36-min real ride on the Touch (TP09, HR strap, power meter, trainer mirror, app; 0 errors, free min 35.3 KB, largest block min 19.4 KB) and the 60-min simulated ride on the XIAO (`docs/HEAP_BENCHMARK.md`).
- **Dyson (same flag):** Homewind's ON and speed commands also switch oscillation off (DysonFanAsync 0.3.0), so a fan left oscillating by its remote or app blows steadily during a ride. Xiaomi unchanged.
- **Fans:** first boot writes `fan_type = 1` when Xiaomi fans are stored (migration), so an updated Xiaomi setup keeps working without a choice. `FanBus::info()` removed, call sites use `FanBus::slot()` / `FanErr`; heap diagnostics print the fan model instead of a token prefix.

## [2.5.0] - 2026-11-28

Trainer speed for the Karoo app.

### Added
- `GET /api/v1/state`: `speed=<0.1 km/h>,<valid>` (#23, for the Karoo app). Trainer wheel speed from the mirrored trainer's Cycling Power Measurement `0x2A63` wheel revolutions times a fixed 2096 mm, like the Wahoo app; `0` after 3 s without a wheel event, `0,0` until the trainer has sent wheel data and again when the trainer link drops. Packets without wheel data are ignored; a counter restart on a live link only sets a new baseline. New `src/core/TrainerSpeed.h` (Arduino-free) and `tests/trainer_speed_test.cpp` (field offsets, speed, counter wrap, pause, reconnect, counter restart, packets without wheel data).

## [2.4.0] - 2026-11-27

Fan stack P1 (Xiaomi via FanCommon) and HR range limit state on Touch / WebSocket.

### Added
- **HR range limit state (#19):** `HeartRateSettings::requestShift` returns `HrShiftResult` (`Applied` / `LimitMin` / `LimitMax` / `Rejected`); `plusAtLimit()` / `minusAtLimit()`. `HEART_RATE_SETTINGS` (0x0B) adds a `flags` byte (bit0=limit_min, bit1=limit_max). Touch greys inactive ± via HomeWindWSAmoled 1.8.0 `homewind_set_hr_shift_enabled`. WebUI stores `state.hrLimitMin` / `hrLimitMax`. `fan/step` 409 and `state` `limit=` unchanged in behaviour.

### Changed
- **Fans P1:** `FanCommon` 1.0.0 + SmartMiFanAsync 3.0.0 + `FanBus` / `FanSlotView` (Xiaomi); see `Refactoring/AGENT_FAN_P1.md`.
- **Docs:** `AGENT_FEATURES.md` current state → 2.4.0 / BBS 3.3.4; §2 FTMS proxy **parked** (`docs/AGENT_FTMS_PROXY_DECISION.md`); KICKR Core on trainer validated list (website copy).
- **Tooling:** builds verified on Arduino-ESP32 **3.3.13** (IDF 5.5.6); Espressif board URL needed for the index (`package_esp32_index.json`).

### Fixed
- **Maintenance:** `maintenance/status` reports `failed_step` + `failed_elapsed_ms` on failure; tick no longer false-fails when `request()` saw a newer `millis()` than the loop tick.
- **Fans:** `FanController::stopForMaintenance()` calls `FanBus::end()` after `prepareForSleep` so the FanCommon arena is released.
- **HR shift at limit:** `requestShift` LimitMin/LimitMax marks `HEART_RATE_SETTINGS` dirty (Touch and `fan/step`), so WebSocket limit flags update immediately.
- **BuildInfo:** default `FW_VERSION` / `FW_BUILD_ID` aligned with 2.4.0 (IDE builds without `build.sh` stamp).

### Dependencies
- Touch: HomeWindWSAmoled ≥ **1.8.0**.
- FanCommon ≥ 1.0.0, SmartMiFanAsync ≥ 3.0.0; BluetoothBikeSensorServer ≥ 3.3.4.

## [2.3.0] - 2026-11-22

For the **Karoo 3 Homewind App** (Bike Computer ≥ 0.5.0): status and fan control over HTTP so the extension no longer needs a WebSocket slot. Older firmware (2.0/2.1) still works via the app’s WebSocket fallback when `/api/v1/state` returns 404.

### Added

- **`GET /api/v1/state`:** key=value status snapshot for the Karoo 3 Homewind App and other HTTP clients (mode/effective, fans, HR range, power/cadence with source flags, trainer, apps, sensor names). Does not use a WebSocket slot.
- **`POST /api/v1/action/fan/step`:** `dir=up|down` shifts the HR range by 5 bpm (Touch plus/minus). `409 ERR:limit_min|limit_max` at the hard ends.
- **`POST /api/v1/action/fanmode/cycle`:** Pure → Smart → Hybrid → Pure (skips Hybrid when blocked).

## [2.2.0] - 2026-11-22

### Added

- **Network identity:** DHCP hostname `homewind-xxxxxxxx` set before `WiFi.mode(STA)` so the router lists Homewind by name; mDNS started once by wifiMangerLite (no `end()`/`begin()` on connect) with TXT `id`/`api`/`version` on `_http._tcp` and `_homewind._tcp`; `GET /api/v1/system/info` adds `device_id` (12-hex MAC) and `hostname`. ARP loss under BLE was measured and refuted (no gratuitous ARP). See `docs/AGENT_NETWORK_REACHABILITY.md`. For the Karoo extension (device ID / discovery).

## [2.1.1] - 2026-11-21

### Fixed

- **Touch:** HomeWindWSAmoled 1.7.1 builds the screens at boot under the LVGL lock; before, the display task could draw while the screens were still being created. Requires HomeWindWSAmoled >= 1.7.1. The Basic firmware is unchanged.

## [2.1.0] - 2026-11-21

Touch display redesign (HomeWindWSAmoled 1.7.0).

### Added

- **Touch main screen:** status bar with "APP" and "Trainer" badges (green connected, orange lost, grey not yet connected; APP turns grey when the app ends the link itself (HCI 0x13, e.g. Zwift closed) and orange for 5 minutes after a dropped link; Trainer hidden while paused or not mirrored this boot), HR card, power row, cadence row and a fan control field.
  - Power row: power meter, else the trainer. Cadence row: cadence sensor, else the power meter (once it sent cadence this boot), else the trainer. Each row shows the source name and "210 W" / "85 RPM" or "Disconnected", and is hidden without a source.
  - Fan control: mode in effect (Pure / Smart / Hybrid), fan speed in % and one dot per fan.
  - Plus / minus shift the HR range by 5 bpm (span stays, within 50–200 bpm). Plus lowers the range (more wind). The change is sent to the fans at once and releases the Smart/Hybrid fall-rate hold, so minus takes effect right away.
  - Long press (0.7 s) on the mode field: Pure → Smart → Hybrid → Pure; Hybrid is skipped while it would be refused in the web UI (no HR sensor, no power source, HR span too small).
- **Screensaver:** badges, HR, power, cadence and fans (dots and speed) in large values.
- **Panel off:** after 10 min in the screensaver without activity the display switches off (burn-in). Heart rate, power or cadence above 0, a sensor or trainer connecting, a connected app or a change in the web UI switch it back on with the screensaver.

### Changed

- **Touch:** a touch while the display is dimmed or in the screensaver only wakes it; it no longer triggers the control under the finger. The fan toggles are gone (fans follow the mode).
- **HR range:** a change from the web UI or the Touch display applies at once and is saved to NVS 3 s after the last change (one write for a series of taps). A restart or firmware update within those 3 s keeps the previous range.
- **Hybrid check:** web UI and Touch display share `FanModeSettings::hybridBlockReason()`.
- **Docs:** `FAN_CONTROL` and the fan mode actions are no longer marked "test firmware only", and the trainer features no longer need `--trainer` (`ENDPOINT.md`, `WEBSOCKET_PROTOCOL.md`, `05_APIS.md`).

### Fixed

- **Trainer enable / forget during a running setup:** answered 200, and the finished setup stored the trainer again. Now 409 `Discovery or trainer setup running`; a command queued just behind the setup is ignored.
- **APP badge after a lost event:** the "app ended the link itself" flag from an earlier app is cleared on a NimBLE host reset and after an event overflow, so a dropped link shows orange instead of grey.

### Dependencies

- HomeWindWSAmoled 1.7.0 (Touch).
- BluetoothBikeSensorServer 3.3.4: mirror advertising cuts the service list instead of failing `begin()`; a failed trainer setup resumes the running mirror.

## [2.0.0] - 2026-11-20

Trainer mirror is on in every release build. Single-file WebUI, CSRF on action POSTs, and the WebUI polish from Unreleased.

### Added

- **Trainer mirror (GA):** every release build enables `HW_ENABLE_TRAINER_MIRROR` and `BBS_COMPILE_TRAINER` (`tools/build.sh`; Touch uses `BBS_TRAINER_PSRAM`). Relays a smart trainer to Zwift/Rouvy/MyWhoosh as a GATT mirror (`docs/TRAINER_PROXY_DESIGN.md`, `docs/AGENT_TRAINER_MIRROR.md`, website copy `Website/docs/WEBSITE_TRAINER_MIRROR.md`). Trainer firmware updates (DFU) are not mirrored on purpose — Pause Homewind first. Maintainer check 2026-11-20: Tacx NEO 2T + MyWhoosh connected immediately (power, HR, cadence, controllable, virtual steering).
  - API `trainer/setup`, `trainer/enable`, `trainer/forget`, `trainer/status`; setup and enable take effect after a restart. Device rule: besides the heart-rate strap, at most two of cadence sensor, power meter and trainer (409).
  - WebSocket frame `TRAINER_STATUS` (0x0F); `BIKE_METRICS` flag bit 3 = power from the trainer.
  - WebUI: Trainer row in "Setup Sensors" (only when the firmware sends `TRAINER_STATUS`): pick the trainer from a power search (configured sensors are not listed; the sensor in the power slot is offered and moves to the trainer, D8), setup result (cleared by "Pause" and "Remove"), "Pause" / "Resume" (keeps the setup, frees the trainer e.g. for a firmware update), "Remove" (deletes the setup, with confirmation); after a successful setup, "Pause"/"Resume" or "Remove" Homewind restarts by itself unless an app is connected (then a Restart button); the other device rows are greyed out at the device rule.
  - Power without a connected power meter comes from the trainer (D2): dashboard, Touch display, fans (Hybrid accepts the trainer as power source).
  - Factory reset also erases the trainer table (`failed_mask` bit 2, named in the WebUI).
  - Serial `s` (serial-command builds) shows the trainer counters; sensor connect/disconnect/failed are logged there without debug logs.
- WebSocket frame `APP_STATUS` (0x10, all BLE builds): number of apps (BLE centrals) connected to Homewind, on the relay or the trainer mirror; sent on change and on connect. The WebUI no longer restarts by itself after a trainer change while any app is connected (before: only an app on the mirror was known).

### Changed

- WebUI "Setup Sensors": relay advertising is paused only while a sensor search runs, no longer the whole time the dialog is open, so apps keep finding Homewind; the open dialog now follows sensor connects live (it re-renders only when its content changes).
- WebUI "Setup Sensors": new power meter icon (purple lightning bolt) and a trainer icon; a sensor's connection shows only in the icon colour (no Connected/Disconnected label; Duplicate stays); the trainer shows "Mirroring" and "App connected" as green badges (style of the WebSocket "Connected" indicator), otherwise "Mirror after restart" or "Paused". No icon in the dialog header; the notices are centred; an empty row reads "No … Sensor Added" (before "Connected") and says "All slots in use" when the device rule blocks it; the row buttons are 72 px wide; long sensor names without spaces wrap instead of running under the buttons.
- WebUI sensor search: a progress bar over the 15 s scan (style of the firmware download) replaces the spinner; it waits at 95 % for the results.
- WebUI trainer setup: after "Save" a "Reading Trainer" dialog with a progress bar follows the setup; on success it goes straight to the restart, with an app connected it offers "Later" / "Restart"; a failed setup shows the reason with "Return" / "Search again" (no result within 45 s: error).
- WebUI main screen: the power & cadence card follows the new design (no outlined boxes, compact) with cadence on the left and power on the right; with a cadence sensor alone only cadence shows, and power is faded while its source is not connected.
- WebUI is one file: the build inlines `app.css` and `app.js` into `index.html`, so a page load is one request instead of three (`/app.css` and `/app.js` are gone; the CSS-then-JS loader is no longer needed). Embedded 30.9 KB (before ~34.0 KB in three files): Terser runs with `passes=3` and `--toplevel`, `app.css` is minified with Lightning CSS 1.30.1 (before only comments removed) and the page is compressed with Zopfli (still gzip, ~5 % smaller; the build needs `brew install zopfli`). On the Touch one load costs 2–5 KB heap for ~0.2 s (before ~10 KB over three requests).
- WebUI firmware download: while `FIRMWARE_PROGRESS` frames arrive, `firmware/status` is polled every 10 s instead of every 2.5 s.
- WebUI keyboard: the HR range tiles and the fan art can be opened with Tab and Enter/Space; the dialog is labelled by its title for screen readers.

### Fixed

- Action POSTs require header `X-Homewind: 1` (CSRF; without it 403). The WebUI sends it; curl and other tools must too (`docs/05_APIS.md`).
- WebUI: removing the last sensor refreshes "Setup Sensors" (before the empty snapshot left the old row).
- WebUI: no WebSocket reconnect on tab focus / `online` while a firmware download runs (same as on close).
- WebUI: after editing a fan token, blade and gradient ids follow the new token so the fan spins again.
- WebUI: if the firmware search fails without a WebSocket result, the 75 s timeout reads `firmware/status` and shows its `error=` (before a generic timeout).
- WebUI: a second client's search result no longer leaves "Update Firmware" stuck after "No Update Available".
- WebUI: cancelling a firmware search no longer shows an error if the search POST fails afterwards.
- WebUI: "Remove" on a sensor disables for the request (no double delete).
- WebUI: removing the HR sensor clears the BPM display to `--`.
- WebUI: WiFi Reset and Factory Reset ask for a second confirmation; label "WiFi Reset".
- WebUI: fan token field accepts only hex (`0-9a-fA-F`), matching the firmware.
- WebUI: a WebSocket that stays open but delivers no frame for 45 s (the firmware sends `SYSTEM_STATUS` every 30 s) is dropped; the indicator shows "Disconnected" and the page reconnects. Before, the values could freeze while the indicator still said "Connected" (seen once with a second client opening during a ride).
- WebSocket: Nagle is back on for WebSocket connections (AsyncWebServer turns it off for every connection). Each small frame took its own TCP segment (~2 KB internal RAM until acked), so a `telemetry/refresh` with two WebUI clients cost up to ~43 KB at once (seen down to 312 B free on the XIAO with the trainer mirror); now ~2–12 KB. Live values may arrive up to ~0.2 s later.
- WebUI: no `telemetry/refresh` at script start (before the WebSocket is open it only added a request to the page load; the refresh after the `CLIENT_ID` frame stays); `index.html` declares an empty icon, so browsers no longer request `/favicon.ico` (404).
- WebUI fan cards: a `FANS_SNAPSHOT` with the same fans only updates their states; before, it rebuilt every card, which re-enabled a toggle in the middle of its request or 3 s cool-down.
- `SENSORS_SNAPSHOT` is sent when a sensor's state changes (link, battery, duplicate, configuration), no longer every second; the periodic refresh (30 s, 120 s with two clients) stays. Measured on the Touch with one client: 62 → 2 frames per minute (10.6 KB → 0.3 KB).
- Relay advertising pause (`sensor/server/pause`): ends on its own 30 s after the last pause request, so a page closed during a sensor search no longer leaves the relay paused; the WebUI no longer sends `sensor/server/resume` on every WebSocket open.
- WebUI page load: `telemetry/refresh` only when no `FANS_SNAPSHOT` arrived within 1 s of `CLIENT_ID` (the first client gets the snapshots from the staged connect; before, they were sent twice). A cold load now makes no POST request (before 2).
- WebUI: ETags are sent in quotes (RFC 9110).
- WebUI: the page behind an open dialog is `inert` (no Tab/Enter into it, e.g. Reset during a firmware download); the waves pause while a dialog is open (they cost ~10 % of a core in the browser).
- WebUI: on returning to the tab or when the network comes back, the WebSocket reconnects at once instead of after the pending backoff (up to 30 s); the "too many connections" message is in English and the rejected page sends no refresh.
- WebUI: `index.html` declares `lang="en"` (the UI is English; before `de`).
- WebUI fan art: blades and spokes are generated in JS instead of embedded (identical rendering); `app.js` −2.1 KB gzip.
- WebUI firmware update: closing "Searching Update" or "Firmware Available" with X, Esc or the backdrop now aborts like Cancel; before, the "Update Firmware" button did nothing until a reload. A search without a result for 75 s ends with an error.
- WebUI: after the Reset dialog, later dialogs no longer keep its stacked button layout.
- WebUI HR card: the fan mode hint ("Running as Smart: …") under the cool-down bar has the same gap above as below (before 16 px above, 8 px below).
- WebUI dialogs: the close X is drawn as an icon and sits exactly in the middle of its button (the "×" character sat off-centre depending on the font).
- WebUI fan toggle: a failed request restores the position before the click (before it flipped the current position, which a `FANS_SNAPSHOT` may already have reset).
- WebUI: removing a fan or a sensor and saving the HR range show an error when the device rejects it; the fan card stays and the HR value returns to the old one (before the UI showed the change anyway).
- WebUI: a `HEART_RATE` frame is processed once (it wrote the value and called the fan animation callback twice).
- WebUI fan animation: the frame loop stops when no fan spins or has a target (before it ran as long as a fan card existed, also at speed 0); heart rate, HR range, `FAN_CONTROL`, toggle and fan state changes start it again.
- WebUI build (`tools/build_webui.py`): fails when Terser fails, instead of embedding `app.js` unminified (~31 KB more flash); Terser is pinned to 5.51.3, so a new Terser release no longer changes the output and the build hash.
- Factory reset: the result (`maintenance/status` → `factory_reset`) is kept for two boots, so it is still there after the WiFi setup that follows the reset. Before, the reboot after the WiFi setup cleared it, although the reset dialog points there.

## [1.8.2] - 2026-11-15

Two more Xiaomi fans: Smart Standing Fan Pro Slim and Smart Desktop Air Circulation Fan (SmartMiFanAsync 2.0.1).

### Added

- **Fans:** Xiaomi Smart Standing Fan Pro Slim (`xiaomi.fan.p85`) and Xiaomi Smart Desktop Air Circulation Fan (`xiaomi.fan.p70`).

- **Release note (≤ 160 B):** `New fans: Smart Standing Fan Pro Slim and Desktop Air Circulation Fan.` (70 B)
- **Version:** 1.8.2, **Build ID:** `20261115-092411`
- **Dependency:** SmartMiFanAsync >= 2.0.1; otherwise as 1.8.1

## [1.8.1] - 2026-11-13

When the chest strap disconnects, Zwift (and other centrals) get **0 bpm** once instead of keeping the last heart rate. Fans and fail-safe unchanged.

### Fixed

- **HR relay to apps (BluetoothBikeSensorServer 3.2.2):** on HR sensor disconnect the local Heart Rate Measurement notifies 0 bpm once. Before, centrals such as Zwift kept showing the last value until their own timeout. Verified on hardware with Zwift (2026-11-13).

- **Release note (≤ 160 B):** `Fan modes Pure, Smart and Hybrid (FTP, cool-down). On HR disconnect Zwift gets 0 bpm once.` (90 B)
- **Version:** 1.8.1, **Build ID:** `20261113-210702`
- **Dependency:** BluetoothBikeSensorServer >= 3.2.2; otherwise as 1.8.0

## [1.8.0] - 2026-11-13

Fan modes Pure, Smart and Hybrid. Pure keeps the 1.7.1 HR law; Smart adds output shaping (fast rise, slow fall, 25 % floor); Hybrid takes the higher of Smart and a power curve from FTP. WebUI mode selector, FTP and cool-down XS–XL; settings in NVS. Default mode remains Pure.

### Added

- **Fan modes** (`HW_ENABLE_FAN_POWER_MODE`, on by default): Pure / Smart / Hybrid in `FanBlend` + `FanHRAdapter`. Hybrid needs a configured power source and HR span ≥ 30 bpm; without connected power it runs as Smart. Cool-down XS–XL (−2…+2) scales the fall rate around 20 %/min. Hold-seed (§6.8): when a new effort starts while the fall limit still holds a high fan speed, the power filter is seeded so the next rise is not delayed. API `fanmode/set`, WebSocket `FAN_CONTROL` (0x0E) with cool-down byte, WebUI selector / FTP / cool-down. Concept and hardware results: `docs/FAN_POWER_HR_CONCEPT.md`.
- **Host tests** `tests/fan_blend_test.cpp` and simulation `tools/fan_blend_sim.py` for Pure regression, Smart/Hybrid shaping, presence/fail-safe, Hold-seed, and the phase-5 disconnect/dismount cases.

### Measured (Touch, fan-power test builds through `20261113-143847-fanpower`)

- Idle and rides: free heap ~48–53 KB, largest free block 31.7 KB, no leak.
- Hardware: Pure / Smart / Hybrid rides, 30/30 re-check with Hold-seed, NVS reboot (mode, FTP, cool-down). Residual open on hardware: mid-ride sensor disconnects (host-tested), sprints with the fan at ~50 %, cool-down other than M, Basic board flash smoke.

- **Release note (≤ 160 B):** `Fan modes Pure, Smart and Hybrid: power-aware cooling, FTP and cool-down in the WebUI; Pure unchanged.` (99 B)
- **Version:** 1.8.0, **Build ID:** `20261113-202258`
- **Dependency:** as 1.7.1 (Touch: HomeWindWSAmoled ≥ 1.6.0)

## [1.7.1] - 2026-11-08

Touch display: about 32 KB more free internal RAM, a faster settings/QR slide, a more responsive touch, and the main and standby screens no longer show stale sensor values. Basic: no functional change.

### Added

- **Serial command `t`** (with `HW_ENABLE_SERIAL_COMMANDS=1`): lists all tasks (name, priority, core, stack high-water mark in bytes) via `uxTaskGetSystemState()` and prints free, largest free block and minimum free for the INTERNAL, DMA and SPIRAM heap caps. Off by default; no change to release builds.

### Changed

- **HomeWindWSAmoled 1.6.1** (Touch): two half-size LVGL draw buffers (28 lines, 2 × 15,680 B instead of 2 × 31,920 B) and a QSPI `max_transfer_sz` of one draw buffer instead of a full frame; about 32.5 KB more free internal RAM. The settings/QR overlay slides in faster (60 px in 180 ms instead of the full height in 300 ms). `DisplayManager` still requires ≥ 1.6.0.

### Fixed

- **Touch (HomeWindWSAmoled 1.6.1):** the standby screen kept the HR and cadence values of the previous standby until the value changed; the main screen stopped updating after waking from standby with the settings window open; the touch controller was read only about every 150 ms, so the touch felt sticky and short taps could be lost (now every 20 ms); a failed touch read could report a press at random coordinates. All observed since before 1.5.

### Measured (Touch, internal RAM, all sensors + Zwift + WebUI)

- 1.7.0, 69 min: free 14.8–17.9 KB, largest free block 7.7 KB. With HomeWindWSAmoled 1.6.1, 87 min: free 47.8–52.8 KB, largest free block 31.7 KB, lowest free since boot 38.9 KB (`docs/HEAP_BENCHMARK.md`).

- **Release note (≤ 160 B):** `Touch: about 32 KB more free RAM, faster settings slide, more responsive touch, current values on the main and standby screens.` (127 B)
- **Version:** 1.7.1, **Build ID:** `20261108-132928`
- **Dependency:** Touch: HomeWindWSAmoled 1.6.1 for the fixes and the RAM gain (builds with ≥ 1.6.0); otherwise as 1.7.0

## [1.7.0] - 2026-11-07

Power meter support. A power meter is a third sensor next to heart rate and cadence, and all three can be connected at the same time (four BLE links: three sensors plus Zwift or Rouvy). The web UI gets a **Power** row in the sensor setup and a dashboard tile with power and cadence; the Touch display shows the watts on the cadence card. Homewind now advertises only the sensor types you have set up, so apps no longer offer it as a power source without a power meter. Sensor settings move to NVS format v3, migrated automatically on the first start; after a downgrade to 1.6.x the sensors must be set up again.

### Added

- **WebSocket `BIKE_METRICS` (0x0D):** `[power_w:int16][cadence_rpm:uint16][flags:uint8]`, flags bit 0 power valid, bit 1 cadence valid, bit 2 cadence from the power meter (`BikeSensor::info(POWER).providesCadence`). Invalid values are sent as 0. `BLERelayManager::loop()` latches the state from `lastPower()` / `lastCadence()` (power valid while the meter is subscribed and has delivered; a power or cadence value older than 3 s, by the age the library reports, is sent as 0 with its valid bit still set, `hw::kBikeStaleMs`) when a power or cadence callback came, or at least once per second (validity edges such as a disconnect, values turning stale), and marks the frame dirty only when the encoded value changed; the dirty flag coalesces bursts like `HEART_RATE`. Each client gets the frame once after connect (staged connect, and with the unicast snapshots of `telemetry/refresh?client_id=`); a `telemetry/refresh` without `client_id` broadcasts it. The power callback only sets a loop-task edge flag. Encoding in the Arduino-free `src/core/BikeMetrics.h`. Fan control stays HR-only.
- **WebUI "Setup Sensors":** third row **Power** (power icon) after Cadence; **Add** searches with `discovery/start?type=PWR`. `SENSORS_SNAPSHOT` records with type byte 2 are shown as power; a record with an unknown type byte is skipped instead of being shown as heart rate.
- **WebUI dashboard tile** below the heart-rate card with two values, **Power** in W and **Cadence** in rpm, "–" while the value is invalid, the hint "Cadence from power meter" when the power meter is the cadence source. Shown when a cadence or power sensor is configured (so also for CSC-only users), hidden otherwise.
- **Touch display: power on the cadence card** (HomeWindWSAmoled 1.6.0, `homewind_set_csc_power()`). While a power meter is connected and has sent a valid reading, the status line shows power and cadence, e.g. "210 W 85 rpm"; otherwise "85 RPM" as before. The card is "Not Configured" without a CSC sensor and power meter, active while either is connected, else "Not Connected". It shows the power meter's name while it is connected, else the CSC sensor's (the power meter's if no CSC sensor is set up). Power and cadence use the same latched values and rules as the WebUI (`BIKE_METRICS`: same cadence source, 0 after 3 s without data); where the WebUI shows "–", the card shows 0 rpm or hides power; a negative power reading shows 0. The card is also refreshed after a sensor is added, removed or reloaded via WebUI/API and after a BLE event overflow, so a sensor that never connects no longer leaves a stale card (HR and cadence). Card state and name rule in the Arduino-free `src/core/BikeCard.h`.
- **Power sensor type (`PWR`, BikeSensor type `0x04`):** a third sensor slot next to HR and CSC; all three can be configured and connected at the same time. `discovery/start` accepts `type=PWR` (an empty type now searches HR, CSC and power), `BikeSensor::begin()` serves all three types (advertised: see Changed). `BLERelayManager::lastPower()` returns the library's latest `PowerSample` and its age (any task; false unless the power meter is subscribed; the library's stale rule applies). Cadence follows the library rule (BikeSensor 3.2.1): the CSC sensor while it is connected (subscribed), otherwise a subscribed power meter, so the power meter's cadence takes over at once while the CSC sensor is asleep or out of range. With both set up, Zwift gets one cadence: the CSC sensor's while it is connected (the relayed power data then carries no crank data), else the power meter's. With a cadence sensor set up, pair cadence in the app to Homewind's cadence (speed/cadence) sensor.
- **Four BLE links:** sketch-folder `sdkconfig.h` raises `CONFIG_BT_NIMBLE_MAX_CONNECTIONS` from 3 to 4 (three sensors + one central). A `static_assert` in `BLERelayManager.cpp` fails the build if the shadow is not first on the include path.
- **`-DBBS_COMPILE_POWER=1`** in the `build_opt.h` written by `tools/build.sh`; `BLERelayManager.h` fails the build without it (like `BBS_MAX_DISCOVERED`).
- **Build only with `tools/build.sh`:** builds without its `build_opt.h` (e.g. Sketch → Upload in the Arduino IDE) stop at a `static_assert` (README, `ARDUINO_SETUP.md`). `tools/build.sh` now also discards the object cache when the sketch-folder `sdkconfig.h` changes, appears or disappears, not only when `build_opt.h` changes.
- **`tools/build.sh`: `build_opt.h` outside the build path.** The stamp header, `build_opt.h` and the `sdkconfig.h` stamp now live in `build/.cache/<variant>.opt/`, passed with `--build-property build.opt.path=…`. Before, the first build after adding or removing a sketch file failed with the `BBS_MAX_DISCOVERED` / `BBS_COMPILE_POWER` `static_assert`: arduino-cli wipes the build path when its build options change, and the core's prebuild hook then leaves an empty `build_opt.h`. A changed stamp now deletes the whole object cache, and the script fails if the compile log does not show the expected `build_opt.h`.

### Changed

- **Sensor NVS `ble_data` v3:** 270 bytes, three entries (HR, CSC, PWR). A v2 blob (182 bytes, 1.4.45 – 1.6.x) is migrated on load: HR and CSC entries are kept with name, MAC and address type, and v3 is written once. A blob with a bad CRC, an unknown size or version is ignored as before. The 270-byte blob of firmware before 1.4.45 (version 2, HR/CSC/PWR) has the same size as v3 and is rejected by its version byte, not revived. Layout and decoding moved to the Arduino-free `src/core/BleNvsBlob.h`.
- **Downgrade:** 1.6.x does not read the 270-byte v3 blob; after a downgrade the sensors must be set up again.
- **Multi-type sensors:** a sensor advertising several of HR, CSC and power (e.g. a trainer with CSC and power) is stored for the type of the discovery it was found with; in a discovery for all types, the first in slot order (HR, CSC, PWR) wins (`hw::bleResolveDiscoveryType()` in `BleCommandState.h`). The same MAC in two slots is a duplicate as before (the earlier slot keeps it).
- **WebSocket `SENSORS_SNAPSHOT`:** up to three records; a power meter has type byte `2` (already documented in `WEBSOCKET_PROTOCOL.md`); the WebUI shows it as power.
- `SENSORS_SNAPSHOT`, `SENSOR_CONN_STATE` and the display's HR/CSC state read up to `BLERelayManager::MAX_SENSORS` (3) sensors, so a power entry does not hide the HR or CSC entry. A `static_assert` checks that `SENSORS_SNAPSHOT` for three sensors fits into one frame.
- **Advertise only configured sensor types (BikeSensor 3.2 `setAdvertisedTypes()`):** the relay still serves HR, CSC and Cycling Power, but advertises only the service UUIDs of the types added to the library (configured, enabled and not a duplicate), so Zwift no longer offers Homewind as a power source without a power meter. If sensors are configured but none is added (e.g. the only power meter was disconnected in the WebUI, or a duplicate), it advertises the configured types instead of the name only, so an app that knows Homewind still finds it. With no sensor configured it advertises HR + CSC as in 1.6.x, so a first pairing still finds Homewind. The mask is recomputed after every reconcile and `refreshAdvertising()` runs only when it changed; the reconcile at startup applies it with the first advertising start (before the first `BikeSensor::update()`), and a reload of the sensor list applies it once, after the list is restored; a failed refresh is retried at the next reconcile. Not while maintenance admission is closed. While the server is paused the new data is applied and advertising stays off until resume. A central that is already paired keeps all services; an app may need a new device search to see a changed list.

### Tests

- `tests/ble_command_state_test.cpp`: three slots (slot mapping, `bleResolveDiscoveryType()` for multi-type sensors, power slot reconcile and apply-on-disconnect, one MAC in CSC and power, `adoptApplied()` on the power slot, `forgetApplied()` clears all slots); `addedMask()` and `bleAdvertisedTypes()` (added types first, then configured types, HR + CSC when nothing is configured; duplicates and a pending remove of a connected sensor).
- New `tests/bike_metrics_test.cpp`: `BIKE_METRICS` byte layout (little-endian, negative power), invalid values encoded as 0 and compared equal, change detection (value, validity, cadence source), stale rule (fresh, exactly 3000 ms, older), too small buffer.
- New `tests/bike_card_test.cpp`: cadence card state, name and power visibility for CSC only, power meter only, both, nothing configured; power hidden until a valid reading; negative power shows 0.
- New `tests/ble_nvs_blob_test.cpp`: v3 round trip, v2 → v3 migration (HR/CSC incl. address type), v2 with 0 and 1 sensors, bad CRC, wrong size or version, the pre-1.4.45 270-byte blob is rejected; a v3 `sensorCount` above 3 is left to the loader's clamp (`loadConfigFromNVS()`).

### Known issues

- After adding, removing or disabling (Disconnect in the WebUI) a sensor type, Zwift or Rouvy may need a new device search to see the changed list; an app that is already paired keeps all services.
- When the cadence sensor reconnects (e.g. a Garmin sensor after idle), cadence shows "–" for about 1–2 s while the source switches from the power meter to the cadence sensor.
- A trainer that sends power and cadence: add it as **Power** only; cadence then comes from it (while no cadence sensor is connected). Stored as Cadence, it cannot also be added as Power (same MAC, duplicate).
- Downgrade to 1.6.x: the sensors must be set up again (1.6.x does not read the v3 sensor list).
- Touch display: at 2000 W or more the cadence card text can be cut off at the right edge.
- Still open from 1.6.0/1.6.1: a fan or heart-rate change queued in the same loop pass in which maintenance starts is discarded although HTTP answered 200; an allowed `/wml/factoryreset` or `/wml/submit` restarts the device 300–600 ms later, cutting off an OTA admitted in that window, and a Homewind factory reset admitted while `/wml/submit` is saving can see the WiFi config written again after the erase; Garmin Cadence Sensor 2 stays silent for up to about 5 minutes after it ends an idle connection (sensor behaviour).

- **Release note (≤ 160 B):** `Power meters: third sensor slot, power and cadence in the web UI and on the Touch display. Homewind advertises only the sensor types you set up.` (144 B)
- **Version:** 1.7.0, **Build ID:** `20261107-201127`
- **Dependency:** BluetoothBikeSensorServer >= 3.2.1 (`setAdvertisedTypes()`, power, cadence source follows the connected CSC sensor); Touch: HomeWindWSAmoled >= 1.6.0 (`homewind_set_csc_power()`); otherwise as 1.6.2

---

## [1.6.2] - 2026-11-06

### Fixed

- **Sensors with a random Bluetooth address lost after deep sleep:** a sensor with a random address (e.g. Garmin Cadence Sensor 2, `CAD-BLE…`) can wake up with a new address; 1.6.0/1.6.1 then never found it again until it was searched again. Homewind now adds every sensor with a name whose stored address type is not public (random, or −1 = unknown, which the library resolves from the MAC) with the BikeSensor 3.1 name fallback: while the sensor is not found under its stored address, a scan report with exactly the stored name (and, if it lists services, the sensor's service) from another address is accepted; meanwhile the sleep scans run without the duplicate filter, so a name sent only in the scan response is seen. On `SENSOR_CONNECTED` the loop reads the address from `BikeSensor::info()`; if MAC or address type differ from the stored entry, the sensor entry and `ble_data` NVS are updated (not while maintenance admission is closed) and the reconciler takes the new address as applied, so the sensor is neither removed nor reconnected; a sensor of the other type marked duplicate on the old address is retried. Sensors with a public address are unchanged.
- **Address type −1 rewritten once:** an entry stored with address type −1 (older configurations) is rewritten once with the type the library resolved, on its first connect with 1.6.2 (one NVS write, also for public-address sensors).
- **Note:** the name fallback trusts the exact name. Sensors whose name carries a serial number (e.g. `CAD-BLE0446949`) are safe; with a generic name another sensor of the same model nearby could be taken over (README).

### Tests

- `tests/ble_command_state_test.cpp`: `BleReconciler::adoptApplied()` (no re-add after the new address is restored, a pending different target is kept, a duplicate of the other type on the old address is retried).

- **Release note (≤ 160 B):** `Sensors with a random address (e.g. Garmin cadence) are found again by name after deep sleep.` (93 B)
- **Version:** 1.6.2, **Build ID:** `20261106-184655`
- **Dependency:** BluetoothBikeSensorServer >= 3.1.0 (`addByMac(…, nameFallback)`); otherwise as 1.6.1

---

## [1.6.1] - 2026-11-06

### Fixed

- **WebSocket dirty flags:** `WebSocketTelemetry::dirtyFlags` is now `std::atomic<uint16_t>`. `markDirty()` (web task and loop) sets bits with `fetch_or`; `loopFlush()` takes all bits once with `exchange(0)` and sends exactly that set. A frame marked while a flush was running is no longer lost.
- **Heart-rate settings written from the loop:** `heartrate/setmin` and `heartrate/setmax` validate and clamp as before and only queue the new range; `loop()` applies it, writes the HR NVS entry and sends `HEART_RATE_SETTINGS`. The 200 reply `{"min":..,"max":..}` is the range `loop()` will apply (computed against a range still queued), so the WebUI shows the same values as before. Min/max are written only on the loop task, where the fan HR adapter and the WebSocket frame read them. Invalid values stay 400; 409 if maintenance admission closed after the gate (during maintenance the gate answers 503 as before). An NVS write failure is logged and the new range stays active until reboot (1.6.0 answered 500 but also kept the new value in RAM).
- **WiFi portal routes respect maintenance (wifiMangerLite 3.1.0):** In 1.6.0, `/wml/reset` and `/wml/factoryreset` only queued the reset; the portal's `loop()` (called from the app loop) ran it 500 ms later (`/wml/reset`: clear the WiFi credentials and switch to AP mode; `/wml/factoryreset`: clear them and restart). `/wml/submit` saved the WiFi config on the web task and restarted. None of them checked maintenance (the 1.6.0 known issue said all of them clear storage from the web task). Homewind now registers `CaptivePortal::onActionAllowed()` returning false while maintenance is active (`MaintenanceMode::isActive()`): the three routes reply 409 `{"success":false,"error":"not_allowed"}` and change nothing, and a reset queued just before maintenance started is dropped before it runs. Outside maintenance `/wml/submit` still saves on the web task.
- **Heart-rate range lost after reboot (also in 1.6.0 and earlier):** the WebUI and `setmin` allow min = max − 10, but loading from NVS required a gap of at least 11, so such a range fell back to 80/160 on the next boot. With min 190, `setmax` also returned max 201 (above the 200 limit). A gap of exactly 10 is now valid everywhere (load check and the `setmax` lower bound min + 10); a range saved by 1.6.0 with a gap of 10 loads again.

### Changed

- `HeartRateSettings::setMin`/`setMax` (wrote NVS on the calling task) are replaced by `requestMin`/`requestMax` (any task, queue only) and `HeartRateSettings::loop()` (loop task, after the fan loop).

### Known issues (planned for 1.6.x)

- A heart-rate change queued in the same loop pass in which maintenance starts is discarded although HTTP answered 200 (same as for fans, see 1.6.0).
- An allowed `/wml/factoryreset` or `/wml/submit` restarts the device 300–600 ms later; an OTA admitted in that window may start and is cut off by the restart (the old firmware keeps running). A Homewind factory reset admitted while `/wml/submit` is saving can see the WiFi config written again after the erase.
- Still open from 1.6.0: random Bluetooth address sensors, fan change discarded when maintenance starts in the same pass, Garmin Cadence Sensor 2 idle silence.

- **Release note (≤ 160 B):** `Heart-rate limits are kept after a reboot. WiFi portal reset is blocked during updates. More reliable live updates in the web UI.` (129 B)
- **Version:** 1.6.1, **Build ID:** `20261106-100002`
- **Dependency:** wifiMangerLite >= 3.1.0 (`onActionAllowed`); otherwise as 1.6.0

---

## [1.6.0] - 2026-11-05

### Changed – BluetoothBikeSensorServer 3.0 (`BikeSensor.h`)

- **Dependency:** BluetoothBikeSensorServer >= 3.0.0 and NimBLE-Arduino 2.5.2 as patched workspace copy `2.5.2+hw1` (`tools/build.sh` compiles it instead of `~/Documents/Arduino/libraries`). The 2.x API is no longer used.
- **BLE task model:** Web handlers only queue sensor and discovery commands; `BLERelayManager::loop()` is the only caller of the library and the only writer of sensor NVS. Library callbacks only record events; heart rate and cadence reach the fan HR adapter and the display from `loop()`.
- **Sensor NVS:** `ble_data` format unchanged (v2); 1.5.0 configurations load as they are. A MAC saved for both HR and CSC stays with HR; the CSC entry is kept and shown as duplicate.
- **Sensor overview:** A sensor whose MAC is already used by the other type is saved but not active and shows "Duplicate (used by other sensor)". A discovered sensor without a name is listed and stored with its MAC as name.
- **Discovery:** `discovery/start` answers 200 once queued. A start while a discovery is still open is reported as busy in `DISCOVERY_STATUS` (the UI shows "No sensors found"). Up to 15 results, as many as always fit into one `DISCOVERY_RESULTS` frame (`-DBBS_MAX_DISCOVERED=15` in `tools/build.sh`; 1.5.0 asked the library for up to 50).
- **`sensor/set`:** takes `generation` and `index` from `DISCOVERY_RESULTS`; a result from an older discovery returns 409 and the WebUI offers a new search; other errors are shown instead of being ignored. Without `generation` (a still open pre-1.6.0 WebUI after the update) the current discovery list is used.
- **WebUI caching:** `index.html` (also `/`) is sent with `Cache-Control: no-cache` (was `max-age=3600`) and revalidated by ETag, so from 1.6.0 on a reload after an update gets the new WebUI. A browser that cached the 1.5.0 `index.html` may keep it for up to one hour; the `sensor/set` fallback above covers that case. Other assets are unchanged (versioned with `?v=hash`).
- **WebSocket:** `DISCOVERY_RESULTS` (0x05) appends `generation:uint32` after the entries (older decoders ignore it). `SENSORS_SNAPSHOT` (0x02) appends one status byte per sensor (1 = duplicate), `DISCOVERY_STATUS` (0x04) appends an error byte (1 = busy). `telemetry/refresh?client_id=` sends the snapshots from the main loop.

### Changed – One-way maintenance (OTA, factory reset)

- **Maintenance lifecycle:** OTA download, factory reset and manual maintenance stop fans, the HR adapter and BLE (discovery, scans, sensors) step by step within 15 s and stay stopped until reboot. A missed deadline never starts a download or an erase; the state becomes `restart_required`.
- **Behaviour change – failed OTA:** a failed or aborted update no longer returns to normal operation. Sensors and fans stay stopped and the state is `restart_required` until the device restarts (Restart button in the WebUI). 1.5.0 ended maintenance and kept running.
- **`firmware/download`:** returns 202 after admission (no wait task); 409 if no update is ready or other maintenance runs; 500 `restart_required` if the admitted download could not be queued. New firmware states `quiescing` and `restart_required`. Abort after admission no longer returns to idle.
- **WebUI:** shows a Restart button when the update stopped with `restart_required`.
- **Factory reset:** now erases the Preferences namespace `homewind` (sensors, fans, HR settings) and the WiFi credentials (`hwwifi`) after BLE and fans are stopped, then reboots (before, only the reboot happened). The WebUI reports success only after the reboot, from `GET /api/v1/action/system/maintenance/status` (new). If BLE and fans cannot be stopped in time, nothing is erased and the WebUI offers a restart. With WiFi setup via the portal the device comes back as access point; the WebUI says so.
- **`system/restart`, `factory_reset`, `wifi_reset`:** reply 202; restart and WiFi reset run from `loop()`, no `delay()` in handlers. `system/restart` is allowed during maintenance. `wifi_reset` returns 409 during maintenance.
- **`maintenance/begin`:** manual maintenance only (`reason` ignored); `maintenance/end` returns 409.
- **Fans:** add/remove/update/control return 409 during maintenance. Web handlers only validate and queue; `loop()` applies the change to the fan list, writes fan NVS and updates the UI (one loop pass later, no longer instant). An applied change not yet written is saved when maintenance stops the fans.

### Fixed

- **Crash when a BLE client disconnects (e.g. closing Zwift):** NimBLE-Arduino 2.3.0–2.5.2 indexed a 4-entry array with the controller's connection handle; a central link with handle 4 overwrote a host list head and the device crashed on disconnect. Also possible in 1.5.0. Fixed in the patched NimBLE-Arduino workspace copy (`NimBLE-Arduino/PATCHES.md`).

### Removed

- `FirmwareUpdateManager::beginDownloadSync`/`waitDownloadDone`/`startDownload`, the download waiter task, `ApiActions::setSettingsStore`/`setWiFiServiceWML`, public `WebSocketTelemetry::flushFrame`/`sendFrameToClient`, `FanController::removeFanCleanup` (folded into the queued remove).

### Known issues (planned for 1.6.x)

- Sensors with a random Bluetooth address (e.g. CAD-BLE) can change it after deep sleep and must then be searched again (README). A name fallback is planned for 1.6.x if hardware tests confirm it.
- The WiFi portal's own `/wml` factory/WiFi reset routes still clear storage from the web task and ignore maintenance.
- `WebSocketTelemetry` dirty flags are not atomic (`markDirty` from the web task); the review recommended fixing this now (about 5 lines), it was deferred.
- Heart-rate settings are still written to NVS from the web task.
- A fan change queued in the same loop pass in which maintenance starts is discarded although HTTP answered 200.
- Garmin Cadence Sensor 2 stays silent for up to about 5 minutes after it ends the connection when idle; Homewind reconnects once it advertises again (sensor behaviour, documented in the README; no change planned).

### Tests

- Host tests `tests/ble_command_state_test.cpp` and `tests/maintenance_lifecycle_test.cpp` (see `BBS_V3_DESIGN.md` §7.5).

- **Release note (≤ 160 B):** `BLE-Bibliothek 3.0. Update und Werksreset stoppen vorher BLE und Lüfter; Neustart-Knopf nach Abbruch.` (102 B)
- **Version:** 1.6.0, **Build ID:** `20261105-090200`
- **Dependency:** BluetoothBikeSensorServer >= 3.0.0, NimBLE-Arduino 2.5.2+hw1 (workspace copy), SmartMiFanAsync >= 2.0.0

---

## [1.5.0] - 2026-10-31

### Changed
- **SmartMiFan 2.0:** NVS place = library slot. Fan commands are queued from web handlers and run on `loop()`.
- **NVS v3:** fixed four places with a `used` flag; v2 compact blobs are expanded on first boot.
- **Handshake TTL:** runtime `setHandshakeTtlS()`, default 60 s, stored in NVS.

### Removed
- Token-to-discovered-index mapping and the `SystemState` include workaround.

- **Version:** 1.5.0, **Build ID:** `20261031-190000`
- **Dependency:** SmartMiFanAsync >= 2.0.0

---

## [1.4.54] - 2026-10-31

### Fixed – BLE discovery stop

- **Dependency:** Requires BluetoothBikeSensorServer 2.2.21.0 (discovery stop completes; connect retries off with NimBLE 2.5.x).
- **Known limitation:** `BLERelayManager::stopDiscovery()` clears its active flag before the library has published partial results. A start during that window is rejected and the previous completion callback clears the flag. This coordination moves to the 3.0 command/event design.

- **Version:** 1.4.54, **Build ID:** `20261031-162100`

---

## [1.4.53] - 2026-10-31

### Fixed – SmartMi fan command reliability

- **HR control:** Power-command tracking now changes only when the aggregate orchestrated call succeeds; failed or coalesced calls remain eligible for retry.
- **HR fail-safe:** A failed OFF re-assert is retried after another 10 seconds while HR remains disconnected.
- **Auto-recovery:** Unhealthy observations are counted at most once every 3 seconds, giving the soft-error phase an effective duration of about 12 seconds.
- **Soft-active synchronization:** Homewind now forwards its soft-error participation state to SmartMiFanAsync so transiently unhealthy fans continue receiving retry commands.
- **Dependency:** Requires SmartMiFanAsync 1.8.4 or newer.

- **Version:** 1.4.53, **Build ID:** `20261031-091400`

---

## [1.4.52] - 2026-10-29

### Fixed – Waveshare AMOLED 1.64 board V1.1

- **HomeWindWSAmoled 1.5.10:** Display stayed black on board revision V1.1 (chip select on GPIO 46 instead of 9). The revision is now detected at startup; V1 and V1.1 run the same firmware.

### Added

- **WebUI:** System section shows the detected board: "Firmware: x.y.z · Board V1.1". `FIRMWARE_VERSION` frame (0x08) carries an optional `[board_len][board]` after the version; older UIs ignore it.
- **API:** `/api/v1/system/info` adds `board=` and `te_pulses=` on display builds.
- **DisplayManager:** `boardRevision()`, `tePulseCount()`; boot log `[Display] Initialized (board V1, TE pulses 0)`.

- **Version:** 1.4.52, **Build ID:** `20261029-215000`

---

## [1.4.51] - 2026-02-20

### Added – Boot and AP Screen Integration

- **DisplayManager:** Boot screen ("Warming Up") shown from display init until PH_RUNNING; AP screen ("Wifisetup Mode") when WiFi captive portal active. `showAPScreen()` / `showMainScreen()` switch between screens.
- **App:** PH_RUNNING display logic: AP mode → AP screen, STA mode → main screen. AP↔STA transitions in `loopSubsystems()` update display via DisplayManager.
- **HomeWindWSAmoled 1.5.9:** Boot/AP screens, `powersave_lock`/`powersave_unlock`, `homewind_show_ap_screen`/`homewind_show_main_screen`.

### Changed

- **00_INDEX.md:** Version 1.4.51, Last Updated 2026-02-20; BOOT_AND_AP_SCREEN_IMPLEMENTATION_PLAN marked as implemented.

### Fixed

- **BuildInfo.h:** `FW_VERSION` was still `1.4.50`, so devices kept offering the 1.4.51 OTA update after installing it. Rebuilt with ESP32 core 3.3.12 (3.3.11 places WiFi/lwIP buffers in internal RAM, see `ARDUINO_SETUP.md`).

- **Version:** 1.4.51, **Build ID:** `20261029-042700`
- **Zip release:** `Homewind-1.4.51.zip`

---

## [1.4.50] - 2026-02-13

### Fixed – Powersave screen after sensor disconnect

- **DisplayManager:** Clear `_lastHR` and `_lastCadence` when HR/CSC sensor disconnects. Fixes Powersave screen retaining last value and active state after disconnect; now correctly shows `"--"` and disconnected icon.
- **docs/POWERSAVE_SENSOR_DISCONNECT_ANALYSIS.md:** Root-cause analysis and solution documentation.

- **Version:** 1.4.50, **Build ID:** `20260213-120000`
- **Zip release:** `Homewind-1.4.50.zip`

---

## [1.4.49] - 2026-02-19

### Fixed – Display update race condition (LVGL mutex)

- **DisplayManager:** Implemented dirty-flag deferred pattern for safe cross-task LVGL updates. All `homewind_set_*` calls centralized in `loop()` under `lcd_lvgl_lock()`. BLE/Fan callbacks only set flags and cache values. Fixes intermittent stuck HR/CSC/Fan values.
- **DisplayManager:** Dirty flags changed from `volatile bool` to `std::atomic<bool>` with `exchange(false)` to eliminate theoretical lost-update race (per [DISPLAY_UPDATE_IMPLEMENTATION_REVIEW.md](docs/DISPLAY_UPDATE_IMPLEMENTATION_REVIEW.md)).
- **FanController:** `markTelemetryDirty()` now calls `markFansDirty()` instead of `updateFans()` to avoid deadlock on Fan-Touch path.
- **App:** `g_displayManager->loop()` added to `loopSubsystems()` for centralized display flush.

### Changed – Documentation cleanup and updates

- **docs:** Removed 27 obsolete analysis/debug docs (BLOCKERMIX*, BLE_FRAGMENTATION*, BOOT_*, HEAP_*, WEBSOCKET_*, PSRAM_KONZEPTE*, etc.).
- **00_INDEX.md:** Updated to v1.4.49, added Display/LVGL section, fixed external libs (SmartMiFanAsync ✅), added tools/README, DISPLAY_UPDATE_* docs.
- **04_COMPONENTS.md:** Added DisplayManager, updated FanController (✅ implemented), BLERelayManager (HR/CSC only).
- **DISPLAY_INTEGRATION_CONCEPT.md:** Added implementation update note (dirty-flag pattern).

- **Version:** 1.4.49, **Build ID:** `20260219-120000`
- **Zip release:** `Homewind-1.4.49.zip`

---

## [1.4.48] - 2026-02-18

### Added – Display update bug analysis

- **docs/DISPLAY_UPDATE_BUG_ANALYSIS.md:** Root-cause analysis of display values not updating (HR, CSC, Fans). Documents LVGL mutex race condition when BLE/Fan callbacks call LVGL APIs from NimBLE/Arduino tasks without holding `lvgl_mux`. Includes callback chains, task model, and mitigation options.

- **Version:** 1.4.48, **Build ID:** `20260218-223600`
- **Zip release:** `Homewind-1.4.48.zip`

---

## [1.4.47] - 2026-02-13

### Changed – OTA firmware URL based on display variant

- **Config.h:** `HW_FIRMWARE_GITHUB_URL` now selected at compile time via `HW_ENABLE_DISPLAY`: Touch (display) builds use `homewind-touch/latest.json`, headless (Basic) builds use `homewind-basic/latest.json`. Ensures OTA updates fetch the correct firmware variant.

- **Version:** 1.4.47, **Build ID:** `20260213-230000`
- **Zip release:** `Homewind-1.4.47.zip`

---

## [1.4.46] - 2026-02-13

### Added – ESP Web Tools manifest build script

- **tools/update_manifest.py:** New Python script to generate ESP Web Tools `manifest.json` from Arduino build output. Parses `flash_args` for filenames/offsets, reads version from `library.properties`. Supports `--board touch|basic|all` and `--deploy` to copy firmware files to the website directory.
- **tools/README.md:** Documentation for all build tools (update_manifest, build_webui, watch_webui) with usage, board mapping table, and directory structure.

- **Version:** 1.4.46, **Build ID:** `20260213-220000`
- **Zip release:** `Homewind-1.4.46.zip`

---

## [1.4.45] - 2026-02-03

### Removed – Power Meter (PWR) sensor support

- **BLERelayManager:** Removed PWR sensor type from discovery, callbacks, and NVS storage. `MAX_SENSORS` reduced from 3 to 2 (HR, CSC only).
- **ApiActions:** Removed "PWR" validation from `validateSensorType()`.
- **WebSocketTelemetry:** Updated sensor arrays from 3 to 2 slots.
- **DisplayManager:** Updated sensor arrays from 3 to 2 slots.
- **WebUI (app.js):** Removed PWR entries from `SENSOR_TYPE_REV`, `getSensorTypeLabel`, `iconMap`, and `DEFAULT_SENSOR_TYPES`.

### Changed – NVS data migration

- **BLERelayManager:** NVS sensor data structure size changed from 270 to 182 bytes. Existing NVS configurations will be reset; users need to reconfigure HR/CSC sensors after upgrade.

- **Version:** 1.4.45, **Build ID:** `20260203-030000`
- **Zip release:** `Homewind-1.4.45.zip`

---

## [1.4.44] - 2026-02-03

### Fixed – Fan HR control code quality

- **FanHRAdapter:** Tracking after power/speed commands now uses `isFanActiveForHr()` consistently (same as send decision). Fixes repeated commands to fans in soft-error phase whose tracking was not updated.
- **FanHRAdapter:** Renamed duplicate static flags for clarity: `noFansLogged` / `fansReadyLogged` (was two different `wasZero` in different scopes).
- **Reverted:** Heap optimization (`String _discoveryToken` → `char[33]`) to avoid potential heap corruption during handshake; kept `String` for discovery token.

- **Version:** 1.4.44, **Build ID:** `20260203-020000`
- **Zip release:** `Homewind-1.4.44.zip`

---

## [1.4.43] - 2026-02-03

### Added – Fan max speed define + stress/diagnostics

- **Config.h:** New `HW_FAN_MAX_SPEED_PERCENT` to cap fan speed globally (default 100%).
- **FanHRAdapter:** Max‑speed debug counters + timestamps for SEND/SKIP, plus post‑connect HR reassert logging.
- **FanController:** Recovery logs now include timestamps for unhealthy detection/threshold.
- **SmartMiFanAsync:** Debug timeout logs include timestamps (`[DBG_FAN_TIMEOUT]`).
- **WebUI:** Suppress WS reconnect during firmware download to prevent reconnect storms.
- **Example:** `MultipleFansSmartConnect` sends random speed around 90% every 3s and logs health‑checks.

- **Version:** 1.4.43, **Build ID:** `20260203-010000`
- **Zip release:** `Homewind-1.4.43.zip`

---

## [1.4.42] - 2026-02-03

### Fixed – Fan at 100% (HR > maxHR) causing timeout/ERROR

- **FanHRAdapter:** Max speed latch: 100% is sent only once when HR > maxHR and not re-sent until HR drops below maxHR. Prevents repeated UDP commands that could trigger timeouts and fan ERROR state.
- **FanHRAdapter.h/cpp:** New `_maxSpeedLatch`; reset on HR disconnect and when speed &lt; 100%.

### Fixed – Display showing "Not Configured" for configured-but-disconnected HR/CSC

- **App.cpp:** After BLE init, call `updateHRState()` and `updateCSCState()` once so the display shows "Not Connected" (with sensor name) instead of "Not Configured" when a sensor is configured but not yet connected.
- **DisplayManager.cpp:** Comment clarified: when state is INACTIVE the sensor is configured, so name is always set (no fallback needed).

- **Version:** 1.4.42, **Build ID:** `20260203-000000`
- **Zip release:** `Homewind-1.4.42.zip`

---

## [1.4.41] - 2026-02-01

### Added – Flash Size Optimization Report

- **Version:** 1.4.41, **Build ID:** `20260201-000000`
- **Docs:** New `docs/FLASH_SIZE_OPTIMIZATION_REPORT.md` with detailed analysis of program storage usage:
  - WebUI assets breakdown (~27 KB PROGMEM)
  - Production config recommendations (HW_ENABLE_DEBUG_LOGS=0, HW_ENABLE_SERIAL_COMMANDS=0 for ~18–33 KB savings)
  - Feature gate deactivation options (BLE, OTA, Web, Fans)
  - GZIP compression level and CSS optimization references
- **Zip release:** `Homewind-1.4.41.zip`

---

## [1.4.40] - 2026-01-29

### Fixed – mDNS Hostname

- **Version:** 1.4.40, **Build ID:** `20260129-040000`
- **WiFi/mDNS:** mDNS-Hostname wird nach Verbindung explizit mit ESP-APIs gesetzt (`MDNS.end()` + `MDNS.begin(hostname)`), sodass `homewind-XXXXXXXX.local` statt des ESP-Defaults `esp32s3-XXXXXX` angezeigt wird.
- **WiFiServiceWML.cpp:** Hostname-Format `homewind-XXXXXXXX` (8 Hex-Zeichen aus `ESP.getEfuseMac()`), HTTP-Service auf Port 80 registriert.
- **Zip release:** `Homewind-1.4.40.zip`

---

## [1.4.39] - 2026-01-29

### Added – UI ↔ Backend Flow Documentation

- **Version:** 1.4.39, **Build ID:** `20260129-030000`
- **Docs:** New `docs/UI_TO_BACKEND_FLOW.md` describing data flow UI ↔ backend for:
  - Verbundene Sensoren (sensor list, SENSORS_SNAPSHOT, SENSOR_CONN_STATE, DISCOVERY_RESULTS)
  - Heartrate senden (heartrate/setmin|setmax, HEART_RATE, HEART_RATE_SETTINGS)
  - Fan Count (FANS_SNAPSHOT count, fan/add, fan/remove, telemetry/refresh)
  - Fan State (fan/control, FANS_SNAPSHOT connected/control_active/recovery)
- **05_APIS.md:** Documented `sensor/set?index=<discovery-cache-index>` (UI selects from discovery list; backend resolves via `BikeSensorServerGetSensor(index, ...)`).
- **00_INDEX.md:** Linked `UI_TO_BACKEND_FLOW.md` under Implementation Details.

- **Zip release:** `Homewind-1.4.39.zip`

---

## [1.4.38] - 2026-01-29

### Optimized – UILock/SessionManager Static String Elimination

- **Version:** 1.4.38, **Build ID:** `20260129-020000`

#### UILock Optimierung
- **Static String Members entfernt:** `_ownerSession`, `_reason`, `_ownerHint` sind jetzt `char[]` Arrays
- **Getter zu `const char*`:** `getOwner()`, `getReason()`, `getOwnerHint()` geben direkte Pointer zurück
- **Parameter zu `const char*`:** `acquire()`, `release()`, `isOwner()`, `setOwnerHint()`

#### SessionManager Optimierung
- **`generateToken()`:** Jetzt `void generateToken(char* buffer, size_t size)` - schreibt direkt in Buffer
- **`validateToken()`:** Jetzt `const char*` statt `const String&`
- **`generateOwnerHint()`:** Jetzt `void generateOwnerHint(request, buffer, size)` - keine String-Allokation
- **Browser-Erkennung:** Verwendet `strstr()` statt `String.indexOf()`

#### Erwartete Verbesserung
- **Eliminierte statische Heap-Allokationen:** ~150 Bytes permanent (UILock Strings)
- **Eliminierte temporäre Allokationen:** ~100 Bytes pro Session-Operation

- **Zip release:** `Homewind-1.4.38.zip`

---

## [1.4.37] - 2026-01-29

### Optimized – Heap Fragmentation Reduction (String Allocations)

- **Version:** 1.4.37, **Build ID:** `20260129-010000`

#### Phase 1: FirmwareUpdateManager Optimierung
- **Getter zu `const char*` geändert:** `getLastError()`, `getRemoteVersion()`, `getReleaseNotes()` geben jetzt direkte Pointer auf interne Buffer zurück (keine String-Kopien mehr)
- **String-Konkatenation eliminiert:** `handleSearchComplete()` verwendet jetzt `snprintf()` statt wiederholter `+=` Operationen
- **Gecachte Werte:** Remote-Version und Release-Notes werden einmalig in interne Buffer kopiert

#### Phase 2: API-Handler Parameter-Optimierung
- **Neue WebHelpers-Funktionen:** `getParamToBuffer()`, `getIntParam()`, `getBoolParam()` für heap-freie Parameter-Extraktion
- **ApiActions optimiert:** `getBoolParam()` und `getIntParam()` verwenden jetzt Fixed-Buffers statt String
- **Weitere Handler:** `handleFanControlState()`, `handleSensorAdd()`, `handleSensorSelect()`, `handleMaintenanceBegin()` auf Fixed-Buffer umgestellt

#### Phase 3: IPAddress Formatierung
- **Neue Funktion `ipToBuffer()`:** Formatiert IPAddress direkt ohne `toString()` (keine String-Allokation)
- **FanController.cpp:** 11 Stellen von `ip.toString().c_str()` auf `ipToBuffer()` umgestellt

#### Erwartete Verbesserung
- **Eliminierte String-Allokationen:** ~20-30 pro typischem Request/Connect-Zyklus
- **Temporäre Heap-Nutzung:** ~300-500 Bytes weniger pro Request
- **Fragmentierung:** Geschätzte Reduktion von ~52% auf ~43-45%

- **Zip release:** `Homewind-1.4.37.zip`

---

## [1.4.36] - 2026-01-28

### Fixed – Production Heap Spikes (Cold Load) + WS=2 Snapshot Delivery

- **Version:** 1.4.36, **Build ID:** `20260128-020000`
- **WiFi (WML/Production)**: Pre-init now uses `WIFI_STA` (instead of `WIFI_AP_STA`) to reduce early heap pressure. `wifiMangerLite` still switches to `WIFI_AP_STA` when AP mode is actually entered.
- **BLE (Two-Phase)**: NimBLE stack pre-init now happens at `PH_RUNNING` even while STA is still coming up (Portal/STA-offline). This improves early heap locality (larger `largest_free_block` after NimBLE init).
- **WebSocket / WebUI (WS=2)**:
  - Heavy snapshots (`SENSORS_SNAPSHOT` / `FANS_SNAPSHOT`) are now refreshable **per-client via unicast** (prevents broadcast bursts during cold page loads).
  - WebUI reliably receives `FANS_SNAPSHOT` again (Fan Cards no longer missing in multi-client scenarios).
  - WebUI build updated (embedded assets regenerated).

- **Zip release:** `Homewind-1.4.36.zip`

---

## [1.4.35] - 2026-01-28

### Changed – HR Fail-Safe (Smart Home Friendly)

- **Version:** 1.4.35, **Build ID:** `20260128-010000`
- **Fans / HR**: When HR disconnects, Homewind now sends **Power OFF only twice**:
  - once immediately on HR disconnect (if HR was previously connected)
  - once more after 10 seconds
  - no further periodic OFF “reassert” traffic
- **Why**: Prevents Homewind from repeatedly turning off fans that are being controlled via Smart Home mode when no HR sensor is connected.

- **Zip release:** `Homewind-1.4.35.zip`

---

## [1.4.34] - 2026-01-28

### Added – Fan Auto-Recovery + UI Feedback

- **Version:** 1.4.34, **Build ID:** `20260128-000000`
- **Fans:** Automatic recovery when a fan enters ERROR-ish state (debounced)
  - Retries are tunable via compile-time defines:
    - `HW_FAN_AUTO_RECOVERY_UNHEALTHY_CHECKS`
    - `HW_FAN_AUTO_RECOVERY_MAX_ATTEMPTS`
    - `HW_FAN_AUTO_RECOVERY_RETRY_INTERVAL_MS`
- **WebUI:** Fan switch shows **Recovering…** (disabled) during auto-recovery, and has a **3s cooldown** after toggles to avoid rapid flip-flopping.

#### Protocol Change
- **WebSocket `FANS_SNAPSHOT`** fan entry extended: **34 → 35 bytes** with `recovery` flag
  - `recovery`: 0=normal, 1=recovering, 2=exhausted (needs user action)

- **Zip release:** `Homewind-1.4.34.zip`

---

## [1.4.33] - 2026-01-27

### Fixed – WS=2 Heap Stability (Largest Block Preservation)

- **Version:** 1.4.33, **Build ID:** `20260127-020000`
- **Fix:** WebSocket connect + snapshot scheduling no longer craters `largest_free_block` when 2 clients are connected.

#### **What Changed**
- ✅ **Staged connect is now per-client (unicast)** for heavy snapshots (SENSORS/FANS)
  - Each newly connected client receives its own SENSORS/FANS snapshots without triggering `binaryAll()` bursts.
- ✅ **Budgeted periodic heavy snapshots**
  - SYSTEM_STATUS remains periodic (lightweight)
  - SENSORS/FANS refresh is reduced and staggered for WS=2+ to avoid heap fragmentation spikes
- ✅ **Compatibility fix** for ESPAsyncWebServer client API
  - Uses `client->status() == WS_CONNECTED` (no `connected()` method in this lib)

#### **Validation (Heap Logs)**
- ✅ **WS=2 stable for minutes** without large-block collapse
  - Typical: `largest ≈ 63–65 KB`, `frag ≈ 40–42%` under WS=2
  - No recurrence of BootLog4 behavior (`largest≈36 KB`, `frag≈66%` on 2nd client)

- **Zip release:** `Homewind-1.4.33.zip`

---

## [1.4.32] - 2026-01-27

### Verified – Long-Term Stability Confirmed

- **Version:** 1.4.32, **Build ID:** `20260127-010000`
- **Stability:** 7+ hours runtime without degradation
- **Documentation:** BlockerMix11 heap analysis added

#### **Long-Term Stability Verification**
- ✅ **7+ hours runtime test** (BlockerMix11)
  - No memory leaks detected
  - Stable fragmentation: 44.5% - 47.9% (avg 47.6%)
  - Stable largest block: 55-57 KB (typical 57 KB)
  - Stable minFree: 59 KB
  - No upward trend in fragmentation
- ✅ **Heap Metrics Stability**
  - largest block: Remains stable at ~57 KB
  - fragmentation: No progressive increase
  - free heap: Stable at ~110 KB
  - minFree: Stable at 59 KB (sufficient headroom)
- ✅ **System Health**
  - 2 WebSocket clients connected
  - 2 Fans connected and ready
  - No memory pressure events
  - All operations functioning correctly

#### **Analysis Results**
| Metric | Value | Status |
|--------|-------|--------|
| **Runtime** | 7+ hours | ✅ Stable |
| **largest block** | 55-57 KB | ✅ Stable |
| **Fragmentation** | 44.5-47.9% | ✅ Stable |
| **minFree** | 59 KB | ✅ Stable |
| **Memory leaks** | None detected | ✅ Clean |

#### **Documentation**
- Added `docs/BLOCKERMIX11_HEAP_ANALYSIS.md` with detailed analysis
- Confirms boot sequence optimization (1.4.31) working correctly
- Validates long-term stability of heap management

- **Zip release:** `Homewind-1.4.32.zip`

---

## [1.4.31] - 2026-01-27

### Changed – Boot Sequence Optimization (Heap Fragmentation Reduction)

- **Version:** 1.4.31, **Build ID:** `20260127-000000`
- **Heap Optimization:** Optimized initialization order reduces fragmentation by 5.1%
- **Boot Sequence:** FirmwareUpdate → Fans → BLE (after POST_CTRL_DONE)

#### **Boot Sequence Optimization**
- ✅ **Reordered initialization sequence**
  - FirmwareUpdate: First (12KB stack, no heap, needs WebServer)
  - Fans: Second (~8KB heap, SmartConnect async)
  - BLE: Last (~64KB heap, after POST_CTRL_DONE)
- ✅ **BLE deferred until POST_CTRL_DONE**
  - BLE initializes after Fans POST-CONNECTION CONTROL SEQUENCE completes
  - Heap is "settled" before largest allocation (BLE)
  - New method: `FanController::isPostConnectDone()` to detect completion
- ✅ **Benefits**
  - Better heap compaction (small → large allocations)
  - Larger contiguous free block after Fans
  - Reduced fragmentation

#### **Measured Improvements**
| Metric | Before (BLE→Fans) | After (Fans→BLE) | Improvement |
|--------|-------------------|------------------|-------------|
| **largest after Fans** | 73 KB | 139 KB | **+66 KB (+90%)** |
| **largest after POST_CTRL_DONE** | 65 KB | 139 KB | **+74 KB (+114%)** |
| **fragmentation** | 41.2% | 36.1% | **-5.1%** |
| **free after POST_CTRL_DONE** | 113 KB | 180 KB | **+67 KB** |

#### **Technical Details**
- FirmwareUpdate initialized immediately after WebServer (no dependencies)
- Fans initialized next (small heap footprint, SmartConnect async)
- BLE deferred in `loopSubsystems()` until `isPostConnectDone()` returns true
- FanHRAdapter initialization deferred until both Fans and BLE ready
- No functional impact - all services work correctly

#### **Dependencies**
- **GitFirmwareUpdate:** v1.0.3 (HTTP/HTTPS auto-detection)

- **Zip release:** `Homewind-1.4.31.zip`

---

## [1.4.30] - 2026-01-26

### Changed – Sequential Web Asset Loading + WebSocket Max Clients UX

- **Version:** 1.4.30, **Build ID:** `20260126-235000`
- **Heap Optimization:** Sequential loading of CSS/JS assets reduces heap fragmentation by 15%
- **UX Improvement:** Clear error message when max WebSocket clients reached
- **WebUI Build:** `4ebb887b`

#### **Sequential Asset Loading**
- ✅ **Changed from parallel to sequential web asset loading**
  - Browser now loads `app.css` first, waits for completion
  - Then loads `app.js` after CSS `onload` event
  - ESP32 no longer needs to buffer both responses simultaneously
- ✅ **Implementation in `index.html`**
  - Added `onload="window._cssLoaded=true"` to CSS link tag
  - Replaced `<script defer>` with dynamic script injection after CSS load
  - Zero-overhead: inline JavaScript loader (~200 bytes)
- ✅ **DOMContentLoaded Fix for Dynamic Script Loading**
  - Fixed button initialization when `app.js` loads after `DOMContentLoaded` event
  - Added fallback pattern: check `document.readyState` before attaching listeners

#### **WebSocket Max Clients UX**
- ✅ **Server-side rejection with clear error message**
  - Server sends WebSocket Close Code 1008 (Policy Violation) when max clients reached
  - Close reason: `"MAX_CLIENTS_REACHED"`
- ✅ **Client-side error handling**
  - JavaScript detects Close Code 1008 and shows user-friendly error modal
  - Message: "Maximale Anzahl von 2 Clients erreicht"
  - Prevents automatic reconnection (user must close another tab)
- ✅ **Benefits**
  - No more empty UI when 3rd client connects
  - Clear feedback to user about connection limit
  - Prevents unnecessary reconnection attempts

#### **Measured Improvements**
| Metric | Before (parallel) | After (sequential) | Improvement |
|--------|-------------------|-------------------|-------------|
| **largest block** | 47 KB | 63 KB | **+16 KB (+35%)** |
| **fragmentation** | 58% | 42% | **-15 percentage points** |
| **minFree** | 53 KB | 67 KB | **+14 KB** |

#### **Technical Details**
- Parallel HTTP requests caused concurrent TCP buffer allocations
- Each HTTP response requires ~4-8 KB buffer on ESP32
- Sequential loading allows buffer reuse between requests
- No impact on perceived load time (CSS is render-blocking anyway)
- WebSocket and API calls unaffected (separate connections)

#### **Dependencies**
- **GitFirmwareUpdate:** v1.0.3 (HTTP/HTTPS auto-detection, lwIP crash fix)

- **Zip release:** `Homewind-1.4.30.zip`

---

## [1.4.29] - 2026-01-25

### Changed – Memory Optimization: ApiActions/ApiSettings as Global Static Instances

- **Version:** 1.4.29, **Build ID:** `20260125-221500`
- **Memory Model Consistency:** ApiActions and ApiSettings now use global static instances
- **Code Quality:** Aligned with Memory Model (Stufe 3) - all subsystems use global static instances

#### **ApiActions/ApiSettings Optimierung**
- ✅ **Changed from local static to global static instances**
  - `ApiActions s_apiActions` - now global static (like s_webServer, s_wifi, etc.)
  - `ApiSettings s_apiSettings` - now global static (like s_webServer, s_wifi, etc.)
  - Eliminates local static allocations in `initWeb()`
- ✅ **Consistent Memory Model**
  - All subsystems now use global static instances
  - Follows Memory Model Stufe 3 pattern
  - Deterministic memory usage throughout boot process
- ✅ **Code Structure**
  - All static subsystem instances in one place (App.cpp:65-113)
  - Clearer code organization
  - Easier to maintain and understand

#### **Benefits**
- ✅ **Memory Model Consistency:** All subsystems follow same pattern
- ✅ **Code Quality:** Cleaner, more maintainable structure
- ✅ **No Functional Changes:** Fully backward compatible
- ✅ **Deterministic:** Objects live for entire program lifetime

#### **Technical Details**
- Moved `static ApiActions s_apiActions` from `initWeb()` to global scope
- Moved `static ApiSettings s_apiSettings` from `initWeb()` to global scope
- Updated usage in `initWeb()` to reference global instances
- No breaking changes - all APIs preserved
- Verified: No linter errors, consistent with other subsystems

- **Zip release:** `Homewind-1.4.29.zip`

---

## [1.4.28] - 2026-01-25

### Changed – Memory Optimization: String Allocations & Boot Fragmentierung Analysis

- **Version:** 1.4.28, **Build ID:** `20260125-220000`
- **Memory Optimization:** Eliminated String allocations in critical paths
- **Documentation:** Comprehensive boot fragmentation analysis

#### **String-Optimierungen**
- ✅ **FirmwareUpdateManager::getStateString()** - Changed from `String` to `const char*` with static buffer
  - Eliminates heap allocation on every call (called multiple times per second)
  - Uses static buffer (32 bytes) instead of String objects
  - Updated all callers: `WebSocketTelemetry`, `ApiActions`
- ✅ **WiFiServiceWML Debug-Prints** - Optimized IP string formatting
  - Changed from `toString().c_str()` to `ipString()` (uses existing static buffer)
  - Eliminates 2 String allocations during WiFi initialization
- ✅ **Impact:** Reduced heap fragmentation from repeated String allocations

#### **Boot-Fragmentierungs-Analyse**
- ✅ **Comprehensive Analysis Document:** `docs/BOOT_FRAGMENTATION_ANALYSIS.md`
  - Deep analysis of boot phases and fragmentation sources
  - 7 optimization concepts with detailed evaluation
  - Recommendations: WebServer Lazy Load, Captive Portal Lazy Load, String Optimization
  - Expected impact: 50-70% fragmentation reduction
- ✅ **Boot-Phasen-Analyse:** `docs/BOOT_PHASES_OPTIMIZATION_ANALYSIS.md`
  - Detailed analysis of each boot phase (PH_CORE, PH_NVS, PH_WIFI, PH_WEB)
  - Identified optimization opportunities
  - ApiActions/ApiSettings should be global static instances

#### **Benefits**
- ✅ **Memory:** Reduced heap fragmentation from String allocations
- ✅ **Performance:** Faster execution (no String object creation overhead)
- ✅ **Documentation:** Comprehensive analysis for future optimizations
- ✅ **No Functional Changes:** Fully backward compatible

#### **Technical Details**
- All String optimizations use static buffers (deterministic memory)
- Arduino IPAddress types properly handled (no toString() calls)
- All changes verified and tested
- Documentation includes implementation proposals for future work

- **Zip release:** `Homewind-1.4.28.zip`

---

## [1.4.27] - 2026-01-25

### Changed – Code Optimization: Duplicate Code Elimination

- **Version:** 1.4.27, **Build ID:** `20260125-212434`
- **Code Deduplication:** Removed all identified code duplicates and legacy APIs
- **Flash Reduction:** ~270-380 bytes saved through consolidation

#### **CRC16-Konsolidierung**
- ✅ Created centralized `Crc16.h/.cpp` utility (namespace `Crc16`)
- ✅ Removed 3 duplicate CRC16-CCITT implementations from:
  - `FanController::calcCRC16()` (removed)
  - `HeartRateSettings::calcCRC16()` (removed)
  - `BLERelayManager::calcCRC16()` (removed)
- ✅ All classes now use `Crc16::calcCRC16()` - single source of truth
- ✅ Flash savings: ~60-80 bytes

#### **Web-Helper Deduplizierung**
- ✅ Created centralized `WebHelpers.h/.cpp` utility (namespace `WebHelpers`)
- ✅ Removed 2 duplicate implementations:
  - `sendMaintenance503()` - now `WebHelpers::sendMaintenance503()`
  - `getStringParam()` - now `WebHelpers::getStringParam()`
- ✅ Both `ApiActions` and `ApiSettings` use shared helpers
- ✅ Flash savings: ~100-150 bytes

#### **Token/ID-Resolve Extraktion**
- ✅ Extracted duplicate token resolution code into `ApiActions::resolveFanToken()`
- ✅ Removed duplicate code from:
  - `handleFanControl()` (was 20 lines)
  - `handleFanRemove()` (was 20 lines)
- ✅ Centralized function handles 8-char ID → 32-char token resolution
- ✅ Flash savings: ~80-100 bytes

#### **Legacy API Entfernung**
- ✅ Removed unused HeapDiagnostics legacy functions:
  - `hwHeapDiagIsReadyCaptured()` (not called anywhere)
  - `hwHeapDiagIsFirstWsCaptured()` (not called anywhere)
- ✅ Replaced by `hwHeapDiagIsMarkerCaptured(Marker)` - modern API
- ✅ Flash savings: ~30-50 bytes

#### **Benefits**
- ✅ **Code Reduction:** ~270-380 bytes Flash saved
- ✅ **Maintainability:** Single source of truth for common functions
- ✅ **Consistency:** All modules use identical implementations
- ✅ **No Functional Changes:** Fully backward compatible

#### **Technical Details**
- All optimizations verified against original code
- No breaking changes - all APIs preserved
- Feature gates respected (`HW_ENABLE_FANS`, `HW_ENABLE_BLE`, etc.)
- Documentation: `docs/ANALYSE_VERIFIKATION.md`, `docs/OPTIMIERUNGEN_UMGESETZT.md`

- **Zip release:** `Homewind-1.4.27.zip`

---

## [1.4.26] - 2026-01-25

### Changed – Code Quality: Centralized HTML Escaping

- **Version:** 1.4.26, **Build ID:** `20260125-194056`
- **Code Deduplication:** Centralized `escapeHtml` utility function
- **Code Reduction:** ~20 lines removed (3 duplicate implementations eliminated)

#### **HTML Escaping Centralization**
- ✅ Created global `window.escapeHtml()` utility function
- ✅ Removed duplicate `escapeHtml` implementations from:
  - `window.showErrorModal` (was local function)
  - `FirmwareUpdate` module (was private function)
  - `BLESensorManager` module (was local const)
- ✅ Updated all 14 usages to use centralized `window.escapeHtml()`
- ✅ Improved maintainability: Single source of truth for XSS protection

#### **Benefits**
- ✅ **Code Reduction:** ~20 lines eliminated
- ✅ **Maintainability:** One function to maintain instead of three
- ✅ **Consistency:** All modules use identical HTML escaping logic
- ✅ **XSS Protection:** Centralized security function

#### **Technical Details**
- Function defined globally as `window.escapeHtml` (accessible to all modules)
- Escapes: `&`, `<`, `>`, `"`, `'` to HTML entities
- Returns empty string for non-string inputs
- Fully backward compatible (no functional changes)

- **Zip release:** `Homewind-1.4.26.zip`

---

## [1.4.25] - 2026-01-25

### Changed – Major WebUI Refactoring & Code Quality Improvements

- **Version:** 1.4.25, **Build ID:** `20260125-145456`
- **WebUI Refactoring:** Comprehensive code cleanup and optimization of `app.js` (5215 → 5200 lines)
- **Code Reduction:** ~254 lines of code eliminated through deduplication and optimization
- **Performance:** Improved DOM query caching, input debouncing, and error handling patterns

#### **Phase 1: Code Deduplication & Cleanup**
- ✅ Removed unused `i8()` function
- ✅ Removed deprecated firmware callbacks (`onFirmwareSearchResult`, `onFirmwareDownloadProgress`)
- ✅ Consolidated Heart Rate callbacks (87 → 30 lines, removed legacy WSClient API)
- ✅ Unified Token Validation (3 functions → 1 flexible function with options)
- ✅ Simplified redundant API parameters (removed duplicate `id`/`name`, `control`/`controlState`)

#### **Phase 2: Error Handling & Performance**
- ✅ Created `window.showErrorModal()` utility function (replaced 6 duplicate error modal patterns)
- ✅ Optimized DOM queries (cached HR elements in fan animation system)
- ✅ Added input debouncing (150ms for token validation, 80ms for scroll events)
- ✅ Improved performance: ~130 lines reduced, better runtime efficiency

#### **Phase 3: Code Quality & Maintainability**
- ✅ FirmwareUpdate now uses `ApiV1` directly (removed wrapper indirection)
- ✅ Extracted Magic Numbers to `window.TIMING` constants object
- ✅ Memory leak prevention (ESC key handler stored for cleanup)
- ✅ Self-documenting code with named constants

#### **Build Results**
- **app.js:** 189,585 bytes → 20,003 bytes (87.8% reduction after GZIP)
- **Total embedded:** 27,732 bytes (87.8% reduction from original)
- **Build hash:** `dd6d96e4`

#### **Compatibility**
- ✅ Fully backward compatible with Homewind
- ✅ All public APIs preserved (`window.ApiV1`, `window.AppModal`, etc.)
- ✅ All Arduino callbacks maintained
- ✅ WebSocket protocol unchanged

#### **Documentation**
- Added `APP_JS_REFACTORING_ANALYSIS.md` - Comprehensive analysis document
- Added `REFACTORING_IMPLEMENTATION_LOG.md` - Detailed implementation log

- **Zip release:** `Homewind-1.4.25.zip`

---

## [1.4.24] - 2026-01-25

### Changed – Release 1.4.24

- **Version:** 1.4.24, **Build ID:** `20260125-135954`
- WebUI rebuild (build_webui.py); Device Restart button uses `btn-cta` class
- Zip release: `Homewind-1.4.24.zip`

---

## [1.4.23] - 2026-01-25

### Fixed – Device Restart & Firmware Update UI

#### **Device Restart – False "Device Restart Failed"**
- When the device restarts, the TCP connection closes before the client receives the full HTTP response. The UI previously treated this as a failure and showed "Device Restart Failed" even though the device rebooted successfully.
- **Fix:** Differentiate HTTP errors (4xx/5xx) from connection drops. On connection drop (e.g. "Load failed"), treat as "restart in progress", show "Device Restarting", and start reboot monitoring. Only show "Device Restart Failed" on explicit HTTP errors (e.g. 503).

#### **Firmware Update – Progress Bar, Installing Modal, Modal Close**
- **Progress bar:** Progress was set to `DOWNLOADING` only after the download HTTP call succeeded. WebSocket `FIRMWARE_PROGRESS` frames can arrive earlier, so early updates were ignored and the bar appeared to jump or stick.
- **Fix:** Set `DOWNLOADING` and open the download modal **before** the HTTP call. All WebSocket progress updates from 0% are now applied.
- **Installing modal:** The "Installing" phase was skipped (ESP32-OTA goes straight to Restarting). Users saw no "Installing" step.
- **Fix:** At 100% (or `handleDownloadComplete`), show "Installing Firmware" modal for ~1.5s, then "Restarting Device" and reboot monitoring.
- **Modal not closing on restart:** Reboot detection used `params.state === "idle" || params.state === "unavailable" || params.state`. The latter matched any truthy state (e.g. `installing`, `downloading`), so success could be detected too early and behaviour was inconsistent.
- **Fix:** Only treat `state === "idle"` or `state === "unavailable"` as "device back". Modal close + reload only then.

#### **Shared Reboot Monitoring**
- Firmware Update (RESTARTING) and Device Restart / WiFi Reset / Factory Reset now use a single `window.startRebootMonitoring` helper. Same polling, same "Reboot Taking Longer" modal, less duplication.

### Added – Firmware Update Robustness (WebSocket Disconnect During OTA)

#### **P1: HTTP Status Polling During Update**
- WebSocket often disconnects during OTA (device busy). Progress and phase transitions depended only on WS, so the UI could stick at e.g. 66% and never show Installing or close.
- **Fix:** While in `DOWNLOADING`, poll `GET /api/v1/action/firmware/status` every 2.5s. Use `progress` for the progress bar and `state` for phase transitions (download complete → Installing → Restarting; `idle`/`unavailable` → close + reload). Works even when WS is down.

#### **P2: WS Disconnect → Ensure Polling**
- On WebSocket `onclose`, if the firmware flow is in `DOWNLOADING`, call `ensureStatusPollingWhenDownloading`. This starts or restores HTTP status polling immediately, so we don’t rely on reconnect during the update.

### Technical Notes
- **Build ID:** `20260125-120000`
- **Docs:** `FIRMWARE_UPDATE_UI_FIXES.md`, `FIRMWARE_UPDATE_WS_DISCONNECT_SOLUTIONS.md`

---

## [1.4.22] - 2026-01-24

### Added - Fan Error Diagnostics and Auto-Recovery

#### **Fan Status Logging:**
- Added detailed fan status logging to heap diagnostics
- Shows `ready`, `state` (ACTIVE/INACTIVE/ERROR), `error` (OK/TIMEOUT/WRONG_IP/DECRYPT_FAIL/INVALID_RESP), and `token` prefix for each discovered fan
- Logs appear every 30 seconds with heap status, making it easy to identify which fan has issues

#### **Auto-Recovery on ERROR State:**
- When a fan in ERROR state is activated via UI, system now automatically attempts handshake to reconnect
- Handshake retry with 3 second timeout when fan is enabled while in ERROR state
- Success/failure is logged for debugging

#### **Benefits:**
- ✅ **Better diagnostics**: Can immediately see which fan has ERROR state and what error occurred
- ✅ **User-friendly recovery**: Clicking on ERROR fan in UI automatically attempts reconnection
- ✅ **Reduced manual intervention**: No need to restart discovery or manually trigger handshake

#### **Technical Details:**
- Fan status logging added to `HeapDiagnostics::hwHeapDiagRuntimeTick()` (lines 197-231)
- Handshake retry logic added to `FanController::setFanControlState()` (lines 402-434)
- Uses `SmartMiFanAsync.handshake()` which automatically updates `ready` and `lastError` in discovered fan array

---

## [1.4.21] - 2026-01-24

### Fixed - MAC Address Byte Order

#### **Problem:**
After sensor connection, `BikeSensorServerGetSensorMac()` returned MAC addresses in reversed byte order (e.g., "97:56:EE:C3:13:F0" instead of "F0:13:C3:EE:56:97"), causing incorrect MAC addresses to be stored in NVS.

#### **Root Cause:**
`NimBLEAddress::getVal()` returns MAC address bytes in reverse order (Little-Endian BLE format), but `updateSensorMacFromAddress()` in BluetoothBikeSensorServer was copying them directly without reversing.

#### **Solution:**
- Updated to `BluetoothBikeSensorServer` v2.2.15.4
- `updateSensorMacFromAddress()` now reverses bytes when copying from `NimBLEAddress::getVal()`
- MAC addresses are now stored in Big-Endian format (standard MAC format)

#### **Impact:**
- ✅ `BikeSensorServerGetSensorMac()` returns correct MAC addresses
- ✅ MAC addresses stored in NVS after connection are correct
- ✅ Consistent MAC address format throughout the system
- ⚠️ **Migration:** Existing NVS entries with reversed MACs need to be cleared or re-saved via discovery

#### **Technical Details:**
- `NimBLEAddress::getVal()` returns bytes in Little-Endian BLE format
- `NimBLEAddress::toString()` correctly formats bytes in Big-Endian format (used in Discovery)
- `updateSensorMacFromAddress()` now reverses bytes: `sensor.mac[i] = mac[5 - i]`

---

## [1.4.20] - 2026-01-24

### Changed - Discovery Flow Optimization (Index-Based Selection)

#### **What Changed:**
Discovery flow optimized to use index-based sensor selection instead of sending all sensor data (Name, MAC, Type, AddrType) to UI and back.

#### **New Flow:**
1. **Discovery → UI**: Only sends `[index:uint8][name_len:uint8][name:bytes]` (54% bandwidth reduction)
2. **UI → Backend**: Only sends `index:uint8` (or `-1` for cancel) instead of full sensor data
3. **Backend Resolution**: Backend resolves full sensor data (MAC, Type, AddrType) from discovery cache using `BikeSensorServerGetSensor(index)`

#### **Benefits:**
- ✅ **54% bandwidth reduction**: From ~240 bytes to ~111 bytes for 5 sensors
- ✅ **Single source of truth**: Discovery cache stays on Arduino, no data duplication
- ✅ **Error prevention**: UI cannot send invalid MAC addresses (doesn't have them)
- ✅ **Simpler code**: No data duplication between UI and backend
- ✅ **Less memory**: UI stores only index + name instead of full sensor objects

#### **Technical Changes:**
- **WebSocket Frame Format**: `DISCOVERY_RESULTS` now sends only `[index][name]` per sensor
- **API Endpoint**: `/api/v1/action/sensor/set` now accepts `index` parameter instead of `name/type/mac`
- **UI Selection**: `saveSelectedSensor()` sends only index to backend
- **Backend Resolution**: `handleSensorSet()` resolves full data from discovery cache via `BikeSensorServerGetSensor(index)`

#### **Breaking Changes:**
- **WebSocket Protocol**: `DISCOVERY_RESULTS` frame format changed (internal system, no external consumers)
- **API Endpoint**: `/api/v1/action/sensor/set` parameter changed from `name/type/mac` to `index`

#### **Migration:**
- No data migration needed (NVS format unchanged)
- UI and backend must be updated simultaneously (internal system)

### Technical Notes
- Build ID: `20260124-180000` (serial number format: YYYYMMDD-HHMMSS)
- Discovery cache persists until new discovery completes or system reboot
- Index validation: Backend validates `index < BikeSensorServerGetSensorCount()` before resolving

---

## [1.4.19] - 2026-01-24

### Fixed
- **MAC Address Byte Order**: Fixed MAC address storage and connection issues
  - Updated to use `BluetoothBikeSensorServer` v2.2.15.2 with corrected MAC byte order
  - `BikeSensorServerGetSensor()` now returns raw MAC bytes correctly
  - `formatSensorMac()` in library now outputs bytes in correct order (mac[0]..mac[5])
  - MAC addresses stored in NVS now match standard format (e.g., "24:ac:ac:0d:8a:93")
  - Sensor connections now work reliably with correct MAC addresses

### Changed
- **BluetoothBikeSensorServer Integration**: Updated to v2.2.15.2
  - `BikeSensorServerGetSensor()` signature changed: returns `uint8_t mac[6]` instead of `char* mac`
  - `BLERelayManager::getDiscoveryResults()` updated to format MAC bytes inline using `snprintf()`
  - No new conversion functions added (as requested)

### Technical Notes
- Build ID: `20260124-171630` (serial number format: YYYYMMDD-HHMMSS)
- ⚠️ **Migration:** Existing NVS entries with reversed MAC addresses need to be cleared or re-saved via discovery
- MAC addresses are stored as strings in NVS (`char[18]`), formatted from raw bytes when needed

---

## [1.4.18] - 2026-01-24

### Added
- **BLE Address Type Support**: Full support for BLE address types (Public/Random) in sensor connections
  - New `addrType` field in sensor configuration (0=Public, 1=Random, -1=Unknown/auto-detect)
  - `BikeSensorServerAddSensorByMac()` now requires `addrType` parameter for reliable MAC-direct connections
  - Address type extracted from discovery results and stored in NVS
  - Frontend WebUI updated to display and send `addrType` during sensor setup
  - WebSocket `DISCOVERY_RESULTS` frame extended with `addrType` field

### Changed
- **NVS Schema Migration**: Sensor configuration NVS schema updated from version 1 to version 2
  - `NVSSensorEntry` now includes `int8_t addrType` field
  - `NVSSensorData` version incremented to 2 (was 1)
  - Structure size: 268 bytes → 270 bytes (with `#pragma pack(push, 1)`)
  - Old NVS data is overwritten on first save (no backward-compatible migration)
- **BLERelayManager**: Updated to use `BBS_MODE_MAC` exclusively for MAC-based sensor connections
  - All sensor connections now use `BikeSensorServerAddSensorByMac()` with `addrType`
  - `DesiredSensorTarget`, `AppliedSensorState`, and `SensorConfig` structures extended with `addrType`
  - `getDiscoveryResults()` parses `addrType` from `BikeSensorServerListSensors(LIST_FORMAT_FULL)` output
- **WebSocket Protocol**: `DISCOVERY_RESULTS` frame format updated
  - Format: `[name_len:uint8][name:bytes][type:uint8][mac_len:uint8][mac:bytes][addrType:int8]`
  - Frontend parser updated to read `addrType` from frame
- **API Actions**: `handleSensorSet()` now accepts `addrType` parameter (from HTTP request)
  - Supports both `addrType` and `addrtype` parameter names (case-insensitive)

### Technical Notes
- Build ID: `20260124-011052` (serial number format: YYYYMMDD-HHMMSS)
- Address type is critical for reliable BLE connections, especially with Random addresses
- Migration overwrites old NVS data as requested (no backward compatibility needed)

---

## [1.4.17] - 2026-01-21

### Added
- **WebSocket Client Limit**: Server-side max clients configurable via `HW_WEBSOCKET_MAX_CLIENTS`
  - Default limit set to 2 in `Config.h`
  - Excess clients are rejected on connect to prevent overlap fragmentation

---

## [1.4.16] - 2026-01-21

### Fixed
- **WebSocket Overlap**: Prevents parallel connections during reconnects
  - Client now blocks new WS while old socket is `CLOSING` and clears `ws` on close
  - Staged snapshot connect now runs only when the first client connects

---

## [1.4.15] - 2026-01-21

### Added
- **Telemetry Refresh Endpoint**: New `POST /api/v1/action/telemetry/refresh` triggers immediate snapshot updates
  - Marks `SYSTEM_STATUS`, `SENSORS_SNAPSHOT`, `FANS_SNAPSHOT`, `FIRMWARE_VERSION`, and `HEART_RATE_SETTINGS`
  - Allows UI to request a fresh snapshot after load without waiting for the 30s interval

### Changed
- **WebUI Telemetry Refresh**: UI now requests a refresh on WebSocket connect
  - Refresh is retried when WebSocket reconnects
  - Prevents missed first snapshots after page reloads or reconnects

---

## [1.4.14] - 2026-01-20

### Fixed
- **Firmware Update Reboot Monitoring**: Fixed WebUI not reloading after firmware update and restart
  - `startRebootMonitoringForRestart()` now uses `/api/v1/action/firmware/status` instead of `/api/v1/system/info`
  - The firmware status endpoint is whitelisted during maintenance mode, allowing detection of device restart
  - Previously `/api/v1/system/info` returned 503 during OTA maintenance mode, preventing automatic page reload
  - Response parsing added to handle `state=idle` or `state=unavailable` from firmware status endpoint

---

## [1.4.13] - 2026-01-20

### Fixed
- **Heap Diagnostics BLE Scan Status**: Fixed incorrect scan status in heap diagnostics log
  - Changed from `isDiscoveryActive()` to `BikeSensorServerIsScanning()` from BluetoothBikeSensorServer library
  - Now correctly shows server-mode scan status (reconnect scans)
  - Previously showed `Scan=N` even when server-mode scan was active for reconnecting sensors

---

## [1.4.12] - 2026-01-20

### Changed
- **WebSocket Optimization**: Reduced frame buffer size from 1024 to 512 bytes
  - Saves 512 bytes RAM per WebSocketTelemetry instance
  - Largest frame is ~200 bytes, 512 bytes is sufficient
- **WebSocket Frame Bug Fix**: Fixed SENSOR_CONN_STATE sending incorrect sensor
  - Changed from SENSOR_CONN_STATE to SENSORS_SNAPSHOT in BLERelayManager
  - Now correctly sends all sensors instead of just the first one
- **Heart Rate Settings via WebSocket**: Removed HTTP GET endpoint for heart rate settings
  - Settings now sent via WebSocket HEART_RATE_SETTINGS frame (0x0B)
  - Reduces HTTP overhead (~250-350 bytes → 5 bytes WebSocket frame)
  - Consistent with other live-update data
- **Debug Logging**: Added granular control for FanHRAdapter verbose logs
  - New config: `HW_DEBUG_FANHR` (default: 0, disabled)
  - HR samples and speed calculation logs now gated separately
  - Reduces Serial output noise in production while keeping important state changes
- **Heap Diagnostics**: Added BLE scanning status to heap diagnostics log
  - Format: `[Heap] STATUS: WS=X, BLE=X/Y, Scan=Y/N, Discovery=Z, Fans=X/Y`
  - Shows if BLE discovery is actively scanning

### Removed
- **Legacy Migration Code**: Removed all legacy NVS migration code
  - Removed `migrateFromLegacy()` from BLERelayManager, FanController, HeartRateSettings
  - Removed `NVS_KEY_LEGACY` constants
  - Product not in production yet, migration code not needed
  - Simplified codebase (~340 lines removed)

---

## [1.4.10] - 2026-01-20

### Fixed
- **HR Min/Max Display Bug**: Fixed incorrect element IDs in WebSocket handler
  - Changed `hr-min-display`/`hr-max-display` to `hr-min-value`/`hr-max-value`
  - HR Min/Max values now correctly displayed on page load
- **WebSocket HEART_RATE_SETTINGS Frame**: Fixed frame not being sent on connect
  - `markDirty()` and `flushFrame()` now support Frame ID 11 (was limited to 1-10)
  - `HEART_RATE_SETTINGS` frame is now properly marked dirty and sent on WebSocket connect
  - HR Min/Max values are now automatically sent to clients on connection

### Changed
- **Code Optimization**: Removed all debug console output from production build
  - Removed 76 console.log/warn/error calls
  - Removed build info console log
  - Reduced app.js size: 186,288 bytes → 179,682 bytes raw (~6.6 KB reduction)
  - Reduced gzipped size: 43,338 bytes → 41,963 bytes (~1.4 KB reduction)
- **Code Cleanup**: Removed obsolete commented Arduino example code
  - Removed 18 lines of outdated HTTP-based firmware update example code
  - Code now reflects WebSocket-based implementation

---

## [1.4.9] - 2026-01-20

### Changed
- **WebUI Build**: Updated build hash and regenerated PROGMEM headers
  - Build hash: `519e09d9` (updated from `386ebdd9`)
  - Optimized app.js size: 186,288 bytes raw (reduced from 187,444 bytes)
  - All WebUI assets recompiled with latest fan animation changes

---

## [1.4.8] - 2026-01-20

### Added
- **Fan Speed Animation**: Real-time visual feedback for fan operation
  - SVG-based fan blade rotation animation
  - Animation speed corresponds to calculated fan speed (0-100%)
  - Speed calculation based on current HR and min/max HR settings
  - Linear interpolation: `speed = (currentHR - minHR) / (maxHR - minHR) * 100`
  - Animation only runs when fan toggle is ACTIVE and calculated speed > 0
  - Smooth acceleration/deceleration transitions (400°/s² accel, 300°/s² decel)
  - Maximum rotation speed: 240°/s at 100% fan speed

### Changed
- **Fan SVG**: Replaced background image with embedded SVG (`fanC.svg`)
  - New SVG design with improved visual clarity
  - ViewBox: `0 0 114 114` (optimized size)
  - Rotating elements grouped in `<g>` tag with unique IDs per fan
  - Static elements (circles, gradients) remain fixed during animation
  - Rotation center: `(57, 57)` - center of SVG viewBox

### Technical Notes
- Animation uses `requestAnimationFrame` for smooth 60fps updates
- Animation loop runs continuously while fans exist (reacts to HR/toggle changes)
- Fan speed calculated from frontend HR values (no additional WebSocket data needed)
- CSS: Removed `background: var(--fan-image-data)` from `.fan-art`
- CSS: Added styling for embedded SVG and fan blade elements
- Animation state tracked per fan (angle, speed, targetSpeed)
- Automatic animation start on fan card creation, HR changes, and toggle state changes

---

## [1.4.7] - 2026-01-20

### Changed
- **Reset Settings Modal**: Redesigned with separate reset options
  - Modal now displays 3 buttons vertically (full width)
  - **Wifi Reset**: Clears WiFi configuration and restarts device
  - **Factory Reset**: Clears all settings and restarts device
  - **Cancel**: Closes modal without action
  - Buttons use danger styling for reset actions, tertiary for cancel

### Added
- **Wifi Reset Functionality**: New API endpoint `/api/wifi-reset`
  - Resets WiFi configuration only
  - Device restarts after reset
  - Reboot monitoring waits for device to come back online
- **Factory Reset Functionality**: New API endpoint `/api/factory-reset`
  - Resets all settings (WiFi + stored settings)
  - Device restarts after reset
  - Reboot monitoring waits for device to come back online
- **Reboot Monitoring**: Automatic device restart detection
  - Polls `/api/v1/system/info` every 2 seconds after reset
  - Maximum wait time: 60 seconds (30 attempts)
  - On success: Closes modal and reloads UI automatically
  - On timeout: Shows manual reload option
  - Similar behavior to firmware update restart monitoring

### Technical Notes
- Reset operations now show loading modal during API call
- Success modal shows while device restarts in background
- UI automatically reloads when device is back online
- CSS: Added `.app-modal-footer-vertical` class for vertical button layout
- Reset buttons are disabled during reset operation (`actions: false`)

---

## [1.4.6] - 2026-01-19

### Fixed
- **BLERelayManager Heap Fragmentation**: Critical fixes for background heap drift caused by BLE subsystem
  
  **Root Cause Analysis**:
  - With `HW_ENABLE_BLE=0`: Zero heap drift over 30+ minutes
  - With `HW_ENABLE_BLE=1`: ~3-7KB drift over 10-15 minutes even without connected sensors
  - Problem traced to `SensorConfig` using `String` members, not the BluetoothBikeSensorServer library
  
  **Fix 1: SensorConfig converted to fixed buffers**
  - `SensorConfig.name`: `String` → `char[64]` (BLE_SENSOR_NAME_MAX)
  - `SensorConfig.type`: `String` → `char[4]` ("HR", "CSC", "PWR")
  - `SensorConfig.mac`: `String` → `char[18]` (MAC address format)
  - Added `setName()`, `setType()`, `setMac()` helper methods
  
  **Fix 2: _discoveryType converted to fixed buffer**
  - `String _discoveryType` → `char _discoveryType[4]`
  - Eliminates heap allocation during discovery start/stop cycles
  
  **Fix 3: MAC update optimization**
  - Only call `setMac()` + `saveConfigToNVS()` when MAC actually changed
  - Previously: saved to NVS on EVERY connect, even with same MAC
  - Reduces heap churn from String operations and NVS writes
  
  **Code changes**:
  - All `.c_str()` calls replaced with direct `char[]` access
  - All `.length()` calls replaced with `strlen()`
  - All `== name` comparisons replaced with `strcmp(..., name) == 0`
  - Constructor initializes `_discoveryType[0] = '\0'`

### Technical Notes
- BLE init cost: ~65KB (expected, NimBLE stack)
- Background drift with fixes: should be <500 bytes/hour
- String operations were causing repeated heap fragmentation in:
  - `setConfiguredSensor()` called on discovery add
  - `onSensorConnected()` MAC update path
  - `loadConfigFromNVS()` / `saveConfigToNVS()` paths

---

## [1.4.5] - 2026-01-19

### Fixed
- **WebSocket Heap Fragmentation**: Major heap stability improvements for WS connect/disconnect cycles
  - **Root Cause**: WS reconnects caused TCP buffer allocations that fragmented heap
    - First WS connect: `largest` dropped ~4KB (65,524 → 55,284)
    - Third WS connect: `largest` dropped ~10KB, frag jumped 39% → 48%
  
  - **Fix 1: loopFlush() early return when no clients**
    - When `ws_clients == 0`: skip all markDirty, clear pending dirtyFlags
    - Heap can "rest" when no one is watching
  
  - **Fix 2: Staged connect - spread heavy snapshots**
    - On connect: only send SYSTEM_STATUS + FIRMWARE_VERSION immediately
    - SENSORS_SNAPSHOT: delayed 150ms
    - FANS_SNAPSHOT: delayed 300ms
    - Reduces TCP buffer allocation burst
  
  - **Fix 3: markDirty() skips when no clients**
    - External code (BLERelayManager, FanController) calling `markDirty()` is ignored when no WS clients
    - Prevents unnecessary state tracking

### Technical Analysis (from heap diagnostics log)
```
Phase A (WS=0):     drift=1.3KB over 2min → normal settling
Phase B (WS=1):     largest=65,524 → frag=41%
Phase C (reconnect): largest=55,284 → frag=48% ← FRAGMENTATION!
```
- Discovery=0, dirty=0x0000 during drift → confirmed: not BLE, not Discovery
- Problem is WS/TCP buffering during connect + snapshot building

---

## [1.4.2] - 2026-01-18

### Changed
- **Heap Fragmentation Fixes**: Converted dynamic `String` fields to fixed-size `char[]` buffers
  - `FanConfig.token`: `String` → `char[33]` (32 hex + null)
  - `DiscoveredSensor`: `String name/type/mac` → `char name[64]/type[4]/mac[18]`
  - `SensorInfo`: `String name/type/mac` → `char name[64]/type[4]/mac[18]`
  - Added helper methods `setName()`, `setType()`, `setMac()`, `tokenEquals()` for safe buffer operations

### Fixed
- **Memory Fragmentation**: Eliminated repeated heap allocations in BLE Discovery and Telemetry hot paths
  - Previously: Each discovery cycle created variable-size String objects → heap fragmentation
  - Now: Fixed buffers with `strncpy()` → zero heap allocations in telemetry loops
  - Expected result: `ESP.getMaxAllocHeap()` stays stable over time
  
- **Header Definition Order**: Moved `BLE_SENSOR_NAME_MAX` constant before struct definitions that use it
  - Fixes compilation error: `'BLE_SENSOR_NAME_MAX' was not declared in this scope`

### Technical Notes
- Discovery/Snapshot paths now use direct buffer writes instead of String operations
- `FanConfig` comparison uses `strcasecmp()` for case-insensitive token matching
- Internal `SensorConfig` in BLERelayManager still uses String (low-frequency, boot-time only)

---

## [1.4.4] - 2026-01-19

### Added
- **HeapDiagnostics Marker System**: Clear separation of Boot vs. Background-Init vs. Runtime drift
  - **Markers (one-time):**
    - `BOOT_RAW` - Very start of setup() after Serial
    - `READY_BASELINE` - Entry to PH_RUNNING, before background init
    - `BLE_READY` - After BLERelayManager fully initialized
    - `FANS_CONNECTED` - After SmartConnect + Handshake completes
    - `POST_CTRL_DONE` - After POST-CONNECTION CONTROL SEQUENCE COMPLETE
    - `FIRST_WS_CLIENT` - First WebSocket client connected
  - **Marker (continuous):**
    - `RUNTIME_TICK` - Every 30s (fixed interval, not triggered by heap changes)
  - **Per-marker data:** `free_8bit`, `largest_8bit`, `free_internal`, `largest_internal`, `frag%`, `uptime_ms`
  - **Operational Status in RUNTIME_TICK:**
    - WebSocket client count
    - BLE sensors connected/configured
    - Discovery results count
    - Fans connected/configured
  - **Delta Analysis:**
    - Boot cost: `READY_BASELINE - BOOT_RAW`
    - BLE init cost: `BLE_READY - READY_BASELINE`
    - Fans init cost: `FANS_CONNECTED - BLE_READY`
    - Background init total: `FANS_CONNECTED - READY_BASELINE`
    - Runtime drift: `CURRENT - FANS_CONNECTED`

- **BLERelayManager getters:** `getConfiguredSensorCount()`, `getConnectedSensorCount()`, `getLastDiscoveryCount()`
- **FanController getter:** `getConnectedFanCount()`
- **WebSocketTelemetry getter:** `getClientCount()`

### Changed
- **Serial 'h' Command**: Now displays all markers in a table format with delta analysis
- **All marker logs**: Now include timestamp `@HH:MM:SS`
- **Config.h**: Added `HW_HEAP_DIAG_TICK_INTERVAL_MS` (30s, default)
- **FanController.cpp**: Calls `hwHeapDiagCaptureFansConnected()` and `hwHeapDiagCapturePostCtrlDone()`
- **App.cpp**: Calls `hwHeapDiagCaptureBleReady()` after BLE initialization; runtime tick moved here

### Technical Notes
- Each marker fires only once (bool guard)
- `RUNTIME_TICK` only logs if: time threshold exceeded OR heap changed significantly
- Internal RAM metrics via `heap_caps_get_free_size(MALLOC_CAP_INTERNAL)`
- No String usage, no dynamic allocations

---

## [1.4.3] - 2026-01-19

### Added
- **Telemetry Diagnostics (compile-time)**: Minimal-invasive debug signals from `WebSocketTelemetry::loopFlush()`
  - Per flush (when frames are sent): `FreeHeap`, `LargestBlock`, WebSocket client count
  - Every 60s: `dirtyFlags` (hex) and a bitmask of frames actually built in the interval
  - No `String`, no dynamic allocation; gated by `HW_ENABLE_TELEMETRY_DIAG`
  - Optional frame-name list via `HW_TELEMETRY_DIAG_PRINT_FRAME_LIST`

---

## [1.4.1] - 2026-01-18

### Added
- **Serial Debug Commands**: Type commands via Serial Monitor for runtime diagnostics
  - `h` - Heap info (Initial, Free, Used since boot, Fragmentation%)
  - `s` - System status (Version, Uptime, WiFi state)
  - `?` - Help
  - Controlled via `HW_ENABLE_SERIAL_COMMANDS` in Config.h (default: enabled)
  
- **Boot Heap Tracking**: Captures initial heap at boot for memory leak detection
  - "Used since boot" shows delta between initial and current heap
  - Helps identify gradual memory leaks over time

### Changed
- **WebSocket SYSTEM_STATUS Frame**: Removed WiFi RSSI and wifiConnected fields
  - Frame size reduced from 14 to 12 bytes
  - These fields were sent but never displayed in UI
  - Serial command `h` provides better heap diagnostics

### Fixed
- **GitFirmwareUpdate Logging**: Simplified error logging (removed WiFi.RSSI, kept FreeHeap)
  - Removed dependency on WiFi.h in GitFirmwareUpdate library

---

## [1.4.0] - 2026-01-18

### Added
- **Dual WiFi Backend Architecture**: Compile-time selection between two WiFi modes
  - `HW_DEV_MODE=1` (Default): Fixed credentials via `WiFiService` (fast dev builds)
  - `HW_DEV_MODE=0` (Production): Captive Portal via `wifiMangerLite` (user provisioning)
  
- **WiFiServiceWML**: New WiFi backend using `wifiMangerLite` library
  - Captive Portal at `/wml/setup` for WiFi configuration
  - NVS-based credential storage (no hardcoded SSID/passwords)
  - Automatic AP mode on first boot or missing credentials
  - Event-driven state management
  
- **Two-Level Connectivity Model**:
  - **Level A (Setup ready)**: AP *or* STA → WebUI accessible
  - **Level B (Operational)**: STA only → BLE/Fans/OTA enabled
  - `SystemState::isStationOnline()` for Level B checks
  
- **Smart Root Dispatch**: `/` redirects to Portal setup in AP-only mode, shows Homewind UI when STA connected

### Changed
- **Config.h**: New `HW_DEV_MODE`, `HW_WIFI_BACKEND_FIXED`, `HW_WIFI_BACKEND_WML` flags
- **App.cpp**: Deferred BLE/Fans/OTA initialization until STA connected (Level B gate)
- **WebServer.cpp**: Root route dispatch based on connection state
- **SystemState**: Added `setStationOnline()`/`isStationOnline()` for Level B tracking

### Fixed
- **WiFi Pre-Init for WebServer**: `WiFi.mode(WIFI_AP_STA)` must be called before `ESPAsyncWebServer` starts
  - Without this, FreeRTOS semaphore assertions fail (`xQueueSemaphoreTake`)
  - WML backend now pre-initializes WiFi hardware in `initWiFi()` before WebServer creation

### Security
- **No hardcoded credentials in Production**: Credentials stored in NVS, set via Captive Portal

### Technical Notes
- **Boot Order (WML)**: WiFi hardware init → WebServer → WiFiManagerLite/Portal
- **Feature Gates**: `WiFiService` only compiled with `HW_WIFI_BACKEND_FIXED`, `WiFiServiceWML` only with `HW_WIFI_BACKEND_WML`

---

## [1.3.3] - 2026-01-16

### Fixed
- **ESP32-OTA UI Flow**: Fixed firmware update error screen appearing after successful download
  - ESP32-OTA has no separate "Install" step - installation happens during download, device reboots automatically
  - Removed unnecessary `startFirmwareInstallation()` API call that caused 400 errors
  - State flow now: `DOWNLOADING` → `RESTARTING` (skips `INSTALLING`)
  - Added `startRebootMonitoringForRestart()` to detect device reboot and auto-reload page

### Changed
- **State Machine**: `handleDownloadProgress(100%)` now triggers `openRestarting()` instead of `openInstallation()`
- **Reboot Detection**: Polls `/api/v1/system/info` every 2s after download, auto-reloads when device responds
- **Timeout Handling**: Shows "Reload Page" button after 60s if device doesn't respond

---

## [1.3.2] - 2026-01-16

### Changed
- **API Consolidation**: Firmware actions now use `ApiV1` (Single Source of Truth)
  - `window.searchFirmware()` etc. are now aliases to `ApiV1.firmware*()`
  - Removed redundant `FW_API` endpoint definitions (except `status` for reboot detection)
  - Direct callback routing: WS frames → `FirmwareUpdate.handle*()` (no intermediate callbacks)
  - Legacy `window.onFirmware*` callbacks marked as `@deprecated`
  
- **WebSocket Reconnect Protection**: Prevents reconnect-storms
  - `connectWS()` now checks if `reconnectTimer` is active before connecting
  - `visibilitychange` handler only reconnects if `ws.readyState === CLOSED`
  - **Impact:** Stable behavior when tab is backgrounded/foregrounded repeatedly

### Improved
- **app.js size reduced**: -7.7 KB raw since 1.3.0 (167 KB → 160 KB)

---

## [1.3.1] - 2026-01-16

### Fixed
- **Firmware Update `hasUpdate` Bug**: WebSocket incorrectly sent `hasUpdate: true` when remote version was older than current version (based on `remoteVersion.length() > 0` instead of state)
- **Firmware Version Not Displayed in UI**: `buildFirmwareVersion()` was a stub returning 0, version was never sent to WebUI. Now sends `BuildInfo::getVersion()` on WebSocket connect
- **Firmware Update URL Typo**: Fixed `lastest.json` → `latest.json` in Config.h

### Changed
- **WebSocket Initial State**: `FIRMWARE_VERSION` frame now included in initial snapshot on client connect
- **Firmware Update Architecture**: Eliminated HTTP polling for search/download progress
  - Removed `pollSearchStatus()` and `pollDownloadProgress()` (~130 lines)
  - `FIRMWARE_PROGRESS` frame now sent via WebSocket during download
  - `buildFirmwareProgress()` implemented (was stub)
  - **Impact:** -6KB app.js, no more 500ms HTTP polling, reduced ESP32 load

---

## [1.3.0] - 2026-01-12

### Changed
- **Static Subsystem Instances (Stufe 3)**: All subsystems now use static allocation instead of `new`
  - SettingsStore, WiFiService, WebServerManager, WebSocketTelemetry
  - BLERelayManager, FanController, FanHRAdapter, HeartRateSettings, FirmwareUpdateManager
  - **Impact:** Deterministic memory layout, zero heap fragmentation from subsystem lifecycle
  
- **Consistent ready() API**: All subsystem classes now have `ready()` method for graceful degradation
  - SettingsStore, WebServerManager, WebSocketTelemetry, HeartRateSettings

- **Request Handler Heap Optimization**: Eliminated `substring()` allocations in fan ID resolution
  - Uses `strncasecmp()` for 8-char ID matching (no temporary String objects)

### Documentation
- Updated App.cpp with memory model documentation

---

## [1.2.1] - 2026-01-12

### Fixed
- **Fan Card Duplicate Bug**: Fixed race condition where adding a fan could create duplicate cards when WebSocket FANS_SNAPSHOT arrived before HTTP response completed
- **Consistent ERROR State on Add**: New fans now correctly show ERROR state until discovery and handshake complete (was incorrectly showing INACTIVE in some timing scenarios)
- **Consistent ERROR State on Restart**: Fans now show ERROR state after ESP32 restart until Smart Connect completes (was incorrectly showing INACTIVE due to cached IP)
- **Stale Discovered State**: Fixed issue where deleted and re-added fans would show ACTIVE state from stale discovered list entries

### Changed
- **HTTP 500 for Fan Control Errors**: Fan control endpoint now returns HTTP 500 (instead of misleading 429) when fan is not yet discovered/connected
- **Fan State Logic**: Fans with IP 0.0.0.0 (freshly added) now always show ERROR state, ignoring stale discovered list entries

### Documentation
- Added Fan API endpoints (Add, Update, Control) with status codes and throttling behavior
- Added FANS_SNAPSHOT state interpretation table and state transitions
- Documented ERROR/INACTIVE/ACTIVE state meanings

---

## [1.2.0] - 2026-01-11

### Changed
- **Deterministic NVS Storage (Stufe 2)**
  - Replaced `DynamicJsonDocument` with struct-based binary blobs
  - CRC16-CCITT checksums for data integrity validation
  - Zero heap allocation during load/save operations
  - Automatic migration from legacy NVSConfigBus MessagePack format
  - **Impact:** Eliminated heap fragmentation from NVS operations, faster boot

- **HeartRateSettings**
  - New `NVSData` struct with version, min/max HR, reserved fields, CRC16
  - Size: 10 bytes fixed (vs. dynamic JSON)
  - Migration preserves existing settings automatically

- **FanController**
  - New `NVSFanData` struct with version, fanCount, postConnectSpeed, fan entries
  - `NVSFanEntry` per fan: token (33 bytes), IP (4 bytes), DID, model, enabled
  - Total size: 270 bytes fixed for up to 4 fans
  - Migration parses legacy MessagePack tokens

- **BLERelayManager**
  - New `NVSSensorData` struct with version, sensorCount, sensor entries
  - `NVSSensorEntry` per sensor: name (64 bytes), type, MAC
  - Total size: 264 bytes fixed for 3 sensors (HR, CSC, PWR)
  - Migration parses legacy MessagePack sensor configs

### Removed
- `NVSConfigBus` dependency removed from library.properties
- `DynamicJsonDocument` members removed from HeartRateSettings, FanController, BLERelayManager
- `_msgPackBuf` fixed buffers no longer needed

---

## [1.1.0] - 2026-01-11

### Changed
- **FanController: Non-blocking Post-Connection Control**
  - Replaced blocking `delay(500)` + `delay(3000)` with millis-based state machine
  - New `PostConnectStep` enum for sequence: POWER_ON → WAIT_STABILIZE → SET_SPEED → WAIT_RUN → POWER_OFF
  - **Impact:** Eliminates 3500ms loop blockade, WebUI/BLE/WebSocket remain responsive during fan connection
  - Removed blocking `delay(10)` from discovery cancel operations

### Improved
- **String Operations in Hot Paths (Heap Optimization)**
  - `ApiActions::getBoolParam()` - Manual case-insensitive comparison without `toLowerCase()`/`trim()`
  - `ApiActions::getIntParam()` - Manual integer parsing without temporary String allocation
  - `ApiActions::validateSensorType()` - Direct pointer comparison instead of String copy
  - `ApiActions::handleMaintenanceBegin()` - Optimized reason string parsing
  - `BLERelayManager::stringToSensorType()` - `strncasecmp()` instead of `String::toLowerCase()`
  - **Impact:** Reduced heap allocations per HTTP request by ~60-80%

### Fixed
- Potential WebSocket/BLE disconnects during fan Smart Connect due to loop starvation

---

## [1.0.0] - 2026-01-11

### Added
- **Core Framework**
  - Modular architecture with compile-time feature gates
  - Deterministic boot orchestrator with phase-based initialization
  - SystemState namespace for global state management

- **WiFi Service**
  - STA mode with configurable timeout
  - AP fallback mode for configuration
  - Non-blocking connection handling

- **Web Server**
  - ESPAsyncWebServer integration
  - Static asset serving from PROGMEM (zero RAM usage)
  - ETag support for browser caching

- **WebSocket Telemetry**
  - Binary protocol for efficient data transfer
  - Snapshot/delta frame model
  - Dirty-flag + loop-flush pattern for thread safety

- **BLE Relay Manager**
  - Heart rate, speed/cadence, and power meter sensor support
  - Single-writer reconcile pattern for connection management
  - Sensor discovery with configurable duration

- **Fan Controller**
  - SmartMiFanAsync integration
  - Smart Connect for fast startup
  - NVS persistence for fan configurations
  - HR-driven fan control via FanHRAdapter

- **Firmware Updates**
  - OTA update state machine
  - GitHub release integration
  - Progress tracking and callbacks

- **Settings**
  - NVS-based persistent storage
  - Heart rate min/max configuration
  - Post-connect speed configuration

- **HTTP API**
  - RESTful action endpoints
  - Settings API
  - Maintenance mode gate

- **WebUI**
  - Real-time telemetry display
  - Sensor management
  - Fan control interface
  - Firmware update interface

### Documentation
- Comprehensive docs/ folder with architecture, APIs, and development guides
- WebSocket protocol specification
- HTTP endpoint documentation

---

## Version History

| Version | Date       | Description |
|---------|------------|-------------|
| 1.3.2   | 2026-01-16 | API consolidation, WS reconnect protection, -7.7 KB app.js |
| 1.3.1   | 2026-01-16 | Bug fixes: Firmware update detection, version display, URL typo |
| 1.3.0   | 2026-01-12 | Static subsystem instances: deterministic memory, no heap fragmentation |
| 1.2.1   | 2026-01-12 | Bug fixes: Fan card duplicates, consistent ERROR state, stale discovered state |
| 1.2.0   | 2026-01-11 | Deterministic NVS storage: struct+CRC16 blobs, zero heap allocations |
| 1.1.0   | 2026-01-11 | Performance optimizations: non-blocking fan control, string heap reduction |
| 1.0.0   | 2026-01-11 | Initial stable release |

---

## Upgrade Guide

### From pre-1.0 versions
This is the first stable release. If upgrading from development versions:
1. Backup your NVS data
2. Flash the new firmware
3. Reconfigure sensors and fans if needed
