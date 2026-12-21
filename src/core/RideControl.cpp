/**
 * @file RideControl.cpp
 * @brief Virtual Ride Control: owner of the HomewindRideControl library objects.
 */

#include "RideControl.h"

#if HW_ENABLE_RIDE_CONTROL
#include <HomewindRideControl.h>

#include <Arduino.h>
#include <Preferences.h>
#include <atomic>
#include <new>
#include <string.h>
#include <utility>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include "Crc16.h"
#include "DebugLog.h"
#include "MaintenanceMode.h"
#if HW_ENABLE_FAN_SETUP
#include "FanSetupMode.h"
#endif

namespace RideControl {
namespace {

constexpr const char* kNvsNamespace = "homewind";
constexpr const char* kNvsKey = "ride_ctl";
constexpr uint8_t kNvsVersion = 1;

#pragma pack(push, 1)
struct NvsData {
  uint8_t version;
  uint8_t enabled;
  uint8_t protocol;     // Protocol
  uint8_t input;        // Input
  uint32_t serialBase;  // never 0
  uint16_t crc16;       // CRC16-CCITT over all bytes before it
};
#pragma pack(pop)

static_assert(sizeof(NvsData) == 10, "NvsData size mismatch");

constexpr uint32_t kStackBytes = 8192;
constexpr UBaseType_t kTaskPriority = 2;  // above the loop task (1)
constexpr BaseType_t kTaskCore = 1;
constexpr TickType_t kPeriodTicks = pdMS_TO_TICKS(5);
constexpr uint32_t kStackCheckMs = 1000;
constexpr size_t kQueueLen = 8;
constexpr uint32_t kMaxKarooAgeMs = 1500;
constexpr int kMaxPendingTaps = 4;
constexpr uint32_t kSaveRetryMs = 5000;

static_assert(kAppNameMax == hrc::RideState::kMaxApp, "app name buffer");
static_assert(static_cast<uint8_t>(StateKind::Off) == hrc::RideState::Off &&
                  static_cast<uint8_t>(StateKind::NoWifi) == hrc::RideState::NoWifi &&
                  static_cast<uint8_t>(StateKind::Waiting) == hrc::RideState::Waiting &&
                  static_cast<uint8_t>(StateKind::App) == hrc::RideState::App &&
                  static_cast<uint8_t>(StateKind::Lost) == hrc::RideState::Lost,
              "StateKind mirrors hrc::RideState::Kind");

struct Settings {
  bool enabled;
  Protocol protocol;
  Input input;
  uint32_t serialBase;
};

struct Entry {
  uint8_t source;      // Source
  uint8_t command;     // Command
  int16_t value;
  uint32_t receivedMs;
};

// Taps handed to the library and not yet done (owner task only): shifts until onTapDone(), a
// turn for its hold time or until releaseAll() (the library reports no end for a turn).
class TapCounter : public hrc::RideTarget::Listener {
 public:
  void onTapDone(hrc::Command c, hrc::RideResult r) override {
    if ((c == hrc::Command::ShiftUp || c == hrc::Command::ShiftDown) && shifts > 0) {
      shifts--;
      if (r != hrc::RideResult::Sent && !releasing) notSent++;
    }
  }
  // loopMs: the time passed to the last library loop(). The library ends a turn in the first
  // loop() at or past its end, so it counts until then.
  int pending(uint32_t loopMs) {
    if (turnActive && static_cast<int32_t>(loopMs - turnEndMs) >= 0) turnActive = false;
    return shifts + (turnActive ? 1 : 0);
  }
  int shifts = 0;
  uint32_t notSent = 0;
  bool turnActive = false;
  uint32_t turnEndMs = 0;
  bool releasing = false;  // the taps releaseAll() drops are not counted as not sent
};

struct ZwiftParts {
  hrc::Controller controller;
  hrc::NetTransport transport;
  hrc::ZwiftTarget target;
  ZwiftParts(const hrc::Config& cfg, const hrc::NetConfig& net)
      : controller(cfg), transport(controller, net), target(transport, controller) {}
};

struct ObcParts {
  hrc::ObcServer server;
  hrc::ObcTarget target;
  explicit ObcParts(const hrc::ObcConfig& cfg) : server(), target(server, cfg) {}
};

// Owner task only (after begin()); s_switch->reannounce() from any task.
hrc::RideControlSwitch* s_switch = nullptr;
hrc::RideTarget* s_target = nullptr;
TapCounter s_taps;
bool s_mdnsLive = false;  // s_mdnsUp as read at the start of the owner task's pass

StaticQueue_t s_queueBuf;
uint8_t s_queueStorage[kQueueLen * sizeof(Entry)];
QueueHandle_t s_queue = nullptr;
TaskHandle_t s_task = nullptr;

std::atomic<bool> s_started{false};
std::atomic<uint32_t> s_queueFull{0};
// Written before the other side's flag is read (both seq_cst): of the owner task and the
// maintenance coordinator / Wi-Fi service, at least one sees the other's store.
std::atomic<bool> s_stopped{true};
std::atomic<bool> s_mdnsUp{false};
std::atomic<bool> s_mdnsBusy{false};

portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
Settings s_settings = {false, Protocol::Obc, Input::Touch, 0};  // s_mux
uint32_t s_changeSeq = 0;                                        // s_mux
uint32_t s_savedSeq = 0;                                         // s_mux
// Every switch-off and input change, so the owner task sees one undone before its next pass.
uint32_t s_offSeq = 0;                                           // s_mux
uint32_t s_inputSeq = 0;                                         // s_mux
bool s_restartWanted = false;                                    // s_mux
bool s_saveFailed = false;                                       // s_mux
Status s_status = {};                                            // s_mux

// Loop task only.
bool s_saveRetryWait = false;
uint32_t s_saveFailedMs = 0;

Input fixedInput(Input stored) {
#if HW_ENABLE_DISPLAY
  return stored;
#else
  (void)stored;
  return Input::Karoo;
#endif
}

uint32_t newSerialBase() {
  uint32_t v;
  do {
    v = esp_random();
  } while (v == 0);
  return v;
}

bool load(Settings& out) {
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, true)) {
    return false;
  }
  NvsData d;
  const bool read = prefs.getBytesLength(kNvsKey) == sizeof(d) && prefs.getBytes(kNvsKey, &d, sizeof(d)) == sizeof(d);
  prefs.end();
  if (!read || d.version != kNvsVersion ||
      d.crc16 != Crc16::calcCRC16(reinterpret_cast<const uint8_t*>(&d), sizeof(d) - sizeof(d.crc16)) ||
      d.enabled > 1 || d.protocol > static_cast<uint8_t>(Protocol::Zwift) ||
      d.input > static_cast<uint8_t>(Input::Karoo) || d.serialBase == 0) {
    return false;
  }
  out.enabled = d.enabled != 0;
  out.protocol = static_cast<Protocol>(d.protocol);
  out.input = static_cast<Input>(d.input);
  out.serialBase = d.serialBase;
  return true;
}

