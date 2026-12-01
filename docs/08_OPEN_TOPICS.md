# Open Topics

Known limitations and ideas that are not scheduled. Done work is in `CHANGELOG.md`.

## Known Limitations

- **No automatic firmware rollback:** the ESP32 app rollback is not enabled. A new firmware that fails to boot needs a USB flash (web installer or `tools/build.sh flash`). An interrupted download does not touch the running firmware.
- **Unsigned updates:** the update check and the firmware download use HTTP without a signature (deliberate; a separate ticket covers it).
- **No settings backup:** there is no export or import of the settings; Factory Reset and Reset Fan Setup only delete.
- **English only:** WebUI, setup page and Touch display have no translations.
- **`SettingsStore` get/set are stubs** (`src/settings/`): they do not store keys. `factoryReset()` does clear the `homewind` NVS namespace (Factory Reset). Every module otherwise stores its own blob there.

## Ideas (not planned)

- **Tacx FE-C over BLE** for the NEO series: see `AGENT_FEATURES.md` §3.
- **Treadmill and rower relay:** see `AGENT_FEATURES.md` §4.
- **Read-only fan presence check** in SmartMiFanAsync (status without a command), so a smart-home setup without heart rate can show whether a fan is still there.
- **Smart-trainer control** (FTMS proxy, ERG and simulation): parked, the trainer mirror covers the NEO 2T and KICKR Core (`AGENT_FTMS_PROXY_DECISION.md`).

**Last Updated**: 2026-12-01
