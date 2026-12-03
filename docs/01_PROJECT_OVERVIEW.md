# Homewind Project Overview

## What is Homewind?

**Homewind** is ESP32-S3 firmware for fitness and cycling. It relays BLE sensors (heart rate, cadence, power, and a smart trainer), drives a Xiaomi or Dyson fan from heart rate and power, and serves a web UI with firmware updates.

---

## Purpose

Homewind serves as the control and monitoring system for:
- **BLE Sensor Relay**: Heart rate, cadence and power, plus a smart-trainer GATT mirror, relayed to the training app
- **Smart Fan Control**: Xiaomi fans over Wi-Fi (miIO) or Dyson fans over local MQTT. One manufacturer, up to 4 fans, stored in Fan Setup
- **Telemetry**: Real-time sensor data streaming to web clients via WebSocket
- **Firmware Updates**: Over-the-air updates from `latest.json` on homewind.io (HTTP)
- **Web Interface**: Modern, responsive web UI for configuration and monitoring

---

## Target Use Cases

### Primary use
1. Connects to BLE fitness sensors (heart rate, cadence, power) and, optionally, a smart trainer
2. Relays that data via BLE to Zwift or Rouvy (one Bluetooth device; the trainer is a GATT mirror)
3. Sets fan speed from heart rate (Pure, Smart, Hybrid). The manufacturer's cloud is used only in Fan Setup, on the device, to fetch the fan key
4. Provides a web UI (and, on Touch, the AMOLED UI) for configuration and monitoring
5. Supports firmware updates from the web UI

### Secondary Use Cases
- Standalone BLE sensor relay for fitness applications
- Smart fan controller with web UI
- Generic ESP32 WebUI framework (modular architecture)

---

## Key Features

### ✅ Implemented Features

1. **Modular Architecture**
   - Feature gates for optional subsystems
   - Compile-time configuration
   - No runtime overhead for disabled features

2. **Boot Orchestrator**
   - Deterministic, non-blocking boot sequence
   - Phase-based initialization with timeouts
   - Degraded mode support

3. **Web Server**
   - Embedded HTML/CSS/JS assets (PROGMEM)
   - Automatic cache-busting via build hash
   - ETag support for bandwidth optimization
   - GZIP compression

4. **WebSocket Telemetry**
   - Binary protocol (low overhead)
   - Snapshot/delta frame model
   - Reconnect-safe (full snapshot on connect)
   - Dirty-flag + loop-flush architecture

5. **Firmware Updates (OTA)**
   - `latest.json` on homewind.io (Touch and Basic have different URLs). The library can also read a GitHub raw URL
   - Async download with progress tracking
   - JavaScript callback injection for UI updates
   - Maintenance mode during updates

6. **WiFi Management** (Dual Backend)
   - **Development Mode** (`HW_DEV_MODE=1`): Fixed credentials via `WiFiService`
   - **Production Mode** (`HW_DEV_MODE=0`): Captive Portal via `wifiMangerLite`
   - Two-level connectivity: Setup-ready (AP/STA) vs Operational (STA only)
   - Smart root dispatch: Portal in AP mode, Homewind UI in STA mode
   - Non-blocking connection handling

7. **Settings Storage**
   - Wi-Fi, fans and sensors each persist in their own NVS blob (`NVSConfigBus`)
   - `SettingsStore` (`src/settings/`): `get`/`set` do not persist. `factoryReset()` clears the `homewind` namespace and is what Factory Reset calls
   - HTTP API for the settings that go through `ApiSettings`

8. **Serial Debug Commands** (via `HW_ENABLE_SERIAL_COMMANDS`)
   - `h` - Heap info (Initial, Free, Used since boot, Largest block, Fragmentation%)
   - `s` - System status (Version, Uptime, Boot phase, WiFi state)
   - `t` - Tasks (name, priority, core, stack high-water mark in bytes) and heap caps INTERNAL/DMA/SPIRAM (free, largest block, minimum free)
   - `?` - Help
   - Boot heap tracking for memory leak detection