bool save(const Settings& s) {
  NvsData d;
  memset(&d, 0, sizeof(d));
  d.version = kNvsVersion;
  d.enabled = s.enabled ? 1 : 0;
  d.protocol = static_cast<uint8_t>(s.protocol);
  d.input = static_cast<uint8_t>(s.input);
  d.serialBase = s.serialBase;
  d.crc16 = Crc16::calcCRC16(reinterpret_cast<const uint8_t*>(&d), sizeof(d) - sizeof(d.crc16));
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) {
    return false;
  }
  const size_t written = prefs.putBytes(kNvsKey, &d, sizeof(d));
  prefs.end();
  return written == sizeof(d);
}

// skip runs under s_mux: when it returns true, the change is accepted without being applied.
template <typename F, typename S>
bool change(F apply, bool restart, S skip) {
  if (!s_started.load(std::memory_order_acquire) || MaintenanceMode::admissionClosed()) {
    return false;
  }
  portENTER_CRITICAL(&s_mux);
  // Under s_mux: loop() requests its restart under it only when no newer change is unsaved.
  if (MaintenanceMode::restartPending()) {
    portEXIT_CRITICAL(&s_mux);
    return false;
  }
  if (!skip()) {
    apply(s_settings);
    s_changeSeq++;
    s_restartWanted = s_restartWanted || restart;
  }
  portEXIT_CRITICAL(&s_mux);
  return true;
}

