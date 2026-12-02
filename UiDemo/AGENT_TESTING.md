# Testing the Homewind UI demo (agent brief)

You test the Homewind WebUI in a browser without an ESP32. `demo.html` (main page) and `setup-demo.html` (fan setup page) load the production files `../webui_src/app.css`, `app.js` and `setup.js` and replace WebSocket and `fetch` with a mock. Everything you see is the real UI; only the device behind it is fake. Details of the mock: [README.md](README.md).

## Rules

- Use only the fake data of the demo (IPs `192.168.1.50`–`.59`, serials `XXX-EU-DEMO…`, device id `deadbeef0001`). Invented tokens and passwords are fine; never enter real credentials.
- Report findings; do not change `webui_src/` or the demo files unless you were asked to.
- The demo shows firmware 2.7.0. That is the demo's fixed value, not a bug.

## Start

```
cd Homewind
python3 -m http.server 8765 --bind 127.0.0.1
```

Open `http://127.0.0.1:8765/UiDemo/demo.html`. A `file://` page works too, but a local server is more reliable.

State lives in `sessionStorage` of the tab (`hw_ui_demo_v1`, setup keys `hw_setup_demo`, `hw_setup_session`, `hw_setup_open`). A new tab or browser context starts empty; **Reset** clears it.

## Toolbar on and off (screenshots)

| Way | Effect |
|-----|--------|
| **Hide (H)** button | Hides the bar. |
| Key **H** | Toggles the bar (ignored while typing in a field). |
| `?bar=0` / `?bar=1` | Hides / shows the bar on load, e.g. `demo.html?bar=0`. |

The choice holds for the tab, also across reloads and between `demo.html` and `setup-demo.html`. With the bar hidden the page has its production padding (16 px), so screenshots look like the device. Calls from the console (`Demo.…`, `SetupDemo.…`) work with the bar hidden.

## Main page (`demo.html`)

Each toolbar button has a console call; use the call when the bar is hidden.

| Button | Console | What to check |
|--------|---------|---------------|
| 75 / 95 / 120 | `Demo.setHR(95)` | HR value, fan speed and dots follow; connects the demo HR sensor if needed. |
| OFF | `Demo.setHR(0)` | HR shows "--", "No HR sensor" state. |
| Sim / Stop | `Demo.toggleHRSim()` | Warm-up, climb, plateau, cool-down; fan reacts over time. |
| HR on / HR off | `Demo.connectSensor('hr')` / `Demo.disconnectSensor('hr')` | Sensor list, HR card. |
| CSC | `Demo.connectSensor('csc')` | Power and cadence card appears (cadence only). |
| PWR | `Demo.connectSensor('pwr')` | Power column; cadence marked as from the power meter without CSC. |
| + Xiaomi / + Dyson | `Demo.addFan('xiaomi', 'Desk')` | Fan card with name, model or serial, IP. The button asks for a name; the console call needs one. |
| Active / Inactive / Error | `Demo.setFanState(0, 'ACTIVE')` (`INACTIVE`, `ERROR`) | First fan's card state. |
| Rejected | `Demo.setFanRejected(0)` | "Token rejected" (Xiaomi) or "Password rejected" (Dyson), "Tap the fan". |
| Toggle | `Demo.toggleFan(0)` | Switch on the first fan card. |
| None / Xiaomi / Dyson | `Demo.setFanType('dyson')` | Reloads; button "Setup Fans" / "Setup Xiaomi Fans" / "Setup Dyson Fans", manufacturer line. |
| FW: current / FW: 2.8.0 | `Demo.toggleFirmwareUpdate()` | Result of the next **Update Firmware** check: up to date, or an update with download progress. |
| Setup failed | `Demo.showFanSetupFailed()` | Reloads and shows "Fans Not Saved" once. |
| Console | `Demo.toggleConsole()` | Mock log at the bottom (hide it for screenshots). |
| Reset | `Demo.resetState()` | Empty demo, reload. |
| — | `Demo.getState()` | Current fake device state. |

### Flows in the UI itself