### ✅ Implemented (BLE Sensor Relay)

1. **BLE Relay Manager** (fully implemented)
   - Integrated with BluetoothBikeSensorServer library
   - Sensor management (add, remove, connect, disconnect)
   - Sensor discovery (HR, CSC, power sensors)
   - Persistent configuration via NVSConfigBus
   - WebSocket telemetry integration
   - HTTP API endpoints for sensor control

2. **Sensor Web UI** (fully implemented)
   - Discovery UI with modal flow
   - Sensor configuration (add/remove sensors)
   - Real-time status display (connection state, battery level)
   - REST API integration for actions
   - WebSocket integration for status updates

9. **AMOLED Display** (optional, `HW_ENABLE_DISPLAY`)
   - HomeWindWSAmoled integration for HR, CSC, Fans, QR URL
   - Dirty-flag deferred updates (LVGL mutex safe)
   - Touch support, powersave modes

### 🚧 Partially Implemented

1. **Settings Store** (key API is a stub)
   - `get`/`set` do not write NVS
   - `factoryReset()` clears the `homewind` namespace

### 📋 Planned Features

- Advanced telemetry (connection quality, RSSI)
- Configuration backup/restore
- Multi-language support

---

## Hardware Requirements

### Minimum Requirements
- **Microcontroller**: ESP32-S3. Homewind Touch: Waveshare ESP32-S3-Touch-AMOLED-1.64 (16 MB flash). Homewind Basic: Seeed XIAO ESP32-S3 (8 MB flash)
- **WiFi**: Built-in (STA/AP mode)
- **PSRAM**: on for both boards (Touch: Enabled; XIAO: OPI)

### Optional Hardware
- **BLE**: For sensor relay (ESP32 native)
- **Serial**: For debugging (USB-to-Serial)
- **AMOLED + Touch**: Waveshare ESP32-S3-Touch-AMOLED-1.64 for display (HR, CSC, Fans, QR)

---

## Software Dependencies

### ESP32/Arduino Core (Built-in)
| Library | Purpose |
|---------|---------|
| `Arduino.h` | Base framework |
| `WiFi.h` | WiFi STA/AP mode |
| `WiFiUdp.h` | UDP communication (fan control) |
| `Preferences.h` | NVS persistent storage |
| `ESP.h` | System info (heap, restart) |

### External Libraries
| Library | Version | Purpose | Feature Gate |
|---------|---------|---------|--------------|
| **ESP Async WebServer** | 3.12.0 | Async HTTP server and `AsyncWebSocket` | `HW_ENABLE_WEB` |
| **Async TCP** | 3.5.0 | TCP for the web server | `HW_ENABLE_WEB` |
| **ArduinoJson** | 7.4.3 | JSON for API and settings | settings / OTA |

### Project Libraries (included in workspace)
| Library | Purpose | Feature Gate |
|---------|---------|--------------|
| **BluetoothBikeSensorServer** 3.3.5 | BLE sensor relay (HR, CSC, power, trainer mirror) | `HW_ENABLE_BLE` |
| **FanCommon** 1.0.0 | Shared fan types and the work arena | `HW_ENABLE_FANS` |
| **SmartMiFanAsync** 3.0.0 | Xiaomi / Smartmi fan control (miIO) | `HW_ENABLE_FANS` |
| **DysonFanAsync** 0.3.0 | Dyson fan control (local MQTT) | `HW_ENABLE_FAN_DYSON` |
| **HomeWindWSAmoled** 1.12.0 | AMOLED display (HR, power, cadence, fans, QR) | `HW_ENABLE_DISPLAY` |
| **GitFirmwareUpdate** 1.0.4 | HTTP firmware updates (GitHub `latest.json`) | `HW_ENABLE_OTA` |
| **wifiMangerLite** 3.1.1 | WiFi captive portal | `HW_WIFI_BACKEND_WML` |
| **NVSUtilityLibrary** 1.0.1 | NVS JSON/MessagePack blobs | with wifiMangerLite |