template <typename F>
bool change(F apply, bool restart) {
  return change(apply, restart, [] { return false; });
}

// Built once at boot and never destroyed: PSRAM when present (only the owner task touches it).
template <typename T, typename... Args>
T* construct(Args&&... args) {
  const uint32_t caps = psramFound() ? (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  void* mem = heap_caps_aligned_alloc(alignof(T), sizeof(T), caps);
  return mem ? new (mem) T(std::forward<Args>(args)...) : nullptr;
}

#if HW_ENABLE_DEBUG_LOGS
void logLine(void*, const char* line) {
  HW_DEBUG_PRINTF("[RideControl] %s\n", line);
}
#endif

#if HW_WIFI_BACKEND_WML
// The library adds and removes its mDNS service only while this says up or on the change.
bool wifiProbe(void*) {
  return s_mdnsLive;
}
#endif

hrc::RideTarget* buildTarget(const Settings& cfg) {
  // The device address as examples/WiFi derives it; OBC uses the same one (same name suffix).
  hrc::Config zcfg;
  hrc::defaultConfig(hrc::Path::Network, zcfg);
  const uint64_t mac = ESP.getEfuseMac();
  uint8_t base[6];
  for (int i = 0; i < 6; ++i) base[i] = static_cast<uint8_t>(mac >> (8 * i));
  zcb::deriveAddress(base, zcfg.name, zcfg.deviceId, 0, zcfg.addr);

  hrc::NetworkTarget* target = nullptr;
  if (cfg.protocol == Protocol::Zwift) {
    hrc::NetConfig net;
    hrc::defaultNetConfig(net);
    net.ownsMdns = false;
    net.serialBase = cfg.serialBase;
    ZwiftParts* parts = construct<ZwiftParts>(zcfg, net);
    if (!parts) return nullptr;
#if HW_ENABLE_DEBUG_LOGS
    parts->transport.setLog(&Serial);
#endif
    target = &parts->target;
  } else {
    hrc::ObcConfig ocfg;
    memcpy(ocfg.addr, zcfg.addr, sizeof(ocfg.addr));
    ocfg.ownsMdns = false;
    ObcParts* parts = construct<ObcParts>(ocfg);
    if (!parts) return nullptr;
#if HW_ENABLE_DEBUG_LOGS
    parts->server.setLog(&Serial);
#endif
    target = &parts->target;
  }
#if HW_ENABLE_DEBUG_LOGS
  target->setLifecycleLog(logLine, nullptr);
#endif
#if HW_WIFI_BACKEND_WML
  target->setWifiProbe(wifiProbe, nullptr);
#endif
  target->setListener(&s_taps);
  return target;
}

bool stopRequested() {
#if HW_ENABLE_FAN_SETUP
  if (FanSetupMode::enterPending()) return true;
#endif
  return MaintenanceMode::admissionClosed() || MaintenanceMode::restartPending();
}

// The library ends a running turn and reports every pending tap FAILED through onTapDone().
void releaseAll() {
  s_taps.releasing = true;
  s_switch->releaseAll();
  s_taps.releasing = false;
  s_taps.turnActive = false;
}

// Every stop: nothing stays pressed and no steer value is carried over to the next start.
void stopTarget() {
  releaseAll();
  s_switch->select(nullptr, true);
}

struct Counters {
  uint32_t dropInput;
  uint32_t dropAge;
  uint32_t dropBurst;
  uint32_t dropStopped;
  uint32_t maxGapMs;
  uint32_t stackFreeMin;
};

// Commands that arrive while no target runs never reach the switch (it would keep a steer).
void dropQueued(Counters& c) {
  Entry e;
  for (size_t i = 0; i < kQueueLen && xQueueReceive(s_queue, &e, 0) == pdTRUE; ++i) {
    c.dropStopped++;
  }
}

void runCommand(const Entry& e, Input input, uint32_t loopMs, Counters& c) {
  const Source source = static_cast<Source>(e.source);
  if ((source == Source::Touch && input != Input::Touch) || (source == Source::Karoo && input != Input::Karoo)) {
    c.dropInput++;
    return;
  }
  if (source == Source::Karoo && millis() - e.receivedMs > kMaxKarooAgeMs) {
    c.dropAge++;
    return;
  }
  const Command command = static_cast<Command>(e.command);
  switch (command) {
    case Command::ShiftUp:
    case Command::ShiftDown: {
      if (s_taps.pending(loopMs) >= kMaxPendingTaps) {
        c.dropBurst++;
        return;
      }
      // Counted before the call; a shift not SENT gets no onTapDone().
      s_taps.shifts++;
      const hrc::RideResult r = s_switch->shift(command == Command::ShiftUp ? hrc::ShiftDir::Up : hrc::ShiftDir::Down);
      if (r != hrc::RideResult::Sent) {
        if (s_taps.shifts > 0) s_taps.shifts--;
        if (r == hrc::RideResult::Failed) c.dropBurst++;
        else if (r == hrc::RideResult::NoApp) s_taps.notSent++;
      }
      break;
    }
    case Command::TurnLeft:
    case Command::TurnRight: {
      if (s_taps.pending(loopMs) >= kMaxPendingTaps) {
        c.dropBurst++;
        return;
      }
      const hrc::RideResult r = s_switch->turn(command == Command::TurnLeft ? hrc::SteerDir::Left : hrc::SteerDir::Right);
      if (r == hrc::RideResult::Sent) {
        // The library times the turn from its last loop() as well.
        s_taps.turnActive = true;
        s_taps.turnEndMs = loopMs + hrc::kTurnHoldMs;
      } else if (r == hrc::RideResult::Failed) {
        c.dropBurst++;
      } else if (r == hrc::RideResult::NoApp) {
        s_taps.notSent++;
      }
      break;
    }
    case Command::SteerLeft:
    case Command::SteerRight: {
      const auto dir = static_cast<Command>(e.command) == Command::SteerLeft ? hrc::SteerDir::Left : hrc::SteerDir::Right;
      if (e.value >= kSteerFull) {
        s_switch->steer(dir);
      } else {
        s_switch->steer(dir, e.value / static_cast<double>(kSteerFull));
      }
      break;
    }
    case Command::SteerNone:
      s_switch->steer(hrc::SteerDir::None);
      break;
  }
}

// Runs the library. Its stack may be in PSRAM: this task must never write flash (NVS saves
// run in loop() on the loop task).
void taskMain(void*) {
  Counters c = {};
  bool running = false;
  portENTER_CRITICAL(&s_mux);
  Input input = fixedInput(s_settings.input);
  uint32_t offSeq = s_offSeq;
  uint32_t inputSeq = s_inputSeq;
  portEXIT_CRITICAL(&s_mux);
  uint32_t lastLoopMs = millis();
  uint32_t lastStackCheckMs = lastLoopMs - kStackCheckMs;

  for (;;) {
    s_mdnsBusy.store(true);
    s_mdnsLive = s_mdnsUp.load();

    portENTER_CRITICAL(&s_mux);
    const bool enabled = s_settings.enabled;
    const Input wantedInput = fixedInput(s_settings.input);
    const uint32_t wantedOffSeq = s_offSeq;
    const uint32_t wantedInputSeq = s_inputSeq;
    portEXIT_CRITICAL(&s_mux);

    if (wantedInputSeq != inputSeq) {
      inputSeq = wantedInputSeq;
      input = wantedInput;
      releaseAll();
    }
    const bool run = enabled && !stopRequested();
    // Switched off since the last pass, even if on again: stop, then start below.
    if (running && (!run || wantedOffSeq != offSeq)) {
      stopTarget();
      running = false;
    }
    offSeq = wantedOffSeq;
    if (!running) {
      dropQueued(c);
      if (run) {
        s_stopped.store(false);
        if (!stopRequested()) {
          s_switch->select(s_target);
          running = true;
        }
      }
    }

    Entry e;
    for (size_t i = 0; running && i < kQueueLen && xQueueReceive(s_queue, &e, 0) == pdTRUE; ++i) {
      runCommand(e, input, lastLoopMs, c);
    }

    const uint32_t now = millis();
    if (now - lastLoopMs > c.maxGapMs) c.maxGapMs = now - lastLoopMs;
    s_switch->loop(now);
    lastLoopMs = now;

    if (now - lastStackCheckMs >= kStackCheckMs) {
      lastStackCheckMs = now;
      c.stackFreeMin = uxTaskGetStackHighWaterMark(nullptr);
    }

    s_stopped.store(!running);
    s_mdnsBusy.store(running && s_mdnsLive);

    const hrc::RideState state = s_switch->state();
    portENTER_CRITICAL(&s_mux);
    s_status.state = static_cast<StateKind>(state.kind);
    memcpy(s_status.app, state.app, sizeof(s_status.app));
    s_status.input = input;
    s_status.dropInput = c.dropInput;
    s_status.dropAge = c.dropAge;
    s_status.dropBurst = c.dropBurst;
    s_status.dropStopped = c.dropStopped;
    s_status.dropNotSent = s_taps.notSent;
    s_status.stackFreeMin = c.stackFreeMin;
    s_status.maxLoopGapMs = c.maxGapMs;
    portEXIT_CRITICAL(&s_mux);

    vTaskDelay(kPeriodTicks);
  }
}

}  // namespace

