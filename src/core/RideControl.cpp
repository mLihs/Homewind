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
#include <lwip/priv/tcpip_priv.h>
#include <lwip/udp.h>
#include "Crc16.h"
#include "DebugLog.h"
#include "KarooChannel.h"
#include "MaintenanceMode.h"
#if HW_ENABLE_FAN_SETUP
#include "FanSetupMode.h"
#endif
#if HW_ENABLE_DISPLAY
#include <homewind_steer.h>
#endif

namespace RideControl {
namespace {

constexpr const char* kNvsNamespace = "homewind";
constexpr const char* kNvsKey = "ride_ctl";
constexpr uint8_t kNvsVersion = 1;
// Outside the blob: it keeps version 1.
constexpr const char* kNvsSteerStartKey = "ride_dz";  // uint8, 0.1 degrees
#if HW_ENABLE_DISPLAY
constexpr const char* kNvsGyroKey = "ride_gyro";      // uint8 0|1
constexpr const char* kNvsRotationKey = "ride_rot";   // uint8 0 normal, 1 180 degrees
#endif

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
constexpr uint32_t kKarooOpenRetryMs = 1000;
const hw::karoo::SteerParams kSteerParams = {HW_RC_STEER_START_DECIDEG, HW_RC_STEER_FULL_DECIDEG,
                                             HW_RC_STEER_RELEASE_DECIDEG, HW_RC_STEER_SMOOTH_MS,
                                             HW_RC_STEER_STEP_PERMILLE};

static_assert(kAppNameMax == hrc::RideState::kMaxApp, "app name buffer");
static_assert(kKarooDropReasons == hw::karoo::kDropReasons, "Karoo drop counters");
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
  bool gyro;          // Touch only
  uint8_t steerStart;
  bool gyroRotated;   // Touch only
};

constexpr Settings kDefaults = {false, Protocol::Obc, Input::Touch, 0, false, kSteerStartDefault, false};

struct Entry {
  uint8_t source;      // Source
  uint8_t command;     // Command
  int16_t value;
  uint32_t receivedMs;
  uint32_t session;    // Karoo: the session generation the event was checked under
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
Settings s_settings = kDefaults;                                 // s_mux
uint32_t s_changeSeq = 0;                                        // s_mux
uint32_t s_savedSeq = 0;                                         // s_mux
// Every switch-off and input change, so the owner task sees one undone before its next pass.
uint32_t s_offSeq = 0;                                           // s_mux
uint32_t s_inputSeq = 0;                                         // s_mux
bool s_restartWanted = false;                                    // s_mux
bool s_saveFailed = false;                                       // s_mux
Status s_status = {};                                            // s_mux

// Karoo companion channel: the session call and the settings (async_tcp), the UDP receive callback
// (tcpip thread) and the owner task share it under s_karooMux (lock order: s_mux, then s_karooMux).
// A session exists only while the feature is on, the input is the Karoo and no restart is wanted
// (s_mux): startSession() checks it, and change() ends the session when one of them goes.
struct Karoo {
  uint32_t gen;           // counts every new session and every session end
  uint32_t token;         // 0 = no session
  uint32_t ip;            // session address, never 0, IPv4 as lwIP stores it
  bool sessionSeen;
  uint32_t sessionMs;     // last accepted session call
  bool packetSeen;        // liveness: a valid packet in this session, cleared by runKaroo() once old
  uint32_t packetMs;      // its receive time
  bool steerSeen;         // a steer sample in this session
  uint16_t steerSeq;
  bool angleValid;        // latest-value slot of the bar angle
  int16_t angle;          // 0.1 degrees, right positive
  uint32_t angleMs;       // receive time
  hw::karoo::EventDedupe events;
  KarooCounters counters;
};
portMUX_TYPE s_karooMux = portMUX_INITIALIZER_UNLOCKED;
Karoo s_karoo;

// s_karooMux held.
void endSessionLocked() {
  s_karoo.gen++;
  s_karoo.token = 0;
  s_karoo.ip = 0;
  s_karoo.packetSeen = false;
  s_karoo.steerSeen = false;
  s_karoo.angleValid = false;
  s_karoo.events.clear();
}

// Any task, also under s_mux.
void endSession() {
  portENTER_CRITICAL(&s_karooMux);
  if (s_karoo.token != 0) endSessionLocked();
  portEXIT_CRITICAL(&s_karooMux);
}

// Owner task only.
uint32_t s_karooGen = 0;  // s_karoo.gen as runKaroo() last saw it
udp_pcb* s_karooPcb = nullptr;
bool s_karooOpenFailed = false;
uint32_t s_karooOpenFailMs = 0;
hw::karoo::SteerMapper s_karooSteer(kSteerParams);  // also maps the Touch gyro angle (one input at a time)
bool s_companion = false;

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
  const uint8_t steerStart = prefs.getUChar(kNvsSteerStartKey, kSteerStartDefault);
  out.steerStart = validSteerStart(steerStart) ? steerStart : kSteerStartDefault;
#if HW_ENABLE_DISPLAY
  out.gyro = prefs.getUChar(kNvsGyroKey, 0) == 1;
  out.gyroRotated = prefs.getUChar(kNvsRotationKey, 0) == 1;
#endif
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
  bool ok = prefs.putBytes(kNvsKey, &d, sizeof(d)) == sizeof(d);
  ok = prefs.putUChar(kNvsSteerStartKey, s.steerStart) == 1 && ok;
#if HW_ENABLE_DISPLAY
  ok = prefs.putUChar(kNvsGyroKey, s.gyro ? 1 : 0) == 1 && ok;
  ok = prefs.putUChar(kNvsRotationKey, s.gyroRotated ? 1 : 0) == 1 && ok;
#endif
  prefs.end();
  return ok;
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
    if (restart) {
      s_restartWanted = true;
      endSession();
    }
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

// The library ends a running turn and reports every pending tap FAILED through onTapDone(). The
// Karoo's angle and the mapper (also the gyro's) go with the held steer.
void releaseAll() {
  s_taps.releasing = true;
  s_switch->releaseAll();
  s_taps.releasing = false;
  s_taps.turnActive = false;
  s_karooSteer.reset();
  portENTER_CRITICAL(&s_karooMux);
  s_karoo.angleValid = false;
  portEXIT_CRITICAL(&s_karooMux);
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
  uint32_t karooDelayMs;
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
  uint32_t ageMs = 0;  // Karoo only
  if (source == Source::Karoo) {
    ageMs = millis() - e.receivedMs;
    if (ageMs > kMaxKarooAgeMs) {
      c.dropAge++;
      return;
    }
  }
  const Command command = static_cast<Command>(e.command);
  switch (command) {
    case Command::ShiftUp:
    case Command::ShiftDown: {
      if (s_taps.pending(loopMs) >= kMaxPendingTaps) {
        c.dropBurst++;
        return;
      }
      if (ageMs > c.karooDelayMs) c.karooDelayMs = ageMs;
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
      if (ageMs > c.karooDelayMs) c.karooDelayMs = ageMs;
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

bool enqueue(const Entry& e) {
  if (xQueueSend(s_queue, &e, 0) == pdTRUE) {
    return true;
  }
  s_queueFull.fetch_add(1, std::memory_order_relaxed);
  return false;
}

// tcpip thread: short and never blocks. Drops are only counted; nothing of a packet is logged.
void karooReceive(void*, udp_pcb*, pbuf* p, const ip_addr_t* addr, u16_t) {
  using namespace hw::karoo;
  uint8_t data[kPacketLen] = {};
  const size_t len = p->tot_len;
  if (len == kPacketLen) pbuf_copy_partial(p, data, kPacketLen, 0);
  const uint32_t source = IP_IS_V4(addr) ? ip4_addr_get_u32(ip_2_ip4(addr)) : 0;
  pbuf_free(p);
  const uint32_t now = millis();
  Packet packet = {};
  bool event = false;
  uint32_t gen = 0;
  portENTER_CRITICAL(&s_karooMux);
  const Drop drop = check(data, len, s_karoo.token, source, s_karoo.ip, packet);
  if (drop != Drop::None) {
    s_karoo.counters.drop[static_cast<size_t>(drop) - 1]++;
  } else {
    s_karoo.counters.ok++;
    s_karoo.packetSeen = true;
    s_karoo.packetMs = now;
    if (isSteer(packet.type)) {
      if (!s_karoo.steerSeen || seqNewer(packet.seq, s_karoo.steerSeq)) {
        s_karoo.steerSeen = true;
        s_karoo.steerSeq = packet.seq;
        s_karoo.angleValid = true;
        s_karoo.angle = packet.angle;
        s_karoo.angleMs = now;
      } else {
        s_karoo.counters.dup++;
      }
    } else if (s_karoo.events.seen(packet.eventId, now, HW_RC_EVENT_DEDUPE_MS)) {
      s_karoo.counters.dup++;
    } else {
      event = true;
      gen = s_karoo.gen;
    }
  }
  portEXIT_CRITICAL(&s_karooMux);
  if (event) {
    static const Command kEvents[] = {Command::ShiftUp, Command::ShiftDown, Command::TurnLeft, Command::TurnRight};
    const Command command = kEvents[static_cast<uint8_t>(packet.type) - static_cast<uint8_t>(PacketType::ShiftUp)];
    enqueue({static_cast<uint8_t>(Source::Karoo), static_cast<uint8_t>(command), 0, now, gen});
  }
}

struct UdpCall {
  tcpip_api_call_data base;
  udp_pcb* pcb;
};

err_t karooOpenCall(tcpip_api_call_data* data) {
  udp_pcb*& pcb = reinterpret_cast<UdpCall*>(data)->pcb;
  pcb = udp_new();
  if (!pcb) return ERR_MEM;
  const err_t err = udp_bind(pcb, IP4_ADDR_ANY, HW_RC_KAROO_PORT);
  if (err != ERR_OK) {
    udp_remove(pcb);
    pcb = nullptr;
    return err;
  }
  udp_recv(pcb, karooReceive, nullptr);
  return ERR_OK;
}

err_t karooCloseCall(tcpip_api_call_data* data) {
  udp_remove(reinterpret_cast<UdpCall*>(data)->pcb);
  return ERR_OK;
}

// Opens or closes the UDP socket. tcpip_api_call() runs the raw lwIP calls under lwIP's core
// lock, which the receive callback runs under as well: after the close no callback runs or follows.
void karooListen(bool on, uint32_t now) {
  if (on == (s_karooPcb != nullptr)) return;
  UdpCall call = {};
  if (!on) {
    call.pcb = s_karooPcb;
    tcpip_api_call(karooCloseCall, &call.base);
    s_karooPcb = nullptr;
    HW_DEBUG_PRINTLN("[RideControl] Karoo receiver closed");
    return;
  }
  if (s_karooOpenFailed && now - s_karooOpenFailMs < kKarooOpenRetryMs) return;
  tcpip_api_call(karooOpenCall, &call.base);
  if (!call.pcb) {
    if (!s_karooOpenFailed) HW_ERROR_PRINTLN("[RideControl] Karoo receiver: no UDP socket, retrying");
    s_karooOpenFailed = true;
    s_karooOpenFailMs = now;
    return;
  }
  s_karooOpenFailed = false;
  s_karooPcb = call.pcb;
  HW_DEBUG_PRINTLN("[RideControl] Karoo receiver open");
}

// The latest bar angle of the selected input (Karoo or Touch gyro) to steer(). Not valid: a held
// steer is released once.
void steerAngle(bool valid, int16_t angle, uint32_t now) {
  hw::karoo::Side side = hw::karoo::Side::None;
  float strength = 0.0f;
  if (valid) {
    if (!s_karooSteer.update(angle, now, side, strength)) return;
  } else if (!s_karooSteer.release()) {
    return;
  }
  if (side == hw::karoo::Side::None) {
    s_switch->steer(hrc::SteerDir::None);
  } else {
    s_switch->steer(side == hw::karoo::Side::Left ? hrc::SteerDir::Left : hrc::SteerDir::Right, strength);
  }
}

// Once per pass, before the queue: a session change (new or ended) releases the held steer, then
// the companion's liveness and, while active (a target runs, the input is the Karoo), its angle to
// steer(). Liveness lost: liveness and angle are cleared and a held steer released once.
void runKaroo(bool active, uint32_t maxDelayMs) {
  portENTER_CRITICAL(&s_karooMux);
  // Under the lock, so no receive time in s_karoo is later.
  const uint32_t now = millis();
  s_karoo.counters.maxDelayMs = maxDelayMs;
  if (s_karoo.packetSeen && now - s_karoo.packetMs >= HW_RC_COMPANION_LIVE_MS) {
    s_karoo.packetSeen = false;
    s_karoo.angleValid = false;
  }
  const uint32_t gen = s_karoo.gen;
  const bool session = s_karoo.token != 0;
  const bool live = s_karoo.packetSeen;
  const bool angleValid = s_karoo.angleValid;
  const int16_t angle = s_karoo.angle;
  const uint32_t angleMs = s_karoo.angleMs;
  portEXIT_CRITICAL(&s_karooMux);
  s_companion = live;
  if (gen != s_karooGen) {
    s_karooGen = gen;
    if (!session) HW_DEBUG_PRINTLN("[RideControl] Karoo session ended");
    if (s_karooSteer.release()) s_switch->steer(hrc::SteerDir::None);
  }
  if (!active) return;
  steerAngle(live && angleValid && now - angleMs <= kMaxKarooAgeMs, angle, now);
}

#if HW_ENABLE_DISPLAY
// Once per pass, before the queue, while active (a target runs, gyro steering is on): the angle the
// IMU task published (a spinlock read, no I2C). Held by a finger on the screen, the held angle
// steers on. No angle (not yet on, warm-up, no IMU samples): a held steer released once.
// Every pass the IMU task is told whether a steer is held from its angle (its safety recentre).
void runGyro(bool active) {
  if (active) {
    int16_t angle = 0;
    uint8_t state = STEER_STATE_WARMUP;
    if (!homewind_steer_read(&angle, &state) || state == STEER_STATE_WARMUP) {
      steerAngle(false, 0, 0);
    } else {
      steerAngle(true, angle, millis());
    }
  }
  homewind_steer_set_steering(active && s_karooSteer.held());
}
#endif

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
  uint8_t steerStart = 0;  // as set in the mapping; 0: not yet
#if HW_ENABLE_DISPLAY
  bool gyroOn = false;
#endif

  for (;;) {
    s_mdnsBusy.store(true);
    s_mdnsLive = s_mdnsUp.load();

    portENTER_CRITICAL(&s_mux);
    const bool enabled = s_settings.enabled;
    const Input wantedInput = fixedInput(s_settings.input);
    const uint32_t wantedOffSeq = s_offSeq;
    const uint32_t wantedInputSeq = s_inputSeq;
    const uint8_t wantedSteerStart = s_settings.steerStart;
#if HW_ENABLE_DISPLAY
    const bool gyroSwitch = s_settings.gyro;
    const bool gyroRotated = s_settings.gyroRotated;
#endif
    portEXIT_CRITICAL(&s_mux);

    const bool inputChanged = wantedInputSeq != inputSeq;
    if (inputChanged) {
      inputSeq = wantedInputSeq;
      input = wantedInput;
      releaseAll();
    }
    // A new steer start releases a held steer once; the next angle steers with it.
    if (wantedSteerStart != steerStart) {
      steerStart = wantedSteerStart;
      if (s_karooSteer.setThresholds(steerStart, steerFullDeci(steerStart), steerStart - kSteerReleaseGap)) {
        s_switch->steer(hrc::SteerDir::None);
      }
    }
#if HW_ENABLE_DISPLAY
    // Before the switch-on below, so the IMU task shows it from the start.
    homewind_steer_set_rotation(gyroRotated);
    // The IMU task reads the bar angle only while gyro steering is on; going off releases.
    const bool gyro = enabled && input == Input::Touch && gyroSwitch;
    if (gyro != gyroOn) {
      gyroOn = gyro;
      homewind_steer_enable(gyro);
      if (!gyro) releaseAll();
    }
#endif
    const bool stop = stopRequested();
    const bool run = enabled && !stop;
    // Switched off since the last pass, even if on again: stop, then start below.
    if (running && (!run || wantedOffSeq != offSeq)) {
      stopTarget();
      running = false;
    }
    // Once requested, a stop stays. A switch-off, an input change or a wanted restart has ended
    // the session in change() already, so a session started after it is kept.
    if (stop) endSession();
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

    // First, so a held steer is released before a turn: the library refuses a turn while one is held.
    runKaroo(running && input == Input::Karoo, c.karooDelayMs);
#if HW_ENABLE_DISPLAY
    runGyro(running && gyroOn);
#endif
    Entry e;
    for (size_t i = 0; running && i < kQueueLen && xQueuePeek(s_queue, &e, 0) == pdTRUE; ++i) {
      const bool karoo = static_cast<Source>(e.source) == Source::Karoo;
      // A newer session's event waits for the next pass, after runKaroo() has seen the session.
      if (karoo && static_cast<int32_t>(e.session - s_karooGen) > 0) break;
      xQueueReceive(s_queue, &e, 0);
      if (karoo && e.session != s_karooGen) {
        c.dropStopped++;  // of an ended session
        continue;
      }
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

    const hrc::RideState state = s_switch->state();
    // Closed before the stop is reported.
    karooListen(running && input == Input::Karoo && state.kind != hrc::RideState::Off &&
                    state.kind != hrc::RideState::NoWifi,
                now);

    s_stopped.store(!running);
    s_mdnsBusy.store(running && s_mdnsLive);

    const hrc::SteerDir steerDir = s_switch->lastSteer();
    int16_t steer = 0;
    if (steerDir != hrc::SteerDir::None) {
      steer = static_cast<int16_t>(lround(s_switch->lastStrength() * kSteerFull));
      if (steerDir == hrc::SteerDir::Left) steer = -steer;
    }

    portENTER_CRITICAL(&s_mux);
    s_status.state = static_cast<StateKind>(state.kind);
    memcpy(s_status.app, state.app, sizeof(s_status.app));
    s_status.input = input;
    s_status.companion = s_companion;
    s_status.steer = steer;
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
  Settings cfg = kDefaults;
  bool unsaved = false;
  if (!load(cfg)) {
    cfg = kDefaults;
    cfg.serialBase = newSerialBase();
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
    if (s.enabled && !on) {
      s_offSeq++;
      endSession();
    }
    s.enabled = on;
  }, false);
}

bool setInput(Input input) {
#if HW_ENABLE_DISPLAY
  return change([input](Settings& s) {
    if (s.input != input) {
      s_inputSeq++;
      endSession();
    }
    s.input = input;
  }, false);
#else
  (void)input;
  return false;
#endif
}

bool setGyro(bool on) {
#if HW_ENABLE_DISPLAY
  return change([on](Settings& s) { s.gyro = on; }, false);
#else
  (void)on;
  return false;
#endif
}

bool setGyroRotation(bool rotated180) {
#if HW_ENABLE_DISPLAY
  return change([rotated180](Settings& s) { s.gyroRotated = rotated180; }, false);
#else
  (void)rotated180;
  return false;
#endif
}

bool setSteerStart(uint8_t deci) {
  if (!validSteerStart(deci)) return false;
  return change([deci](Settings& s) { s.steerStart = deci; }, false);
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
  return enqueue({static_cast<uint8_t>(source), static_cast<uint8_t>(command), value, millis(), 0});
}

SessionResult startSession(uint32_t ipv4, uint32_t& token, uint32_t& retryAfterS) {
  if (!s_started.load(std::memory_order_acquire)) {
    return SessionResult::NotStarted;
  }
  if (ipv4 == 0) {
    return SessionResult::NoIpv4;
  }
  if (MaintenanceMode::admissionClosed()) {
    return SessionResult::Maintenance;
  }
  if (MaintenanceMode::restartPending()) {
    return SessionResult::RestartPending;
  }
  if (stopRequested()) {
    return SessionResult::Maintenance;  // fan setup mode
  }
  uint32_t newToken;
  do {
    newToken = esp_random();
  } while (newToken == 0);

  SessionResult result = SessionResult::Ok;
  // Under s_mux: a switch-off, an input change or a wanted restart from here on ends the session
  // (change()).
  portENTER_CRITICAL(&s_mux);
  if (s_restartWanted) {
    result = SessionResult::RestartPending;
  } else if (!s_settings.enabled) {
    result = SessionResult::Off;
  } else if (fixedInput(s_settings.input) != Input::Karoo) {
    result = SessionResult::InputTouch;
  } else {
    portENTER_CRITICAL(&s_karooMux);
    const uint32_t now = millis();
    const uint32_t sinceMs = now - s_karoo.sessionMs;
    if (s_karoo.sessionSeen && sinceMs < HW_RC_SESSION_INTERVAL_MS) {
      result = SessionResult::Wait;
      retryAfterS = (HW_RC_SESSION_INTERVAL_MS - sinceMs + 999) / 1000;
    } else {
      endSessionLocked();
      s_karoo.token = newToken;
      s_karoo.ip = ipv4;
      s_karoo.sessionSeen = true;
      s_karoo.sessionMs = now;
      s_karoo.counters.sessions++;
    }
    portEXIT_CRITICAL(&s_karooMux);
  }
  portEXIT_CRITICAL(&s_mux);
  if (result == SessionResult::Ok) {
    token = newToken;
    HW_DEBUG_PRINTLN("[RideControl] Karoo session started");
  }
  return result;
}

bool sessionFor(uint32_t ipv4) {
  portENTER_CRITICAL(&s_karooMux);
  const bool own = ipv4 != 0 && s_karoo.token != 0 && s_karoo.ip == ipv4;
  portEXIT_CRITICAL(&s_karooMux);
  return own;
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
  out.gyro = s_settings.gyro;
  out.gyroRotated = s_settings.gyroRotated;
  out.steerStart = s_settings.steerStart;
  out.saveFailed = s_saveFailed;
  out.restartPending = s_restartWanted;
  portEXIT_CRITICAL(&s_mux);
  portENTER_CRITICAL(&s_karooMux);
  out.karoo = s_karoo.counters;
  portEXIT_CRITICAL(&s_karooMux);
  out.dropQueueFull = s_queueFull.load(std::memory_order_relaxed);
}

}  // namespace RideControl

#endif  // HW_ENABLE_RIDE_CONTROL