### WiFi Backend Selection (compile-time)

Homewind supports two WiFi backends, selected via `HW_DEV_MODE` in `Config.h`:

| Mode | Flag | Backend | Use Case |
|------|------|---------|----------|
| **Development** | `HW_DEV_MODE=1` | `WiFiService` (fixed credentials) | Fast iteration, known network |
| **Production** (default) | `HW_DEV_MODE=0` | `wifiMangerLite` (Captive Portal) | End-user deployment, no hardcoded creds |

**Development Mode:**
- WiFi credentials defined in `Config.h` (`HW_WIFI_SSID`, `HW_WIFI_PASS`)
- Instant boot to configured network
- AP fallback on connection failure

**Production Mode:**
- First boot: Opens Captive Portal (`/wml/setup`)
- User configures WiFi via smartphone/browser
- Credentials stored in NVS, persisted across reboots
- No secrets in source code

**Two-Level Connectivity:**
- **Level A (Setup ready)**: AP *or* STA connected → WebUI accessible
- **Level B (Operational)**: STA connected only → BLE/Fans/OTA enabled

**Important Technical Note (WML Backend):**
- `WiFi.mode(WIFI_AP_STA)` **must** be called before `ESPAsyncWebServer` starts
- Without this, FreeRTOS semaphore assertions fail at runtime
- Boot order: WiFi hardware init → WebServer creation → WiFiManagerLite/Portal init

### Installation (Arduino IDE)
Release builds use `tools/build.sh` (see [../README.md](../README.md)). The web server libraries are ESP Async WebServer 3.12.0 and Async TCP 3.5.0, not the 1.x `me-no-dev` packages.

---

## Project Status

### Current firmware: **3.0.3**

- **Boot System**: ✅ Fully functional
- **Web Server**: ✅ Fully functional
- **WebSocket Telemetry**: ✅ Fully functional
- **Firmware Updates**: ✅ Fully functional (HTTP `latest.json`; default URL is homewind.io, not GitHub)
- **WiFi Management**: ✅ Dual backend (Dev: fixed creds, Prod: Captive Portal; production is the default)
- **Settings Storage**: modules store their own NVS blobs. `SettingsStore` get/set are stubs; its `factoryReset()` clears the `homewind` namespace
- **BLE Sensor Relay**: ✅ HR, CSC, power, and the trainer mirror (on in release builds)
- **Fan Control**: ✅ Xiaomi or Dyson, set in Fan Setup (`HW_ENABLE_FAN_SETUP`)

### Compilation Status
- Release builds are `tools/build.sh` for Touch and Basic. Feature gates in `src/app/Config.h` default to on (web, BLE, fans, Dyson, fan setup, trainer mirror, OTA, display).

---

## Design Principles

### 1. **Modularity**
- Features are optional and feature-gated
- No dependencies between optional modules
- Each module can be enabled/disabled independently

### 2. **Non-Blocking Design**
- No `delay()` calls in main code paths
- Async operations where possible
- Deterministic boot sequence with timeouts

### 3. **Deterministic Behavior**
- Fixed boot phase order
- Predictable state transitions
- Timeout-based failure handling

### 4. **Resource Efficiency**
- Static buffers where possible
- PROGMEM for web assets (no RAM usage)
- Minimal heap allocation

### 5. **Maintainability**
- Clear module boundaries
- Consistent naming conventions
- Comprehensive documentation

---

## Architecture Overview