bool begin() {
  if (s_started.load(std::memory_order_acquire)) {
    return true;
  }
  Settings cfg = {false, Protocol::Obc, Input::Touch, 0};
  bool unsaved = false;
  if (!load(cfg)) {
    cfg = {false, Protocol::Obc, Input::Touch, newSerialBase()};
    unsaved = !save(cfg);
    if (unsaved) {
      HW_ERROR_PRINTLN("[RideControl] Failed to save to NVS");
    }
  }
  cfg.input = fixedInput(cfg.input);

  s_queue = xQueueCreateStatic(kQueueLen, sizeof(Entry), s_queueStorage, &s_queueBuf);
  s_switch = construct<hrc::RideControlSwitch>();
  s_target = s_switch ? buildTarget(cfg) : nullptr;
  if (!s_queue || !s_target) {
    HW_ERROR_PRINTLN("[RideControl] Not started: out of memory");
    return false;
  }
#if HW_ENABLE_DEBUG_LOGS
  s_switch->setLog(logLine, nullptr);
#endif

  portENTER_CRITICAL(&s_mux);
  s_settings = cfg;
  s_changeSeq = unsaved ? 1 : 0;  // loop() retries the save
  s_saveFailed = unsaved;
  s_status.protocol = cfg.protocol;
  s_status.input = cfg.input;
  portEXIT_CRITICAL(&s_mux);

  BaseType_t ok;
  if (psramFound()) {
    ok = xTaskCreatePinnedToCoreWithCaps(taskMain, "ride_ctl", kStackBytes, nullptr, kTaskPriority, &s_task,
                                         kTaskCore, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  } else {
    ok = xTaskCreatePinnedToCore(taskMain, "ride_ctl", kStackBytes, nullptr, kTaskPriority, &s_task, kTaskCore);
  }
  if (ok != pdPASS) {
    HW_ERROR_PRINTLN("[RideControl] Not started: task");
    return false;
  }
  s_started.store(true, std::memory_order_release);
  HW_DEBUG_PRINTF("[RideControl] enabled=%u protocol=%u input=%u\n", cfg.enabled ? 1u : 0u,
                  static_cast<unsigned>(cfg.protocol), static_cast<unsigned>(cfg.input));
  return true;
}

void loop() {
  if (!s_started.load(std::memory_order_acquire)) {
    return;
  }
  portENTER_CRITICAL(&s_mux);
  const uint32_t seq = s_changeSeq;
  const bool dirty = seq != s_savedSeq;
  const bool restart = s_restartWanted;
  const Settings cfg = s_settings;
  portEXIT_CRITICAL(&s_mux);
  // From maintenance REQUESTED on, NVS stays untouched (a factory reset erases it).
  if (!dirty || MaintenanceMode::admissionClosed()) {
    return;
  }
  const uint32_t now = millis();
  if (s_saveRetryWait && now - s_saveFailedMs < kSaveRetryMs) {
    return;
  }
  const bool ok = save(cfg);
  bool restarting = false;
  portENTER_CRITICAL(&s_mux);
  s_saveFailed = !ok;
  if (ok) s_savedSeq = seq;
  // A change accepted during the save is saved first; from the request on, change() refuses.
  // Maintenance admitted since the check above owns the restart: none is requested. Lock order:
  // s_mux, then the maintenance lock.
  if (ok && restart && seq == s_changeSeq) {
    restarting = MaintenanceMode::requestRestartIfIdle();
  }
  portEXIT_CRITICAL(&s_mux);
  s_saveRetryWait = !ok;
  if (!ok) {
    s_saveFailedMs = now;
    HW_ERROR_PRINTLN("[RideControl] Failed to save to NVS, retrying");
    return;
  }
  if (restarting) {
    HW_DEBUG_PRINTLN("[RideControl] Saved, restarting");
  }
}

bool setEnabled(bool on) {
  return change([on](Settings& s) {
    if (s.enabled && !on) s_offSeq++;
    s.enabled = on;
  }, false);
}

bool setInput(Input input) {
#if HW_ENABLE_DISPLAY
  return change([input](Settings& s) {
    if (s.input != input) s_inputSeq++;
    s.input = input;
  }, false);
#else
  (void)input;
  return false;
#endif
}

bool setProtocol(Protocol protocol) {
  return change([protocol](Settings& s) { s.protocol = protocol; }, true,
                [protocol] { return !s_restartWanted && s_status.protocol == protocol; });
}

bool zwiftReset() {
  const uint32_t base = newSerialBase();
  return change([base](Settings& s) { s.serialBase = base; }, true);
}

bool post(Source source, Command command, int16_t value) {
  if (!s_started.load(std::memory_order_acquire)) {
    return false;
  }
  const Entry e = {static_cast<uint8_t>(source), static_cast<uint8_t>(command), value, millis()};
  if (xQueueSend(s_queue, &e, 0) == pdTRUE) {
    return true;
  }
  s_queueFull.fetch_add(1, std::memory_order_relaxed);
  return false;
}

void setMdnsUp(bool up) {
  s_mdnsUp.store(up);
}

bool mdnsIdle() {
  return !s_mdnsBusy.load();
}

void mdnsRestarted() {
  if (s_started.load(std::memory_order_acquire)) {
    s_switch->reannounce();
  }
}

bool stopped() {
  return s_stopped.load();
}

void status(Status& out) {
  portENTER_CRITICAL(&s_mux);
  out = s_status;
  out.enabled = s_settings.enabled;
  out.saveFailed = s_saveFailed;
  out.restartPending = s_restartWanted;
  portEXIT_CRITICAL(&s_mux);
  out.companion = false;
  out.dropQueueFull = s_queueFull.load(std::memory_order_relaxed);
}

}  // namespace RideControl

#endif  // HW_ENABLE_RIDE_CONTROL