- **Heart rate range:** Min HR / Max HR pickers; the values come back from the mock.
- **Fan mode:** Pure, Smart, Hybrid. Hybrid needs an HR sensor, a power source (PWR or trainer) and Min/Max HR at least 30 bpm apart; otherwise the UI shows the reason ("Hybrid needs …"). With Hybrid: FTP picker and Cool-down XS–XL.
- **Fan cards:** tap a card for the detail dialog (model or serial, IP, rejected key), **Edit** opens the fan setup at that slot. A fan without a name shows "Fan N".
- **Setup Fans:** asks for the manufacturer while none is set, then "Switch to Fan Setup", then opens `setup-demo.html`.
- **Setup Sensors:** discovery lists fake sensors (HR: Polar H10 Demo, Wahoo TICKR Demo; CSC: Wahoo Cadence Demo; PWR: Assioma Demo, Kickr Core Demo); save, connect, disconnect, delete. Trainer setup reads a trainer and then restarts like the device.
- **Update Firmware:** check, download progress, install; the page reloads, the version stays 2.7.0.
- **Restart & Reset:** Restart Homewind, Reset Wi-Fi, Reset Fan Setup (deletes the fans and the manufacturer), Factory Reset ("Erase Everything", then a success report). Each reloads after the usual wait.

## Fan setup page (`setup-demo.html`)

Reach it through **Setup Fans** on the main page; opening it directly shows "Running on Another Device" (no session).

| Button | Console | What to check |
|--------|---------|---------------|
| Xiaomi / Dyson | `SetupDemo.setMaker('dyson')` | Rebuilds the draft from that maker's demo fans, reloads. |
| Other device | `SetupDemo.otherDevice()` | Next state is `403 no_session`: "Running on Another Device". |
| Save failed | `SetupDemo.saveFailed()` | "Fans Not Saved" dialog; Done does not write the fans back. |
| Login error | `SetupDemo.armLoginError()` | The next login ends with the firmware error text ("Xiaomi rejected the login. Try again."; for Dyson the page shows a hint to check the email and country, or the code and password, instead of the HTTP 401 text). |
| Console | `SetupDemo.toggleConsole()` | Mock log. |
| Reset | `SetupDemo.reset()` | Clears everything, back to `demo.html`. |

### Scripted logins and fans

**Xiaomi:** pick a region (scroll wheel) or Automatic, **Get QR Code**, a fake QR appears, then "Login confirmed. Getting access…", region search ("Searching region n of m…"), fan list. Automatic walks the regions `de, i2, us, sg, ru, in, tw, cn`.

| Fan | Model | Connection check |
|-----|-------|------------------|
| Desk Fan | zhimi.fan.za5 | Connected |
| Bedroom Fan | dmaker.fan.p33 | Connected |
| Hall Fan | zhimi.fan.za4 | Not reachable ("Save Anyway" / "Discard") |

**Dyson:** email, "Code sent by email", code, password, fan list. A second code request within 60 s answers "wait" with the seconds left.

| Fan | Product type | Result |
|-----|--------------|--------|
| Living Room | 438 | Connected |
| Office | 438 | Connected |
| Loft | 438 | Not reachable |
| Old Fan | 999 | "Not supported", cannot be added |

The connection check runs about 2 s with a spinner, then "Fan Saved" or the result. **Enter Manually** takes a Xiaomi token (32 characters) or a Dyson serial, product type, MQTT password and IP; secrets are checked and dropped (only their length stays).

### What to try

- Add a fan to a free slot; replace a fan (the current one is marked "Current"); remove a fan (confirmation); add a removed fan again.
- Fill all four slots (`full`); a fan already in another slot is hidden from the list.
- "Continue in Background" during a check; Done while a change is not stored (it asks first).
- **Done:** about 8 s restart wait inside `setup.js`, then back to `demo.html` with the new fans.
- Start from a fan card's **Edit**: the page opens at that slot.

## Screenshots

- Hide the bar (`?bar=0`) and the console.
- Viewports used so far: iPhone 14 390×844, iPhone 17 Pro 402×874, device scale factor 3; desktop as needed.
- `Demo.addFan` with a name only, otherwise a browser `prompt` blocks automation (accept dialogs: in Puppeteer `page.on('dialog', d => d.accept())`).
- Transient texts ("Login confirmed…", "Fan Saved") last about a second; do not make a test fail only because one was missed.

## Not testable here

- Real devices, Xiaomi or Dyson clouds, real QR codes, the Touch display, BLE, OTA flashing, heap behaviour.
- Session cookies (the demo keeps the session in `sessionStorage`).
- Anything beyond the scripted fans above; `rejected` and `no_ip` check results are accepted by the code paths but not scripted.
