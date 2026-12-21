# Open Topics

Known limitations and ideas that are not scheduled. Done work is in `CHANGELOG.md`.

## Known Limitations

- **No automatic firmware rollback:** the ESP32 app rollback is not enabled. A new firmware that fails to boot needs a USB flash (web installer or `tools/build.sh flash`). An interrupted download does not touch the running firmware.
- **Unsigned updates:** the update check and the firmware download use HTTP without a signature (deliberate; a separate ticket covers it).
- **No settings backup:** there is no export or import of the settings; Factory Reset and Reset Fan Setup only delete.
- **English only:** WebUI, setup page and Touch display have no translations.
- **Ride Control and mDNS end:** Ride Control adds and removes its mDNS services from its own task, and wifiMangerLite ends mDNS when the station drops. `WiFiServiceWML` tells Ride Control first and holds the Wi-Fi manager until Ride Control has withdrawn (at most 5 s, then it logs an error and goes on); the Wi-Fi reset (API, BOOT key) waits the same way. Two cases need a wifiMangerLite hook and stay open: the setup page's `/wml/reset` and `/wml/factoryreset` end mDNS inside the portal loop without waiting, and a station drop in the microseconds between the firmware's check and the Wi-Fi manager's own check ends mDNS while Ride Control may still be in an mDNS call.
- **`SettingsStore` get/set are stubs** (`src/settings/`): they do not store keys. `factoryReset()` does clear the `homewind` NVS namespace (Factory Reset). Every module otherwise stores its own blob there.

## Ideas (not planned)

- **Tacx FE-C over BLE** for the NEO series: see `AGENT_FEATURES.md` §3.
- **Treadmill and rower relay:** see `AGENT_FEATURES.md` §4.
- **Read-only fan presence check** in SmartMiFanAsync (status without a command), so a smart-home setup without heart rate can show whether a fan is still there.
- **Smart-trainer control** (FTMS proxy, ERG and simulation): parked, the trainer mirror covers the NEO 2T and KICKR Core (`AGENT_FTMS_PROXY_DECISION.md`).

**Last Updated**: 2026-12-21
