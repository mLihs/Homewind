/**
 * @file MaintenanceLifecycle.h
 * @brief Arduino-free one-way maintenance lifecycle and coordinator (design §7.4)
 *
 * Shared by MaintenanceMode.cpp, FirmwareUpdateManager and
 * tests/maintenance_lifecycle_test.cpp. Admission and abort may run on any task;
 * tick() runs on the loop task only. The coordinator lock is never held across
 * a wait.
 */

#ifndef HOMEWIND_MAINTENANCE_LIFECYCLE_H
#define HOMEWIND_MAINTENANCE_LIFECYCLE_H

#include <atomic>
#include <cstdint>

#if defined(ESP_PLATFORM)
#include "freertos/FreeRTOS.h"
#else
#include <mutex>
#endif

namespace hw {

enum class MaintState : uint8_t {
  IDLE, REQUESTED, STOPPING_DISCOVERY, STOPPING_SCANS, REMOVING, ACKED, FAILED
};
enum class MaintReason : uint8_t { NONE, OTA, FACTORY_RESET, MANUAL, FAN_RESET };
enum class MaintResult : uint8_t { PENDING, ACK, FAILED, ABORTED };
enum class MaintAdmit : uint8_t { ACCEPTED, ALREADY, CONFLICT, NOT_READY };

// FirmwareUpdateManager phase, CAS-shared with the coordinator.
enum class FwPhase : uint8_t {
  IDLE, SEARCHING, READY_TO_UPDATE, QUIESCING, DOWNLOADING, INSTALLING, ERROR, ABORTED
};

// Loop-side actions. Every call happens on the loop task inside tick().
class MaintPort {
public:
  virtual ~MaintPort() {}
  virtual bool bleRunning() = 0;
  virtual void stopFans() = 0;            // non-blocking
  virtual void stopHrAdapter() = 0;
  virtual bool quiesceBle() = 0;          // true: a discovery was open or pending
  virtual bool discoveryDoneSeen() = 0;
  virtual bool bleQuiesced() = 0;
  virtual bool removeSensors() = 0;
  virtual void discardQueues() = 0;       // BLE + fan queues, both stopped for good
  virtual bool rideControlStopped() = 0;  // its own task stops at admission; ACK waits for it
};

class MaintenanceLifecycle {
public:
  static constexpr uint32_t kRequestedMs = 500;
  static constexpr uint32_t kDiscoveryMs = 6000;
  static constexpr uint32_t kTotalMs = 15000;

  explicit MaintenanceLifecycle(uint32_t scansMs) : _scansMs(scansMs) {}

  // Given on every terminal exit (any task).
  void setSignal(void (*signal)()) { _signal = signal; }

  MaintAdmit request(MaintReason reason, uint32_t nowMs) {
    Guard g(_lock);
    return admitLocked(reason, nowMs);
  }

  // OTA download: lifecycle IDLE→REQUESTED and firmware READY_TO_UPDATE→QUIESCING
  // in one critical section.
  MaintAdmit requestDownload(std::atomic<uint8_t>& fwPhase, uint32_t nowMs) {
    Guard g(_lock);
    if (_restartClaimed) return MaintAdmit::CONFLICT;
    if (state() == MaintState::IDLE &&
        fwPhase.load() != static_cast<uint8_t>(FwPhase::READY_TO_UPDATE)) {
      return MaintAdmit::NOT_READY;
    }
    const MaintAdmit r = admitLocked(MaintReason::OTA, nowMs);
    if (r == MaintAdmit::ACCEPTED) fwPhase.store(static_cast<uint8_t>(FwPhase::QUIESCING));
    return r;
  }

  // Restart that must not cut a maintenance short: false once admitted; after a claim
  // every admission answers CONFLICT.
  bool claimRestart() {
    Guard g(_lock);
    if (state() != MaintState::IDLE) return false;
    _restartClaimed = true;
    return true;
  }

