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
constexpr int kMaxPendingShifts = 4;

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

// Shifts handed to the library and not yet reported back (owner task only).
class ShiftCounter : public hrc::RideTarget::Listener {
 public:
  void onTapDone(hrc::Command c, hrc::RideResult) override {
    if ((c == hrc::Command::ShiftUp || c == hrc::Command::ShiftDown) && pending > 0) pending--;
  }
  int pending = 0;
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

// Owner task only (after begin()).
hrc::RideControlSwitch* s_switch = nullptr;
hrc::RideTarget* s_target = nullptr;
ShiftCounter s_shifts;

StaticQueue_t s_queueBuf;
uint8_t s_queueStorage[kQueueLen * sizeof(Entry)];
QueueHandle_t s_queue = nullptr;
TaskHandle_t s_task = nullptr;

std::atomic<bool> s_started{false};
std::atomic<bool> s_mdnsBegun{false};
std::atomic<uint32_t> s_queueFull{0};

portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
Settings s_settings = {false, Protocol::Obc, Input::Touch, 0};  // s_mux
bool s_dirty = false;                                            // s_mux
Status s_status = {};                                            // s_mux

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

template <typename F>
bool change(F apply) {
  if (!s_started.load(std::memory_order_acquire) || MaintenanceMode::admissionClosed()) {
    return false;
  }
  portENTER_CRITICAL(&s_mux);
  apply(s_settings);
  s_dirty = true;
  portEXIT_CRITICAL(&s_mux);
  return true;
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
  target->setListener(&s_shifts);
  return target;
}

bool stopRequested() {
#if HW_ENABLE_FAN_SETUP
  if (FanSetupMode::enterPending()) return true;
#endif
  return MaintenanceMode::admissionClosed();
}

// Every stop: nothing stays pressed and no steer value is carried over to the next start.
void stopTarget() {
  s_switch->releaseAll();
  s_switch->select(nullptr, true);
}

struct Counters {
  uint32_t dropInput;
  uint32_t dropAge;
  uint32_t dropBurst;
  uint32_t maxGapMs;
  uint32_t stackFreeMin;
};

void runCommand(const Entry& e, Input input, Counters& c) {
  const Source source = static_cast<Source>(e.source);
  if ((source == Source::Touch && input != Input::Touch) || (source == Source::Karoo && input != Input::Karoo)) {
    c.dropInput++;
    return;
  }
  if (source == Source::Karoo && millis() - e.receivedMs > kMaxKarooAgeMs) {
    c.dropAge++;
    return;
  }
  switch (static_cast<Command>(e.command)) {
    case Command::ShiftUp:
    case Command::ShiftDown: {
      if (s_shifts.pending >= kMaxPendingShifts) {
        c.dropBurst++;
        return;
      }
      // Counted before the call: OBC may report the tap done inside shift().
      s_shifts.pending++;
      const auto dir = static_cast<Command>(e.command) == Command::ShiftUp ? hrc::ShiftDir::Up : hrc::ShiftDir::Down;
      if (s_switch->shift(dir) != hrc::RideResult::Sent && s_shifts.pending > 0) s_shifts.pending--;
      break;
    }
    case Command::TurnLeft:
      s_switch->turn(hrc::SteerDir::Left);
      break;
    case Command::TurnRight:
      s_switch->turn(hrc::SteerDir::Right);
      break;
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
  portEXIT_CRITICAL(&s_mux);
  uint32_t lastLoopMs = millis();
  uint32_t lastStackCheckMs = lastLoopMs - kStackCheckMs;

  for (;;) {
    portENTER_CRITICAL(&s_mux);
    const bool enabled = s_settings.enabled;
    const Input wantedInput = fixedInput(s_settings.input);
    portEXIT_CRITICAL(&s_mux);

    if (wantedInput != input) {
      input = wantedInput;
      s_switch->releaseAll();
    }
    const bool run = enabled && !stopRequested();
    const bool mdnsBegun = s_mdnsBegun.exchange(false);
    if (running && (!run || mdnsBegun)) {
      stopTarget();
      running = false;
    }
    if (run && !running) {
      s_switch->select(s_target);
      running = true;
    }

    Entry e;
    while (xQueueReceive(s_queue, &e, 0) == pdTRUE) {
      runCommand(e, input, c);
    }

    const uint32_t now = millis();
    if (now - lastLoopMs > c.maxGapMs) c.maxGapMs = now - lastLoopMs;
    s_switch->loop(now);
    lastLoopMs = now;

    if (now - lastStackCheckMs >= kStackCheckMs) {
      lastStackCheckMs = now;
      c.stackFreeMin = uxTaskGetStackHighWaterMark(nullptr);
    }

    const hrc::RideState state = s_switch->state();
    portENTER_CRITICAL(&s_mux);
    s_status.state = static_cast<StateKind>(state.kind);
    memcpy(s_status.app, state.app, sizeof(s_status.app));
    s_status.input = input;
    s_status.dropInput = c.dropInput;
    s_status.dropAge = c.dropAge;
    s_status.dropBurst = c.dropBurst;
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
  if (!load(cfg)) {
    cfg = {false, Protocol::Obc, Input::Touch, newSerialBase()};
    if (!save(cfg)) {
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
  const bool dirty = s_dirty;
  s_dirty = false;
  const Settings cfg = s_settings;
  portEXIT_CRITICAL(&s_mux);
  if (!dirty) {
    return;
  }
  // From maintenance REQUESTED on, NVS stays untouched (a factory reset erases it).
  if (MaintenanceMode::admissionClosed()) {
    HW_DEBUG_PRINTLN("[RideControl] Queued change discarded (maintenance)");
    return;
  }
  if (!save(cfg)) {
    HW_ERROR_PRINTLN("[RideControl] Failed to save to NVS");
  }
}

bool setEnabled(bool on) {
  return change([on](Settings& s) { s.enabled = on; });
}

bool setInput(Input input) {
#if HW_ENABLE_DISPLAY
  return change([input](Settings& s) { s.input = input; });
#else
  (void)input;
  return false;
#endif
}

bool setProtocol(Protocol protocol) {
  return change([protocol](Settings& s) { s.protocol = protocol; });
}

bool zwiftReset() {
  const uint32_t base = newSerialBase();
  return change([base](Settings& s) { s.serialBase = base; });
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

void noteMdnsBegun() {
  s_mdnsBegun.store(true);
}

void status(Status& out) {
  portENTER_CRITICAL(&s_mux);
  out = s_status;
  out.enabled = s_settings.enabled;
  portEXIT_CRITICAL(&s_mux);
  out.companion = false;
  out.dropQueueFull = s_queueFull.load(std::memory_order_relaxed);
}

}  // namespace RideControl

#endif  // HW_ENABLE_RIDE_CONTROL
