<a href="https://homewind.io"><img src="docs/media/homewind-header.jpg" alt="Homewind – Heart rate in · Wind out" width="100%"></a>

<p align="center">
  <a href="https://homewind.io"><img src="https://img.shields.io/badge/homewind.io-F00F66?style=for-the-badge&labelColor=0F3D3A" alt="Website homewind.io"></a>
  <a href="https://github.com/mLihs/Homewind/releases/latest"><img src="https://img.shields.io/github/v/release/mLihs/Homewind?sort=semver&style=for-the-badge&label=release&color=FFD12E&labelColor=0F3D3A" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-PU%2BCU-BFF5DC?style=for-the-badge&labelColor=0F3D3A" alt="License PU+CU"></a>
</p>

# Homewind

**Homewind is free ESP32 firmware that sets the speed of your Dyson or Xiaomi fan from your heart rate (and optionally power), links your sensors to Zwift and Rouvy on Apple TV, and can be the controller for shifting and steering in Zwift and OpenBikeControl apps.**

### Install in the browser — no coding, no tools

You do **not** need the Arduino IDE, PlatformIO, or any firmware experience. On a computer:

1. Plug the board in with a **USB data** cable.
2. Open **[homewind.io](https://homewind.io)** in **Chrome** or **Edge** (Safari and Firefox cannot flash).
3. Click **Install** next to your board (Waveshare ESP32-S3-Touch-AMOLED-1.64 for the Touch, Seeed Studio XIAO ESP32-S3 for the Basic), pick the serial port, and wait.

That is the whole install. Setup continues on your phone in the browser; later updates can go over the air from the web UI.

> [!TIP]
> **Website, setup guide and one-click install: [homewind.io](https://homewind.io)** · German: [homewind.io/de](https://homewind.io/de/) · French: [homewind.io/fr](https://homewind.io/fr/)

<!-- Demo GIF: rider pedals, heart rate rises, fan speeds up. Replace the path once the clip exists. -->
<!-- ![Homewind demo](docs/media/homewind-demo.gif) -->

- **Dyson and Xiaomi fans.** Up to four fans of one manufacturer, controlled locally over your home Wi-Fi. Dyson fans are added with your Dyson account login, Xiaomi fans with a QR code in the Xiaomi Home app. See [Supported fans](#supported-fans).
- **Fan modes Pure, Smart and Hybrid.** Pure follows your pulse. Smart shapes the speed (quick rise, slow cool-down). Hybrid takes the higher of Smart and a power curve from your FTP. Choose the mode in the web UI; default is Pure.
- **Virtual Ride Control (since 3.1.0).** Homewind is the controller for shifting and steering in Zwift or an OBC app such as MyWhoosh. Input comes from the Homewind Touch or from a Karoo 3. Off until you switch it on in the web UI. See [Virtual Ride Control](#virtual-ride-control).
- **Bluetooth sensor hub for Apple TV.** Pair heart rate, power, speed and cadence sensors once with Homewind. Zwift or Rouvy then see a single Bluetooth device.
- **Trainer mirror (since 2.0).** Homewind passes a smart trainer on to Zwift or Rouvy, so the app keeps one Bluetooth connection.
- **Homewind for Karoo 3.** A free Karoo 3 app shows fan speed, mode and sensors as data fields and maps fan control and shifting to AXS buttons or Blips. Without a Homewind device the Karoo controls the fans itself. [Homewind-Bike-Computer](https://github.com/mLihs/Homewind-Bike-Computer) · [homewind.io/karoo](https://homewind.io/karoo/)
- **No extra app (since 3.0).** Fans are set up on Homewind itself. The Homewind Token Extractor is no longer needed.
- **No soldering, no programming.** Flash in the browser as above, set it up on your phone, update over the air.
- **Local while riding.** Homewind talks to the fan over your home Wi-Fi. The manufacturer's cloud is used only once, in Fan Setup, to fetch the fan's key.

## Get started (no coding)

1. Get a supported Dyson or Xiaomi fan and one of the two boards below.
2. Flash from [homewind.io](https://homewind.io) in Chrome or Edge (see above) — USB in, click Install, done.
3. Connect to the `Homewind` Wi-Fi, choose your 2.4 GHz network and follow the setup page.
4. Click **Setup Fans** in the web UI. Homewind restarts into Fan Setup (fans and sensors are off meanwhile) and opens the setup page in the same browser. Sign in there: Dyson with the e-mail code and your Dyson account password, Xiaomi with the QR code in the Xiaomi Home app. Pick your fans from the list; each one is stored once Homewind has connected to it. Tap Done; Homewind restarts and drives them. A Xiaomi token you already have (e.g. from the [Homewind Token Extractor](https://github.com/mLihs/homewind-tokenextractor)) can still be entered by hand on the setup page. Tap a fan in the web UI to see it or to change it in Fan Setup.
5. Optional: add your Bluetooth sensors in the **BLE** section; for Hybrid, set FTP and cool-down under fan mode.

New Wi-Fi network: **Restart & Reset › Reset Wi-Fi** in the web UI, or hold the board's **BOOT** key for 10 seconds while Homewind runs, on any screen (the Touch fills with pink from the bottom, the Basic's LED blinks faster and faster; both show it is done at 10 seconds). Homewind forgets the Wi-Fi and opens the `Homewind` Wi-Fi again; fans, sensors and settings stay. Do not hold BOOT while plugging the board in: that starts the USB flash mode instead.

Full guide: [homewind.io/setup](https://homewind.io/setup/) · German: [homewind.io/de/anleitung](https://homewind.io/de/anleitung/)

### Hardware

| Version | Board | Notes |
| --- | --- | --- |
| Homewind Touch | Waveshare ESP32-S3-Touch-AMOLED-1.64 | 1.64″ touch display on the bars; shift and steer on the display |
| Homewind Basic | Seeed Studio XIAO ESP32-S3 | Smallest build, set up in the browser |

Free 3D-print files on [MakerWorld](https://makerworld.com/en/@hires2k/): cases for the XIAO shaped like a bottle, a can or an energy bar, a riser for Dyson fans, and a modular indoor cycling stand for tablet, phone and bottle.

### Supported fans

One manufacturer per Homewind, up to 4 fans at once.

#### Dyson

Homewind talks to Dyson fans over their local MQTT interface. Your Dyson account is used once, in Fan Setup, to fetch each fan's local credential.

| Model | Status |
| --- | --- |
| Dyson Purifier Cool TP09 | Tested |
| Dyson Pure Humidify+Cool PH01 | Tested; humidifying can stay on |
| Other Dyson fans with local Wi-Fi control | Listed at login and marked as not tested |
| Pure Cool Link (TP02/TP03), Pure Hot+Cool Link (HP02/HP03), Pure Cool Link Desk (DP01) | Not supported: they switch with a different command |

- Homewind switches oscillation off with every on and speed command, so the fan blows steadily while you ride.
- Homewind does not switch heating off: on Hot+Cool models turn it off in the Dyson app first.
- If the fan gets a new IP address, Homewind finds it again by its serial number through the router's DNS or mDNS.

#### Xiaomi

- Xiaomi Smart Standing Fan 2 Pro
- Xiaomi Smart Standing Fan 2
- Xiaomi Smart Standing Fan Pro Slim
- Smartmi Standing Fan 3
- Xiaomi Smart Standing Air Circulation Fan
- Xiaomi Smart Desktop Air Circulation Fan

To switch manufacturer, use **Reset Fan Setup** under Restart & Reset (deletes the stored fans); Setup Fans then asks for the manufacturer. Your fan is missing? [Open an issue](../../issues) with the model name.

### Virtual Ride Control

Since 3.1.0, Homewind can be the controller for virtual shifting and steering. The ride app connects to Homewind; the commands come from the Touch or from a Karoo 3.

- **Turn it on** in the web UI under **Virtual Ride Control**. It is off by default.
- **One app at a time:** Zwift, or OBC (OpenBikeControl) for MyWhoosh and other OBC apps. Changing the protocol restarts Homewind.
- **Input on the Touch:** Touch or Karoo Companion. The badge on the display shows "VRC Off", "VRC Touch" or "VRC Karoo".
- **Touch:** while an app is connected, swipe left for the control page with shift, turn and the steer bar. With the Touch on the handlebar, the bar angle steers (gyro steering). A tap on the steer bar, or a short press of BOOT on the control page, sets straight; a 700 ms press on the bar switches gyro steering on or off. While gyro steering runs, the display can be turned by 180 degrees.
- **Karoo 3:** needs the Homewind Karoo app 1.9.0 or later in Companion mode. The Karoo sends its buttons (AXS bonus buttons, Blips) and the bar angle to Homewind. Protocol: [docs/RIDE_CONTROL_COMPANION.md](docs/RIDE_CONTROL_COMPANION.md).
- **Steering** starts at 3, 6, 9 or 12 degrees (default 3), the same setting for the Karoo and the Touch gyro.
- **Zwift Reset** in the web UI makes Zwift see Homewind as a new device.

Not an official Zwift integration; Zwift can change its interface at any time. MyWhoosh takes no junction turns from controllers.

### Sensors

Bluetooth Low Energy heart rate, power, speed and cadence sensors. ANT+ is not supported. One sensor per type (heart rate, cadence, power) can be connected at the same time; the web UI dashboard and the Touch display show power and cadence. Cadence comes from the cadence sensor while it is connected, otherwise from the power meter (for example while the cadence sensor is asleep or out of range). With both set up, Zwift or Rouvy get one cadence: the cadence sensor's while it is connected, else the power meter's. With a cadence sensor set up, pair cadence in the app to Homewind's cadence (speed/cadence) sensor; Homewind's power data carries cadence only while the cadence sensor is not connected. A trainer that sends power and cadence: add it as **Power** only; cadence then comes from it while no cadence sensor is connected. Added as cadence sensor, it cannot also be added as power meter (same Bluetooth address). The fan follows Pure / Smart / Hybrid as set in the web UI (default Pure = heart rate only).

Zwift and Rouvy see Homewind only for the sensor types you have set up (with none set up: heart rate and speed/cadence). After adding or removing a sensor type, let the app search for devices again.

Homewind remembers a sensor by its Bluetooth address. If a sensor is not found after sleep, wait up to 5 minutes; only then search for it again in the **BLE** section. Some sensors use a random address (for example CAD-BLE cadence sensors) and can change it after deep sleep; Homewind then finds them again by their name and stores the new address. This relies on the exact name: it is safe for names with a serial number like `CAD-BLE0446949`; a sensor with a generic name could be confused with another sensor of the same model nearby.

Garmin Cadence Sensor 2: after 2–3 minutes without movement the sensor ends the connection and then stays silent for up to about 5 minutes, even if the crank turns. A blinking LED shows that the sensor is awake again. Homewind connects again on its own at most about 35 seconds after the sensor is back. Removing the battery skips the pause.

## Build from source

Only needed if you want to change the firmware. Everyone else uses the browser install above.

Detailed board settings and background: [ARDUINO_SETUP.md](ARDUINO_SETUP.md).

### 1. ESP32 core

Boards Manager → **esp32 by Espressif Systems**, version **3.3.13** (release builds; 3.3.12 and 3.3.7 also work). **Do not use 3.3.11:** its precompiled libraries keep Wi-Fi and lwIP buffers out of PSRAM, only about 11 KB of internal heap remain, WebSocket frames get lost and the firmware update in the web UI hangs at "Checking for Updates…".

Before a core update, check that the setting is on:

```bash
grep SPIRAM_TRY_ALLOCATE_WIFI_LWIP \
  ~/Library/Arduino15/packages/esp32/tools/esp32s3-libs/<VERSION>/sdkconfig
# expected: CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y
```

After flashing, `free_heap` at `http://<IP>/api/v1/system/info` should be well above 11 KB.

### 2. Board settings (Homewind Touch)

| Option | Value |
| --- | --- |
| Board | Waveshare ESP32-S3-Touch-AMOLED-1.64 |
| **PSRAM** | **Enabled** |
| Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
| Flash Mode | QIO 80MHz |
| CPU Frequency | 240MHz (WiFi) |
| USB Mode | Hardware CDC and JTAG |
| USB CDC On Boot | Enabled |
| Upload Speed | 921600 |
| Arduino Runs On / Events Run On | Core 1 |

PSRAM is mandatory: LVGL allocates all its memory there. Without it the firmware stops right after `[App] Initializing core...`, with no error and no reboot. The Arduino IDE tends to reset PSRAM to Disabled after a core update, so check it every time.

FQBN for `arduino-cli`:

```
esp32:esp32:waveshare_esp32_s3_touch_amoled_164:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,PartitionScheme=app3M_fat9M_16MB,DebugLevel=none,PSRAM=enabled,LoopCore=1,EventsCore=1,EraseFlash=none
```

### Board settings (Homewind Basic)

| Option | Value |
| --- | --- |
| Board | XIAO_ESP32S3 |
| PSRAM | OPI PSRAM (every XIAO ESP32-S3 has 8 MB) |
| Flash Size | 8MB |
| Partition Scheme | Default (8MB) |
| Flash Mode | QIO 80MHz |
| CPU Frequency | 240MHz (WiFi) |
| USB Mode | Hardware CDC and JTAG |
| USB CDC On Boot | Default (enabled on this board) |
| Upload Speed | 921600 |
| Arduino Runs On / Events Run On | Core 1 |

`tools/build.sh` sets `HW_ENABLE_DISPLAY=0` for Basic builds (the Arduino IDE cannot build Homewind, see below).

FQBN:

```
esp32:esp32:XIAO_ESP32S3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=default,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,FlashSize=8M,PartitionScheme=default_8MB,DebugLevel=none,PSRAM=opi,LoopCore=1,EventsCore=1,EraseFlash=none
```

### 3. Libraries

All in `~/Documents/Arduino/libraries/` (or next to the Homewind folder when you use `tools/build.sh`).

Homewind libraries (by the author):

| Library | Version | Purpose |
| --- | --- | --- |
| [BluetoothBikeSensorServer](https://github.com/mLihs/BluetoothBikeSensorServer) | 3.3.5 (required: ≥ 3.3.5, API `BikeSensor.h`) | Relays heart rate, speed/cadence and power from BLE sensors to a local GATT server |
| [SmartMiFanAsync](https://github.com/mLihs/SmartMiFanAsync) | 3.0.0 (required: ≥ 3.0.0, with FanCommon) | Non-blocking Xiaomi / Smartmi fan control over miIO |
| DysonFanAsync | 0.3.0 | Non-blocking Dyson fan control over local MQTT (switches oscillation off) |
| FanCommon | 1.0.0 | Shared types of the fan libraries |
| [GitFirmwareUpdate](https://github.com/mLihs/GitFirmwareUpdate) | 1.0.5 | OTA firmware updates |
| [wifiMangerLite](https://github.com/mLihs/wifiMangerLite) | 3.3.0 (required: ≥ 3.3.0) | Wi-Fi setup via captive portal, NVS storage |
| [NVSUtilityLibrary](https://github.com/mLihs/NVSUtilityLibrary) | 1.0.1 | NVS settings storage (JSON) |
| [HomeWindWSAmoled](https://github.com/mLihs/HomeWindWSAmoled) | 1.14.0 | AMOLED display UI with LVGL (Touch only) |
| [homewind-ride-controler-lib](https://github.com/mLihs/homewind-ride-controler-lib) | 0.3.0 at commit 76c941a (pinned in `tools/build.sh`) | Virtual Ride Control: Zwift and OBC controller, steering, Karoo Companion channel |
| DebugLog | 1.1.0 | Logging |

Third-party libraries (Library Manager):

| Library | Version | Purpose |
| --- | --- | --- |
| ESP Async WebServer | 3.12.0 | Web server and `AsyncWebSocket` (web UI, API, telemetry) |
| Async TCP | 3.5.0 | TCP layer for the web server |
| ArduinoJson | 7.4.3 | JSON for API and settings |
| NimBLE-Arduino | 2.5.2+hw1 (workspace copy, patched) | Bluetooth LE stack. The workspace copy fixes a crash in 2.3.0–2.5.2 when a central (e.g. Zwift) disconnects; see `NimBLE-Arduino/PATCHES.md` |
| lvgl | 8.4.0 | Display graphics (Touch only). Use the preconfigured copy from `Amoled_LIB_Config/` (see below) |

Homewind uses `AsyncWebSocket` from ESP Async WebServer, not `arduinoWebSockets`.

**LVGL for the Touch display:** `Amoled_LIB_Config/LVGL_Waveshare.zip` contains LVGL 8.4.0 and a `lv_conf.h` set up for the Waveshare AMOLED display. Unzip it into `~/Documents/Arduino/libraries/`. That puts the `lvgl` folder and `lv_conf.h` side by side, exactly where they need to be:

```
~/Documents/Arduino/libraries/
├── lvgl/
└── lv_conf.h      # next to lvgl/, not inside it
```

The included `lv_conf.h` already has the required settings: `LV_MEM_CUSTOM 1` with PSRAM allocation, `LV_COLOR_DEPTH 16`, `LV_COLOR_16_SWAP 1`. Not needed for Homewind Basic.

### 4. Build and flash

**Build only with `tools/build.sh`.** Its generated `build_opt.h` sets `-DBBS_MAX_DISCOVERED=15` and `-DBBS_COMPILE_POWER=1`; without them `static_assert`s stop the build, so Sketch → Upload in the Arduino IDE does not compile. The `sdkconfig.h` in the Homewind folder raises the BLE links to 4 (HR, CSC, power + one central); a build that does not pick it up first also stops.

`tools/build.sh` builds both variants with the board settings above, checks the result and flashes. It uses `arduino-cli`.

Requirements:

- `arduino-cli` with the ESP32 core 3.3.13 installed (`arduino-cli core install esp32:esp32@3.3.13`)
- `python3`
- These libraries as folders **next to** the Homewind folder (same parent directory): HomeWindWSAmoled, BluetoothBikeSensorServer, NimBLE-Arduino (patched 2.5.2), FanCommon, SmartMiFanAsync, DysonFanAsync, wifiMangerLite, GitFirmwareUpdate, NVSUtilityLibrary, DebugLog, homewind-ride-controler-lib (pinned to one commit in `tools/build.sh`, see `tools/README.md`). The script compiles these workspace copies and stops if it picks up a copy from `~/Documents/Arduino/libraries/` (or a link there) instead.
- The other libraries (lvgl, ESP Async WebServer, Async TCP, ArduinoJson) in the Arduino libraries folder, plus `lv_conf.h` as described above.
- No `build_opt.h` in the Homewind folder: the script passes its own (`build.opt.path`), so one in the sketch folder would be ignored; the script stops if it finds one.

```
workspace/
├── Homewind/                    # this repository
├── BluetoothBikeSensorServer/
├── DebugLog/
├── DysonFanAsync/
├── FanCommon/
├── GitFirmwareUpdate/
├── HomeWindWSAmoled/
├── homewind-ride-controler-lib/
├── NVSUtilityLibrary/
├── SmartMiFanAsync/
└── wifiMangerLite/
```

Usage:

```bash
./tools/build.sh                          # build touch + basic
./tools/build.sh touch --flash            # build Touch and flash it
./tools/build.sh basic --flash --port /dev/cu.usbmodem1101
./tools/build.sh flash basic              # flash an existing build, no compile
./tools/build.sh ports                    # list serial ports
./tools/build.sh --clean                  # delete the object cache first
./tools/build.sh --no-deploy              # do not copy firmware into the website tree
./tools/build.sh touch --no-deploy --trainer  # optional build-id stamp only (-trainer); mirror is on in every 2.0 release build
```

From 2.0.0 every release build includes the trainer mirror (`HW_ENABLE_TRAINER_MIRROR` + `BBS_COMPILE_TRAINER`; the trainer runtime lies in PSRAM, on Basic since 2.7.0). Homewind relays a smart trainer to Zwift or Rouvy as a GATT mirror and shows a Trainer row in "Setup Sensors". Trainer firmware updates (DFU) are not mirrored — use Pause first. Besides the heart-rate strap, at most two devices (cadence sensor, power meter, trainer); without a connected power meter, the dashboard, the Touch display and Hybrid use the trainer's power. Design: `docs/TRAINER_PROXY_DESIGN.md`.

What it does per variant:

1. Reads the version from `library.properties` and creates a build ID (date and time).
2. Sets `HW_ENABLE_DISPLAY` (Touch 1, Basic 0), `FW_VERSION` and `FW_BUILD_ID`.
3. Compiles with `arduino-cli`. The log goes to `build/.cache/<variant>.log`; on error the last 40 lines are shown.
4. Checks the binary: correct version and build ID, correct update URL for its variant, no URL of the other variant.
5. Copies the flash files to `build/<board>/`.
6. Writes the ESP Web Tools `manifest.json` via `tools/update_manifest.py` and, unless `--no-deploy` is set, copies the firmware into the website tree.

`all` cannot be combined with flashing. If several serial ports are found, pass `--port`. Details: [tools/README.md](tools/README.md).

On a successful start, the serial monitor shows the boot sequence, starting with:

```
[App] Boot orchestrator started (Homewind v3.x.x)
[App] Initializing core...
```

### Libraries per build option

Some libraries from the table above are only needed depending on `src/app/Config.h`:

| Library | Needed when |
| --- | --- |
| wifiMangerLite | `HW_WIFI_BACKEND_WML=1` (captive portal; default when `HW_DEV_MODE=0`) |
| NVSUtilityLibrary | with wifiMangerLite (stores Wi-Fi credentials and paired BLE sensors) |
| HomeWindWSAmoled, lvgl | `HW_ENABLE_DISPLAY=1` (Touch board). Set `HW_ENABLE_DISPLAY=0` for Basic builds |

Place libraries that are not in the Library Manager in your `libraries/` folder.

### Feature gates

Features are switched in `src/app/Config.h`. The main ones:

```cpp
#define HW_ENABLE_FAN_DYSON          1  // Dyson fans (DysonFanAsync); required by Fan Setup
#define HW_ENABLE_FAN_SETUP          1  // Fan Setup mode with Dyson and Xiaomi cloud login
#define HW_ENABLE_TRAINER_MIRROR     1  // relay a smart trainer to Zwift or Rouvy
#define HW_ENABLE_RIDE_CONTROL       1  // Virtual Ride Control (homewind-ride-controler-lib)
#define HW_ENABLE_DISPLAY            1  // Touch display; tools/build.sh sets 0 for Basic
```

Web and settings layer:

```cpp
#define HOMEWIND_ENABLE_WEBSERVER    1  // web server (ESPAsyncWebServer)
#define HOMEWIND_ENABLE_WEBSOCKET    1  // WebSocket telemetry (AsyncWebSocket)
#define HOMEWIND_ENABLE_SETTINGS     1  // settings store (NVS)
#define HOMEWIND_ENABLE_API_ACTIONS  1
#define HOMEWIND_ENABLE_API_SETTINGS 1
```

Define them before `Config.h` is included, or edit `Config.h` directly.

### Project structure

```
Homewind/
├── Homewind.ino              # Main sketch (wiring only)
├── library.properties        # Arduino library metadata
├── Amoled_LIB_Config/        # LVGL 8.4.0 + lv_conf.h for the Waveshare display (zip)
├── webui_src/                # Web UI sources (HTML, CSS, JS)
├── tools/
│   ├── build.sh              # Builds Touch and Basic, flashes
│   └── build_webui.py        # Builds PROGMEM headers from webui_src/
├── docs/                     # Architecture, APIs, Ride Control companion protocol
└── src/
    ├── app/                  # App coordinator, build info, Config.h
    ├── core/                 # System state, fans, sensors, timing
    ├── fansetup/             # Dyson and Xiaomi cloud login for Fan Setup
    ├── generated/            # Generated web assets (do not edit)
    ├── settings/             # Settings store
    ├── wifi/                 # Wi-Fi connection management
    └── web/                  # Web server, WebSocket telemetry, HTTP API
```

### Web UI build and caching

Run `tools/build_webui.py` after changing anything in `webui_src/`. The script embeds all assets in flash (no filesystem needed) and computes a build hash from their content.

- The hash is appended to asset URLs (`app.js?v=HASH`), so browsers, including Safari, load fresh files after every firmware update.
- The server sends `ETag` and `Cache-Control` headers and answers `304 Not Modified` for unchanged files.

| Asset | Cache |
| --- | --- |
| `index.html` | `no-cache` (revalidated by ETag) |
| `app.css`, `app.js` | 1 day (hash in URL forces updates) |

### Troubleshooting

- **Serial output stops after `[App] Initializing core...`:** PSRAM is disabled. Set Tools → PSRAM → Enabled.
- **Firmware update in the web UI hangs at "Checking for Updates…":** ESP32 core 3.3.11. Use 3.3.13 (or 3.3.12, 3.3.7).
- **No output in the serial monitor:** set USB CDC On Boot → Enabled.
- **ESP32 platform not found:** install the ESP32 Arduino core via Tools → Board → Boards Manager.
- **`ESPAsyncWebServer.h` not found:** install ESPAsyncWebServer, or disable the web server in `Config.h`.
- **All subsystems show `DISABLED`:** the feature gates in `Config.h` are off.
- **Install button greyed out on homewind.io:** use Chrome or Edge on a desktop. Safari and Firefox do not support Web Serial.
- **Board not found when flashing:** try another USB cable. Many are charge-only.
- **Zwift does not find Homewind as a controller:** in Zwift, pair "Homewind Control …" as the trainer, select it under Controls, then switch the trainer slot back to your real trainer. If Zwift still remembers an old Homewind, use **Zwift Reset** under Virtual Ride Control and pair again.
- **Homewind restarts after changing the Virtual Ride Control protocol:** this is expected; the app has to connect again afterwards.
- **Dyson fan stays red after it got a new IP address:** Homewind looks the fan up by serial; if that fails, check that DNS or mDNS reaches the fan (Wi-Fi repeaters often drop multicast).

## Related projects

| Project | What it is |
| --- | --- |
| [Homewind Token Extractor](https://github.com/mLihs/homewind-tokenextractor) | Desktop app (macOS, Windows, Linux) that lists Xiaomi fans Homewind can control. **Copy token** is for entering a fan by hand in Fan Setup; its **Add to Homewind** no longer works, since fans are added in Fan Setup only. |
| [Homewind for Karoo 3](https://github.com/mLihs/Homewind-Bike-Computer) | Free Karoo 3 app: fan control, data fields, shifting and steering ([homewind.io/karoo](https://homewind.io/karoo/)) |
| [homewind-ride-controler-lib](https://github.com/mLihs/homewind-ride-controler-lib) | Ride controller library behind Virtual Ride Control |
| [BluetoothBikeSensorServer](https://github.com/mLihs/BluetoothBikeSensorServer) | BLE sensor relay used by Homewind |
| [SmartMiFanAsync](https://github.com/mLihs/SmartMiFanAsync) | Fan control library used by Homewind |
| [Homewind on MakerWorld](https://makerworld.com/en/@hires2k/) | Cases, Dyson riser and indoor cycling stand to print |

## Support the project

Homewind is free for private use. If it makes your training better, you can [support development via PayPal](https://www.paypal.com/donate/?hosted_button_id=9WSJYGER8UHHE). A star on GitHub helps others find the project.

## Contributing

Bug reports, fan models and pull requests are welcome. Please open an [issue](../../issues) first for larger changes.

## Credits

Homewind builds on the Arduino core for ESP32 and ESP-IDF, ESP Async WebServer, Async TCP, ArduinoJson, NimBLE-Arduino and, on the Touch, LVGL and the Inter font. The Xiaomi login in Fan Setup follows Piotr Machowski's [Xiaomi-cloud-tokens-extractor](https://github.com/PiotrMachowski/Xiaomi-cloud-tokens-extractor). Thanks to opendyson, libdyson-rest, libdyson-neon and libpurecool for documenting the Dyson interfaces. Licenses and copyrights: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

Free for private, non-commercial use. Commercial use requires a separate license. See [LICENSE](LICENSE).

Homewind is an independent open-source project and is not affiliated with Dyson, Xiaomi, Smartmi, Apple, Zwift, MyWhoosh, Rouvy, Wahoo, Hammerhead or SRAM. All trademarks belong to their owners.

Fan Setup signs in to the Xiaomi and Dyson clouds through their unofficial interfaces, which the manufacturers' terms of use do not allow; for Dyson it also sends a third-party user agent. Each user signs in with their own account, directly from their Homewind; there is no Homewind server in between, and Homewind stores only what it needs to drive the fans locally (token or Dyson MQTT credential, IP, name). Use it at your own risk.

Contact: [hello@homewind.io](mailto:hello@homewind.io) · [homewind.io](https://homewind.io)