  // Download job could not be enqueued: no rollback, the loop may already quiesce.
  void failAdmission() {
    _failedStep.store(static_cast<uint8_t>(MaintState::REQUESTED));
    _failedElapsedMs.store(0);
    _state.store(static_cast<uint8_t>(MaintState::FAILED));
    finish(MaintResult::FAILED);
  }

  // Firmware abort: QUIESCING→ABORTED only. Returns false if the CAS failed.
  bool abortQuiescing(std::atomic<uint8_t>& fwPhase) {
    uint8_t expected = static_cast<uint8_t>(FwPhase::QUIESCING);
    if (!fwPhase.compare_exchange_strong(expected, static_cast<uint8_t>(FwPhase::ABORTED))) {
      return false;
    }
    finish(MaintResult::ABORTED);
    return true;
  }

  // Worker after the semaphore (or its timeout): download only on ACK and a
  // successful QUIESCING→DOWNLOADING CAS; otherwise restart_required.
  bool workerMayDownload(std::atomic<uint8_t>& fwPhase) {
    if (result() == MaintResult::ACK) {
      uint8_t expected = static_cast<uint8_t>(FwPhase::QUIESCING);
      if (fwPhase.compare_exchange_strong(expected, static_cast<uint8_t>(FwPhase::DOWNLOADING))) {
        return true;
      }
    }
    _restartRequired.store(true);
    return false;
  }

  void tick(uint32_t nowMs, MaintPort& port) {
    const MaintState s = state();
    if (s == MaintState::IDLE || s == MaintState::ACKED || s == MaintState::FAILED) return;

    if (_waitingForRide) {
      if (elapsedSince(nowMs, _requestedAtMs) > kTotalMs) {
        fail(port, nowMs);
      } else if (port.rideControlStopped()) {
        ack(port);
      }
      return;
    }

    if (s == MaintState::REQUESTED) {
      port.stopFans();
      port.stopHrAdapter();
      if (!port.bleRunning()) {
        if (elapsedSince(nowMs, _requestedAtMs) > kTotalMs) {
          fail(port, nowMs);
        } else {
          stepsDone(port);
        }
        return;
      }
      _discoveryWasOpen = port.quiesceBle();
      // Request may see a later millis() than this tick (other task) → clamp.
      if (elapsedSince(nowMs, _requestedAtMs) > kRequestedMs) {
        fail(port, nowMs);
        return;
      }
      enterStep(MaintState::STOPPING_DISCOVERY, nowMs);
    }
    if (elapsedSince(nowMs, _requestedAtMs) > kTotalMs) {
      fail(port, nowMs);
      return;
    }
    if (state() == MaintState::STOPPING_DISCOVERY) {
      if (_discoveryWasOpen && !port.discoveryDoneSeen()) {
        if (elapsedSince(nowMs, _stepStartMs) > kDiscoveryMs) fail(port, nowMs);
        return;
      }
      enterStep(MaintState::STOPPING_SCANS, nowMs);
    }
    if (state() == MaintState::STOPPING_SCANS) {
      if (!port.bleQuiesced()) {
        if (elapsedSince(nowMs, _stepStartMs) > _scansMs) fail(port, nowMs);
        return;
      }
      enterStep(MaintState::REMOVING, nowMs);
    }
    if (state() == MaintState::REMOVING) {
      if (port.removeSensors()) {
        stepsDone(port);
      } else {
        fail(port, nowMs);
      }
    }
  }

  MaintState state() const { return static_cast<MaintState>(_state.load()); }
  MaintReason reason() const { return static_cast<MaintReason>(_reason.load()); }
  MaintResult result() const { return static_cast<MaintResult>(_result.load()); }
  /** Step that was active when result became FAILED (else IDLE). */
  MaintState failedStep() const { return static_cast<MaintState>(_failedStep.load()); }
  /** Elapsed ms from request to failure (0 if not FAILED). */
  uint32_t failedElapsedMs() const { return _failedElapsedMs.load(); }
  bool admissionClosed() const { return state() != MaintState::IDLE; }
  bool restartRequired() const { return _restartRequired.load(); }
  void setRestartRequired() { _restartRequired.store(true); }

private:
#if defined(ESP_PLATFORM)
  struct Lock {
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    void lock() { portENTER_CRITICAL(&mux); }
    void unlock() { portEXIT_CRITICAL(&mux); }
  };
#else
  struct Lock {
    std::mutex m;
    void lock() { m.lock(); }
    void unlock() { m.unlock(); }
  };
#endif
  struct Guard {
    explicit Guard(Lock& l) : _l(l) { _l.lock(); }
    ~Guard() { _l.unlock(); }
    Lock& _l;
  };

