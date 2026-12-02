# Third-party notices

The Homewind firmware (`build/*/Homewind.ino.bin` and the files on homewind.io) contains the components below. Homewind's own code is under [LICENSE](LICENSE); the Homewind libraries (BluetoothBikeSensorServer, SmartMiFanAsync, DysonFanAsync, FanCommon, HomeWindWSAmoled, wifiMangerLite, GitFirmwareUpdate, NVSUtilityLibrary, DebugLog) are MIT, each with its own `LICENSE`.

The complete source of the firmware, including the build script `tools/build.sh`, is in this repository, so the LGPL components can be rebuilt and relinked.

## Code adapted into Homewind

### Xiaomi-cloud-tokens-extractor

The Xiaomi QR login in Fan Setup (`src/fansetup/FsXiaomi.*`) follows `xiaomi_cloud.py` of the Xiaomi-cloud-tokens-extractor, step by step.

- Source: https://github.com/PiotrMachowski/Xiaomi-cloud-tokens-extractor
- License: MIT

```
MIT License

Copyright (c) 2020 Piotr Machowski

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Libraries compiled into the firmware

| Component | Version | License | Copyright | Source |
|---|---|---|---|---|
| Arduino core for ESP32 | 3.3.x | LGPL-2.1 | Espressif Systems and contributors | https://github.com/espressif/arduino-esp32 |
| ESP-IDF (in the core), incl. mbedTLS | 5.x | Apache-2.0 | Espressif Systems; The Mbed TLS Contributors | https://github.com/espressif/esp-idf |
| lwIP (in ESP-IDF) | | BSD-3-Clause | Swedish Institute of Computer Science | https://savannah.nongnu.org/projects/lwip/ |
| ESP Async WebServer | 3.12.0 | LGPL-3.0 | ESP32Async contributors (originally Hristo Gochkov) | https://github.com/ESP32Async/ESPAsyncWebServer |
| Async TCP | 3.5.0 | LGPL-3.0 | ESP32Async contributors (originally Hristo Gochkov) | https://github.com/ESP32Async/AsyncTCP |
| ArduinoJson | 7.4.3 | MIT | © 2014-2026 Benoit Blanchon | https://github.com/bblanchon/ArduinoJson |
| NimBLE-Arduino (Homewind fork, changes in `PATCHES.md`) | 2.5.2+hw1 | Apache-2.0 | © 2020-2026 Ryan Powell and contributors; Apache Mynewt NimBLE | https://github.com/h2zero/NimBLE-Arduino |
| LVGL (Touch only) | 8.4.0 | MIT | © 2021 LVGL Kft | https://github.com/lvgl/lvgl |
| QR Code generator (in LVGL, Touch only) | | MIT | © Project Nayuki | https://www.nayuki.io/page/qr-code-generator-library |
| SH8601 panel driver `esp_lcd_sh8601` (in HomeWindWSAmoled, Touch only) | | Apache-2.0 | © 2023 Espressif Systems | https://components.espressif.com/components/espressif/esp_lcd_sh8601 |

License texts: LGPL-2.1 https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html, LGPL-3.0 https://www.gnu.org/licenses/lgpl-3.0.html, Apache-2.0 https://www.apache.org/licenses/LICENSE-2.0, BSD-3-Clause https://opensource.org/license/bsd-3-clause, MIT https://opensource.org/license/mit. Each library also ships its license file in its source.

## Fonts

| Font | Where | License | Copyright |
|---|---|---|---|
| Inter | Touch display (converted to LVGL bitmaps) | SIL Open Font License 1.1 (text: `HomeWindWSAmoled/fonts/Inter/OFL.txt`) | © 2020 The Inter Project Authors, https://github.com/rsms/inter (downloaded from https://fonts.google.com/specimen/Inter) |

The fan icons on the Touch (`FanFont.ttf`) are Homewind's own. The web UI names Inter, Outfit and SF Compact Display in its CSS but ships no font files; the browser uses its own.

## Thanks

The Dyson login and the local Dyson MQTT control were written from the behaviour documented by these projects (no code copied): [opendyson](https://github.com/libdyson-wg/opendyson), [libdyson-rest](https://github.com/cmgrayb/libdyson-rest), [libdyson-neon](https://github.com/libdyson-wg/libdyson-neon), [libpurecool](https://github.com/CharlesBlonde/libpurecool) and the Tasmota Dyson notes.