```
┌─────────────────────────────────────────────────────────┐
│                    Application Layer                     │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐  │
│  │  BLE Relay   │  │ Fan Control  │  │ Firmware OTA │  │
│  │   Manager    │  │   Manager    │  │   Manager    │  │
│  └──────────────┘  └──────────────┘  └──────────────┘  │
└─────────────────────────────────────────────────────────┘
┌─────────────────────────────────────────────────────────┐
│                      Core Services                       │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐  │
│  │     App      │  │ System State │  │   Settings   │  │
│  │ Coordinator  │  │  Management  │  │    Store     │  │
│  └──────────────┘  └──────────────┘  └──────────────┘  │
└─────────────────────────────────────────────────────────┘
┌─────────────────────────────────────────────────────────┐
│                      Web Layer                           │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐  │
│  │ Web Server   │  │ WebSocket    │  │  HTTP API    │  │
│  │              │  │ Telemetry    │  │  (Actions/   │  │
│  │              │  │              │  │  Settings)   │  │
│  └──────────────┘  └──────────────┘  └──────────────┘  │
└─────────────────────────────────────────────────────────┘
┌─────────────────────────────────────────────────────────┐
│                    Platform Layer                        │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐  │
│  │ WiFiService  │  │WiFiServiceWML│  │    NVS       │  │
│  │ (Dev Mode)   │  │ (Prod Mode)  │  │   Storage    │  │
│  └──────────────┘  └──────────────┘  └──────────────┘  │
│         ↑                 ↑                             │
│    HW_DEV_MODE=1    HW_DEV_MODE=0                       │
└─────────────────────────────────────────────────────────┘
```

See [02_ARCHITECTURE.md](./02_ARCHITECTURE.md) for detailed architecture documentation.

---

## File Structure

```
Homewind/
├── Homewind.ino              # Main sketch (minimal wiring)
├── library.properties        # Arduino library metadata
├── README.md                 # Quick start guide
├── CHANGELOG.md              # Version history
├── docs/                     # Comprehensive documentation (this directory)
├── webui_src/                # Web UI source files (HTML, CSS, JS)
├── tools/                    # Build scripts (web UI builder)
└── src/
    ├── generated/            # Auto-generated files (web assets as headers)
    ├── app/                  # Application coordinator
    │   ├── App.h/cpp         # Boot orchestrator
    │   ├── Config.h          # Feature gates and configuration
    │   └── BuildInfo.h       # Version/build metadata
    ├── core/                 # Core services
    │   ├── SystemState.h/cpp # Global state management
    │   ├── FirmwareUpdateManager.h/cpp # OTA update manager
    │   ├── FanController.h/cpp         # Fan controller (SmartMiFanAsync)
    │   ├── BLERelayManager.h/cpp       # BLE relay (HR, CSC, power)
    │   ├── MaintenanceMode.h/cpp       # Maintenance mode gate
    │   └── Timing.h          # Non-blocking timing utilities
    ├── web/                  # Web layer
    │   ├── WebServer.h/cpp   # Web server manager
    │   ├── WebSocketTelemetry.h/cpp    # WebSocket telemetry
    │   ├── ApiActions.h/cpp  # HTTP action handlers
    │   └── ApiSettings.h/cpp # HTTP settings handlers
    ├── wifi/                 # WiFi management (dual backend)
    │   ├── WiFiService.h/cpp     # Dev mode: fixed credentials
    │   └── WiFiServiceWML.h/cpp  # Prod mode: wifiMangerLite Captive Portal
    └── settings/             # Settings storage
        └── SettingsStore.h/cpp # Settings store (stub)
```

---

## Version Information

- **Current Version**: 1.4.18
- **Version Source**: `src/app/BuildInfo.h`
- **Build ID**: 20260124-011052
- **Release Status**: Beta

---

## License

[License information to be added]

---

## Contributing

[Contributing guidelines to be added]

---

## Next Steps

1. Read [02_ARCHITECTURE.md](./02_ARCHITECTURE.md) for system design details
2. Review [03_BOOT_FLOW.md](./03_BOOT_FLOW.md) to understand initialization
3. Check [07_DEVELOPMENT.md](./07_DEVELOPMENT.md) for setup instructions
4. Explore [04_COMPONENTS.md](./04_COMPONENTS.md) for implementation details

