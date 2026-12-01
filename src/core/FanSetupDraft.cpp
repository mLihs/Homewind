/**
 * @file FanSetupDraft.cpp
 * @brief Fan slots of the fan setup mode as a draft in RAM
 */

#include "FanSetupDraft.h"
#include "../app/Config.h"

#if HW_ENABLE_FAN_SETUP

#include <Arduino.h>
#include <ctype.h>
#include <string.h>
#include <strings.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "DysonFanBlob.h"
#include "FanController.h"
#include "FanSetupLogin.h"
#include "FanTypeDecision.h"
#include "../fansetup/FsBuf.h"
#include "../fansetup/FsDyson.h"
#include "../fansetup/FsXiaomi.h"

static_assert(FanSetupDraft::kSlots == FanController::MAX_FANS, "one draft slot per fan");

namespace FanSetupDraft {
namespace {

using fansetup::secureZero;

constexpr size_t kNameMax = 32;   // bytes of UTF-8, as fan_names will store it
constexpr size_t kXiaomiModelMax = sizeof(FanController::StoredFan::model);

struct Fan {
  bool used;
  bool enabled;
  char name[kNameMax + 1];
  char model[24];   // Xiaomi model; Dyson model from the cloud, display only
  char id[24];      // Xiaomi did (from the cloud only) or Dyson serial
  char product[hw::kDysonProductMax];
  char ip[16];      // empty when unknown
  char secret[96];  // Xiaomi token or Dyson credential
};

static_assert(sizeof(CheckJob::product) >= hw::kDysonProductMax && sizeof(CheckJob::secret) >= sizeof(Fan::secret),
              "a check job holds a draft fan");

struct Slot {
  Fan orig;
  Fan cur;
  uint8_t check;   // Check of cur
  bool accepted;   // store cur although the check did not reach the fan
  uint32_t gen;    // counts connection changes of cur, so a late check result is dropped
};

struct Draft {
  uint8_t type;
  Slot slots[kSlots];
};

Draft* s_draft = nullptr;
SemaphoreHandle_t s_lock = nullptr;
bool s_frozen = false;  // under s_lock; set when the mode ends, no change after that

struct Lock {
  Lock() { xSemaphoreTake(s_lock, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(s_lock); }
};

void copyField(char* dst, size_t cap, const char* src) {
  strlcpy(dst, src ? src : "", cap);
}

// Cuts at a UTF-8 character boundary.
void copyName(char* dst, const char* src) {
  size_t n = strnlen(src, kNameMax + 1);
  if (n > kNameMax) {
    n = kNameMax;
    while (n && (static_cast<unsigned char>(src[n]) & 0xC0) == 0x80) --n;
  }
  memcpy(dst, src, n);
  dst[n] = '\0';
}

bool fits(const char* s, size_t cap, bool (*ok)(char), bool allowEmpty = false) {
  const size_t n = strnlen(s, cap);
  if (n >= cap || (!n && !allowEmpty)) return false;
  for (size_t i = 0; i < n; ++i) {
    if (!ok(s[i])) return false;
  }
  return true;
}

bool isHex(char c) { return isxdigit(static_cast<unsigned char>(c)); }
bool isSerialChar(char c) { return isalnum(static_cast<unsigned char>(c)) || c == '-'; }
bool isAlnumChar(char c) { return isalnum(static_cast<unsigned char>(c)); }
bool isCredChar(char c) { return c > ' ' && c <= '~'; }
bool isModelChar(char c) { return c > ' ' && c <= '~'; }

bool validIp(const char* s) {
  IPAddress a;
  return strlen(s) < 16 && a.fromString(s) && a != IPAddress(0, 0, 0, 0);
}

bool validToken(const char* s) {
  return strlen(s) == 32 && fits(s, 33, isHex);
}

bool sameFan(const Fan& a, const Fan& b, uint8_t type) {
  if (!a.used || !b.used) return false;
  if (type == hw::kFanTypeDyson) return strcasecmp(a.id, b.id) == 0;
  if (a.id[0] && b.id[0]) return strcmp(a.id, b.id) == 0;
  return strcasecmp(a.secret, b.secret) == 0;
}

bool equalFan(const Fan& a, const Fan& b) {
  return a.enabled == b.enabled && strcmp(a.name, b.name) == 0 && strcmp(a.model, b.model) == 0 &&
         strcmp(a.id, b.id) == 0 &&
         strcmp(a.product, b.product) == 0 && strcmp(a.ip, b.ip) == 0 && strcmp(a.secret, b.secret) == 0;
}

const char* status(const Slot& s, uint8_t type) {
  if (!s.cur.used) return s.orig.used ? "removed" : "free";
  if (!s.orig.used) return "new";
  if (!sameFan(s.orig, s.cur, type)) return "replaced";
  return equalFan(s.orig, s.cur) ? "stored" : "updated";
}

int findSame(const Fan& f) {
  for (int k = 0; k < kSlots; ++k) {
    if (sameFan(s_draft->slots[k].cur, f, s_draft->type)) return k;
  }
  return -1;
}

// A removed fan that comes back gets its old slot.
int freeSlot(const Fan& f) {
  for (int k = 0; k < kSlots; ++k) {
    const Slot& s = s_draft->slots[k];
    if (!s.cur.used && sameFan(s.orig, f, s_draft->type)) return k;
  }
  for (int k = 0; k < kSlots; ++k) {
    const Slot& s = s_draft->slots[k];
    if (!s.cur.used && !s.orig.used) return k;
  }
  for (int k = 0; k < kSlots; ++k) {
    if (!s_draft->slots[k].cur.used) return k;
  }
  return -1;
}

// The same fan in slot k now or before: it keeps its on/off state and, without a new IP,
// its IP. Any other fan starts enabled.
void keepStored(Fan& f, int k, bool keepIp) {
  const Slot& s = s_draft->slots[k];
  const Fan* old = sameFan(s.cur, f, s_draft->type)    ? &s.cur
                   : sameFan(s.orig, f, s_draft->type) ? &s.orig
                                                       : nullptr;
  f.enabled = old ? old->enabled : true;
  if (old && keepIp && !f.ip[0]) copyField(f.ip, sizeof(f.ip), old->ip);
}

// What the driver connects with.
bool sameConnection(const Fan& a, const Fan& b, uint8_t type) {
  if (a.used != b.used) return false;
  if (!a.used) return true;
  if (strcmp(a.ip, b.ip) != 0 || strcmp(a.secret, b.secret) != 0) return false;
  return type != hw::kFanTypeDyson || (strcmp(a.id, b.id) == 0 && strcmp(a.product, b.product) == 0);
}

// A new connection needs a check unless it is the stored one.
void setCur(int k, const Fan& f) {
  Slot& s = s_draft->slots[k];
  const bool same = sameConnection(s.cur, f, s_draft->type);
  secureZero(&s.cur, sizeof(s.cur));
  s.cur = f;
  if (same) return;
  ++s.gen;
  s.accepted = false;
  s.check = !f.used || (s.orig.used && sameConnection(s.orig, f, s_draft->type)) ? CHECK_NONE : CHECK_PENDING;
}

const char* checkName(uint8_t c) {
  switch (c) {
    case CHECK_PENDING: return "pending";
    case CHECK_RUNNING: return "running";
    case CHECK_OK: return "ok";
    case CHECK_REJECTED: return "rejected";
    case CHECK_UNREACHABLE: return "unreachable";
    case CHECK_NO_IP: return "no_ip";
    default: return nullptr;
  }
}

// Caller holds the lock.
Result place(Fan& f, int slot) {
  const int k = findSame(f);
  if (k >= 0) {
    if (slot >= 0 && slot != k) return IN_OTHER_SLOT;
    keepStored(f, k, true);  // the Dyson cloud has no IP
    setCur(k, f);
    return OK;
  }
  const int target = slot >= 0 ? slot : freeSlot(f);
  if (target < 0) return FULL;
  keepStored(f, target, true);
  setCur(target, f);
  return OK;
}

// A changed slot whose change may be stored now. Caller holds the lock.
bool slotReady(const Slot& s, uint8_t type) {
  const char* st = status(s, type);
  if (strcmp(st, "stored") == 0 || strcmp(st, "free") == 0) return false;
  if (!s.cur.used || s.check == CHECK_NONE || s.check == CHECK_OK) return true;
  return s.accepted && (s.check == CHECK_UNREACHABLE || s.check == CHECK_NO_IP);
}

// The slots to store now. A fan still stored in a slot that is not ready waits, so the NVS
// never holds it twice. Caller holds the lock.
bool pickReady(bool take[kSlots]) {
  const uint8_t type = s_draft->type;
  for (uint8_t k = 0; k < kSlots; ++k) take[k] = slotReady(s_draft->slots[k], type);
  bool any = false;
  for (uint8_t k = 0; k < kSlots; ++k) {
    for (uint8_t j = 0; j < kSlots && take[k]; ++j) {
      if (j != k && !take[j] && sameFan(s_draft->slots[j].orig, s_draft->slots[k].cur, type)) take[k] = false;
    }
    any |= take[k];
  }
  return any;
}

bool slotOk(int slot, bool allowAuto) {
  return (allowAuto && slot == -1) || (slot >= 0 && slot < kSlots);
}

Result fromXiaomi(const fansetup::XiaomiFan& x, Fan& f) {
  if (!validToken(x.token)) return BAD_INPUT;
  if (strlen(x.model) >= kXiaomiModelMax) return UNSUPPORTED;  // longer than NVS holds
  f.used = true;
  copyName(f.name, x.name[0] ? x.name : x.model);
  copyField(f.model, sizeof(f.model), x.model);
  copyField(f.id, sizeof(f.id), x.did);
  copyField(f.ip, sizeof(f.ip), validIp(x.ip) ? x.ip : "");
  copyField(f.secret, sizeof(f.secret), x.token);
  return OK;
}

Result fromDyson(const fansetup::DysonDevice& d, Fan& f) {
  if (d.support != fansetup::DYSON_OK && d.support != fansetup::DYSON_EXPERIMENTAL) return UNSUPPORTED;
  if (!fits(d.serial, hw::kDysonSerialMax, isSerialChar) || !fits(d.mqttType, hw::kDysonProductMax, isAlnumChar) ||
      !fits(d.credential, hw::kDysonCredMax, isCredChar)) {
    return BAD_INPUT;
  }
  f.used = true;
  copyName(f.name, d.name[0] ? d.name : d.model);
  copyField(f.model, sizeof(f.model), d.model);
  copyField(f.id, sizeof(f.id), d.serial);
  copyField(f.product, sizeof(f.product), d.mqttType);
  copyField(f.secret, sizeof(f.secret), d.credential);
  return OK;
}

// List item i as a draft fan in f, r says whether the draft can hold it. False past the end of the list.
bool listFanFor(uint8_t type, size_t i, const char* id, Fan& f, Result& r) {
  memset(&f, 0, sizeof(f));
  bool found;
  if (type == hw::kFanTypeXiaomi) {
    fansetup::XiaomiFan x;
    found = FanSetupLogin::copyXiaomi(i, id, x);
    r = found ? fromXiaomi(x, f) : NOT_FOUND;
    secureZero(&x, sizeof(x));
  } else {
    fansetup::DysonDevice d;
    found = FanSetupLogin::copyDyson(i, id, d);
    r = found ? fromDyson(d, f) : NOT_FOUND;
    secureZero(&d, sizeof(d));
  }
  return found;
}

void appendFan(String& o, const Fan& f) {
  o += ",\"name\":";
  FanSetupLogin::addJsonString(o, f.name);
  o += ",\"model\":";
  FanSetupLogin::addJsonString(o, f.model);
  o += ",\"id\":";
  FanSetupLogin::addJsonString(o, f.id);
  o += ",\"product\":";
  FanSetupLogin::addJsonString(o, f.product);
  o += ",\"ip\":";
  FanSetupLogin::addJsonString(o, f.ip);
  o += ",\"secret_len\":";
  o += static_cast<unsigned>(strlen(f.secret));
}

}  // namespace

void begin(uint8_t rtcType) {
  static bool s_begun = false;
  if (s_begun) return;
  s_begun = true;
  s_lock = xSemaphoreCreateMutex();
  void* p = psramFound() ? heap_caps_calloc(1, sizeof(Draft), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : nullptr;
  if (!p) p = heap_caps_calloc(1, sizeof(Draft), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!s_lock || !p) return;
  Draft* d = static_cast<Draft*>(p);

  FanController::StoredFan stored[kSlots];
  const uint8_t nvsType = FanController::readStoredFans(stored);
  d->type = hw::fanTypeValid(nvsType) ? nvsType : rtcType;
  if (!hw::fanTypeValid(d->type)) d->type = hw::kFanTypeNone;
  for (uint8_t k = 0; k < kSlots && d->type == nvsType; ++k) {
    const FanController::StoredFan& s = stored[k];
    if (!s.used) continue;
    Fan& f = d->slots[k].orig;
    f.used = true;
    f.enabled = s.enabled;
    copyField(f.secret, sizeof(f.secret), s.secret);
    copyField(f.ip, sizeof(f.ip), s.ip);
    copyName(f.name, s.name);
    if (d->type == hw::kFanTypeDyson) {
      copyField(f.id, sizeof(f.id), s.serial);
      copyField(f.product, sizeof(f.product), s.product);
    } else {
      copyField(f.model, sizeof(f.model), s.model);
      copyField(f.id, sizeof(f.id), s.did);
    }
    d->slots[k].cur = f;
  }
  secureZero(stored, sizeof(stored));
  Lock l;
  s_draft = d;
}

bool ready() {
  if (!s_lock) return false;
  Lock l;
  return s_draft != nullptr;
}

bool commitPending() {
  if (!s_lock) return false;
  Lock l;
  if (!s_draft || s_frozen) return false;
  bool take[kSlots];
  return pickReady(take);
}

// Holds the lock across the write, so no change slips in between writing and marking stored;
// a web handler waits for one NVS write at most.
SaveResult commit() {
  if (!s_lock) return SAVE_FAILED;
  Lock l;
  if (!s_draft) return SAVE_FAILED;
  const uint8_t type = s_draft->type;
  bool take[kSlots];
  if (!pickReady(take)) return SAVE_UNCHANGED;
  FanController::StoredFan out[kSlots];
  memset(out, 0, sizeof(out));
  for (uint8_t k = 0; k < kSlots; ++k) {
    const Slot& s = s_draft->slots[k];
    const Fan& f = take[k] ? s.cur : s.orig;
    if (!f.used) continue;
    FanController::StoredFan& o = out[k];
    o.used = true;
    o.enabled = f.enabled;
    copyField(o.secret, sizeof(o.secret), f.secret);
    copyField(o.ip, sizeof(o.ip), f.ip);
    copyField(o.name, sizeof(o.name), f.name[0] ? f.name : f.model);
    if (type == hw::kFanTypeDyson) {
      copyField(o.serial, sizeof(o.serial), f.id);
      copyField(o.product, sizeof(o.product), f.product);
    } else {
      copyField(o.model, sizeof(o.model), f.model);
      copyField(o.did, sizeof(o.did), f.id);
    }
  }
  const bool ok = FanController::writeSetupFans(type, out);
  secureZero(out, sizeof(out));
  if (!ok) return SAVE_FAILED;
  for (uint8_t k = 0; k < kSlots; ++k) {
    if (!take[k]) continue;
    Slot& s = s_draft->slots[k];
    secureZero(&s.orig, sizeof(s.orig));
    s.orig = s.cur;
    s.accepted = false;
  }
  return SAVE_WRITTEN;
}

void freeze() {
  if (!s_lock) return;
  Lock l;
  s_frozen = true;
}

void wipe() {
  if (!s_lock) return;
  Lock l;
  if (!s_draft) return;
  secureZero(s_draft, sizeof(Draft));
  heap_caps_free(s_draft);
  s_draft = nullptr;
}

bool checkPending() {
  if (!s_lock) return false;
  Lock l;
  if (!s_draft) return false;
  for (const Slot& s : s_draft->slots) {
    if (s.check == CHECK_PENDING) return true;
  }
  return false;
}

bool takeCheck(CheckJob& job) {
  if (!s_lock) return false;
  Lock l;
  if (!s_draft) return false;
  for (uint8_t k = 0; k < kSlots; ++k) {
    Slot& s = s_draft->slots[k];
    if (s.check != CHECK_PENDING) continue;
    s.check = CHECK_RUNNING;
    job.slot = k;
    job.type = s_draft->type;
    job.gen = s.gen;
    copyField(job.ip, sizeof(job.ip), s.cur.ip);
    copyField(job.id, sizeof(job.id), s.cur.id);
    copyField(job.product, sizeof(job.product), s.cur.product);
    copyField(job.secret, sizeof(job.secret), s.cur.secret);
    return true;
  }
  return false;
}

void setCheckIp(const CheckJob& job) {
  if (!s_lock) return;
  Lock l;
  if (!s_draft) return;
  Slot& s = s_draft->slots[job.slot];
  if (s.gen == job.gen && s.check == CHECK_RUNNING) copyField(s.cur.ip, sizeof(s.cur.ip), job.ip);
}

void finishCheck(const CheckJob& job, Check result) {
  if (!s_lock) return;
  Lock l;
  if (!s_draft) return;
  Slot& s = s_draft->slots[job.slot];
  if (s.gen == job.gen && s.check == CHECK_RUNNING) s.check = result;
}


Result addFromList(size_t i, const char* id, int slot) {
  if (!s_lock || !slotOk(slot, true) || !id || !*id) return s_lock ? BAD_INPUT : NOT_READY;
  uint8_t type;
  {
    Lock l;
    if (!s_draft || !hw::fanTypeValid(s_draft->type)) return NOT_READY;
    type = s_draft->type;
  }
  Fan f;
  Result r;
  listFanFor(type, i, id, f, r);
  if (r == OK) {
    Lock l;
    r = !s_draft ? NOT_READY : s_frozen ? ENDING : place(f, slot);
  }
  secureZero(&f, sizeof(f));
  return r;
}

Result remove(int slot) {
  if (!s_lock) return NOT_READY;
  if (!slotOk(slot, false)) return BAD_INPUT;
  Lock l;
  if (!s_draft) return NOT_READY;
  if (s_frozen) return ENDING;
  Fan none;
  memset(&none, 0, sizeof(none));
  setCur(slot, none);
  return OK;
}

Result undo(int slot) {
  if (!s_lock) return NOT_READY;
  if (!slotOk(slot, false)) return BAD_INPUT;
  Lock l;
  if (!s_draft) return NOT_READY;
  if (s_frozen) return ENDING;
  Slot& s = s_draft->slots[slot];
  const int k = s.orig.used ? findSame(s.orig) : -1;
  if (k >= 0 && k != slot) return IN_OTHER_SLOT;
  setCur(slot, s.orig);
  return OK;
}

Result accept(int slot) {
  if (!s_lock) return NOT_READY;
  if (!slotOk(slot, false)) return BAD_INPUT;
  Lock l;
  if (!s_draft) return NOT_READY;
  if (s_frozen) return ENDING;
  Slot& s = s_draft->slots[slot];
  if (!s.cur.used || (s.check != CHECK_UNREACHABLE && s.check != CHECK_NO_IP)) return BAD_INPUT;
  s.accepted = true;
  return OK;
}

Result manual(int slot, const char* ip, const char* secret, const char* serial, const char* product,
              const char* model) {
  if (!s_lock) return NOT_READY;
  if (!slotOk(slot, true)) return BAD_INPUT;
  Lock l;
  if (!s_draft || !hw::fanTypeValid(s_draft->type)) return NOT_READY;
  if (s_frozen) return ENDING;
  const uint8_t type = s_draft->type;
  const Fan* base = slot >= 0 && s_draft->slots[slot].cur.used ? &s_draft->slots[slot].cur : nullptr;

  Fan f;
  memset(&f, 0, sizeof(f));
  f.used = true;
  Result r = OK;
  if (type == hw::kFanTypeXiaomi) {
    if (!validIp(ip) || !fits(model, kXiaomiModelMax, isModelChar, true)) r = BAD_INPUT;
    else if (*secret) r = validToken(secret) ? OK : BAD_INPUT;
    else if (!base) r = BAD_INPUT;
    if (r == OK) {
      copyField(f.secret, sizeof(f.secret), *secret ? secret : base->secret);
      copyField(f.ip, sizeof(f.ip), ip);
      // Same token: the same fan, so keep what the cloud told about it.
      if (base && strcasecmp(base->secret, f.secret) == 0) {
        copyField(f.id, sizeof(f.id), base->id);
        copyField(f.name, sizeof(f.name), base->name);
        copyField(f.model, sizeof(f.model), *model ? model : base->model);
      } else {
        copyField(f.model, sizeof(f.model), model);
        copyName(f.name, model);
      }
    }
  } else {
    const bool sameSerial = base && strcasecmp(base->id, serial) == 0;
    if (!fits(serial, hw::kDysonSerialMax, isSerialChar) || !fits(product, hw::kDysonProductMax, isAlnumChar) ||
        (*ip && !validIp(ip))) {
      r = BAD_INPUT;
    } else if (*secret) {
      r = fits(secret, hw::kDysonCredMax, isCredChar) ? OK : BAD_INPUT;
    } else if (!sameSerial) {
      r = BAD_INPUT;
    } else if (strcmp(ip, base->ip) != 0) {
      // The check sends the password in plain text over MQTT, so only to the stored address.
      r = SECRET_REQUIRED;
    }
    if (r == OK) {
      copyField(f.id, sizeof(f.id), serial);
      copyField(f.product, sizeof(f.product), product);
      copyField(f.secret, sizeof(f.secret), *secret ? secret : base->secret);
      copyField(f.ip, sizeof(f.ip), ip);
      if (sameSerial) {
        copyField(f.name, sizeof(f.name), base->name);
        copyField(f.model, sizeof(f.model), base->model);
      }
    }
  }
  if (r == OK) {
    const int k = findSame(f);
    const int target = slot >= 0 ? slot : freeSlot(f);
    if (k >= 0 && k != target) r = IN_OTHER_SLOT;
    else if (target < 0) r = FULL;
    else {
      keepStored(f, target, false);  // the IP field is the user's entry
      setCur(target, f);
    }
  }
  secureZero(&f, sizeof(f));
  return r;
}

void appendState(String& o) {
  if (!s_lock) {
    o += "{\"ready\":false}";
    return;
  }
  uint8_t type;
  {
    Lock l;
    if (!s_draft) {
      o += "{\"ready\":false}";
      return;
    }
    type = s_draft->type;
  }
  // Which list items the slots hold already; the list is read without the draft lock held.
  int8_t inSlot[24];
  size_t listCount = 0;
  if (hw::fanTypeValid(type)) {
    for (size_t i = 0; i < sizeof(inSlot); ++i) {
      Fan f;
      Result r;
      if (!listFanFor(type, i, nullptr, f, r)) break;
      inSlot[i] = -1;
      if (r == OK) {
        Lock l;
        if (s_draft) inSlot[i] = static_cast<int8_t>(findSame(f));
      }
      secureZero(&f, sizeof(f));
      listCount = i + 1;
    }
  }

  Lock l;
  if (!s_draft) {
    o += "{\"ready\":false}";
    return;
  }
  const Draft& d = *s_draft;
  o += "{\"ready\":true,\"type\":\"";
  o += d.type == hw::kFanTypeXiaomi ? "xiaomi" : d.type == hw::kFanTypeDyson ? "dyson" : "none";
  bool changed = false;
  unsigned freeCount = 0;
  o += "\",\"slots\":[";
  for (uint8_t k = 0; k < kSlots; ++k) {
    const Slot& s = d.slots[k];
    const char* st = status(s, d.type);
    changed |= strcmp(st, "stored") != 0 && strcmp(st, "free") != 0;
    if (!s.cur.used) ++freeCount;
    if (k) o += ',';
    o += "{\"status\":\"";
    o += st;
    o += '"';
    if (s.cur.used) {
      o += ",\"enabled\":";
      o += s.cur.enabled ? "true" : "false";
      appendFan(o, s.cur);
      if (const char* c = checkName(s.check)) {
        o += ",\"check\":\"";
        o += c;
        o += '"';
      }
    }
    if (s.orig.used && strcmp(st, "stored") != 0) {
      o += ",\"was\":{\"enabled\":";
      o += s.orig.enabled ? "true" : "false";
      appendFan(o, s.orig);
      o += '}';
    }
    o += '}';
  }
  o += "],\"changed\":";
  o += changed ? "true" : "false";
  o += ",\"free\":";
  o += freeCount;
  o += ",\"in_slot\":[";
  for (size_t i = 0; i < listCount; ++i) {
    if (i) o += ',';
    o += static_cast<int>(inSlot[i]);
  }
  o += "]}";
}

}  // namespace FanSetupDraft

#endif  // HW_ENABLE_FAN_SETUP