  Lock _lock;
  std::atomic<uint8_t> _state{static_cast<uint8_t>(MaintState::IDLE)};
  std::atomic<uint8_t> _reason{static_cast<uint8_t>(MaintReason::NONE)};
  std::atomic<uint8_t> _result{static_cast<uint8_t>(MaintResult::PENDING)};
  std::atomic<bool> _restartRequired{false};
  void (*_signal)() = nullptr;
  uint32_t _scansMs;
  uint32_t _requestedAtMs = 0;
  uint32_t _stepStartMs = 0;
  bool _discoveryWasOpen = false;
  bool _waitingForRide = false;   // steps done, the state stays until ride control has stopped
  bool _restartClaimed = false;   // _lock
  std::atomic<uint8_t> _failedStep{static_cast<uint8_t>(MaintState::IDLE)};
  std::atomic<uint32_t> _failedElapsedMs{0};

  /** Unsigned millis delta; if start is slightly ahead of now (cross-task), 0. */
  static uint32_t elapsedSince(uint32_t nowMs, uint32_t startMs) {
    const int32_t d = static_cast<int32_t>(nowMs - startMs);
    return d < 0 ? 0u : static_cast<uint32_t>(d);
  }

  MaintAdmit admitLocked(MaintReason reason, uint32_t nowMs) {
    if (state() != MaintState::IDLE) {
      return (this->reason() == reason) ? MaintAdmit::ALREADY : MaintAdmit::CONFLICT;
    }
    if (_restartClaimed) return MaintAdmit::CONFLICT;
    _reason.store(static_cast<uint8_t>(reason));
    _result.store(static_cast<uint8_t>(MaintResult::PENDING));
    _failedStep.store(static_cast<uint8_t>(MaintState::IDLE));
    _failedElapsedMs.store(0);
    _requestedAtMs = nowMs;
    _state.store(static_cast<uint8_t>(MaintState::REQUESTED));
    return MaintAdmit::ACCEPTED;
  }

  void enterStep(MaintState s, uint32_t nowMs) {
    _stepStartMs = nowMs;
    _state.store(static_cast<uint8_t>(s));
  }

  // First terminal result wins (an abort is not overwritten by a later ACK).
  void finish(MaintResult r) {
    uint8_t expected = static_cast<uint8_t>(MaintResult::PENDING);
    _result.compare_exchange_strong(expected, static_cast<uint8_t>(r));
    if (r != MaintResult::ACK) _restartRequired.store(true);
    if (_signal) _signal();
  }

  void stepsDone(MaintPort& port) {
    if (port.rideControlStopped()) {
      ack(port);
    } else {
      _waitingForRide = true;
    }
  }

  void ack(MaintPort& port) {
    port.discardQueues();
    _state.store(static_cast<uint8_t>(MaintState::ACKED));
    finish(MaintResult::ACK);
  }

  void fail(MaintPort& port, uint32_t nowMs) {
    port.discardQueues();
    if (result() == MaintResult::PENDING) {
      _failedStep.store(static_cast<uint8_t>(state()));
      _failedElapsedMs.store(elapsedSince(nowMs, _requestedAtMs));
    }
    _state.store(static_cast<uint8_t>(MaintState::FAILED));
    finish(MaintResult::FAILED);
  }
};

}  // namespace hw

#endif  // HOMEWIND_MAINTENANCE_LIFECYCLE_H
