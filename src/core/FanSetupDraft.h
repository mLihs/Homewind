/**
 * @file FanSetupDraft.h
 * @brief Fan slots of the fan setup mode as a draft in RAM
 *
 * Holds the stored fans and the changes of the session until Save. Only begin()
 * (reads) and save() touch the NVS, both from the loop task. The snapshot carries
 * the secret length, never the secret.
 */

#ifndef HOMEWIND_FAN_SETUP_DRAFT_H
#define HOMEWIND_FAN_SETUP_DRAFT_H

#include <stddef.h>
#include <stdint.h>

class String;

namespace FanSetupDraft {

constexpr uint8_t kSlots = 4;

enum Result { OK, BAD_INPUT, NOT_FOUND, FULL, IN_OTHER_SLOT, UNSUPPORTED, NOT_READY, SECRET_REQUIRED, ENDING };

/** Connection check of a new or changed slot (FanSetupCheck). */
enum Check : uint8_t { CHECK_NONE, CHECK_PENDING, CHECK_RUNNING, CHECK_OK, CHECK_REJECTED, CHECK_UNREACHABLE, CHECK_NO_IP };

/** What a check needs; holds the secret, so the caller zeroes it. */
struct CheckJob {
  uint8_t slot;
  uint8_t type;
  uint32_t gen;
  char ip[16];      // empty: Dyson without IP
  char id[24];      // Dyson serial
  char product[8];  // Dyson product type
  char secret[96];
};

enum SaveBlock { SAVE_OK, SAVE_CHECKING, SAVE_REJECTED };

/** Loop task, setup mode: reads the stored fans on the first call. rtcType is the type chosen
 *  before the mode; it counts only while the NVS has none. */
void begin(uint8_t rtcType);
/** The stored fans are read. */
bool ready();
/** Loop task, after the login task ended: writes the draft to the NVS when it differs from the
 *  stored fans (FanController::writeSetupFans). */
enum SaveResult : uint8_t { SAVE_FAILED, SAVE_UNCHANGED, SAVE_WRITTEN };
SaveResult save();
/** Loop task, before the restart: zeroes and frees the draft. */
void wipe();

/** A slot waits for its check. */
bool checkPending();
/** Loop task: takes the first slot waiting for its check and marks it running. */
bool takeCheck(CheckJob& job);
/** Loop task: the IP found for a Dyson; ignored once the slot changed. */
void setCheckIp(const CheckJob& job);
/** Loop task: ignored once the slot changed. */
void finishCheck(const CheckJob& job, Check result);
/** Save waits for running checks and refuses a rejected key. SAVE_OK freezes the draft: every
 *  change after it answers ENDING, so nothing unchecked reaches save(). */
SaveBlock freezeForSave();

/** Web handlers. slot -1 = first free slot. i and the id (Xiaomi did, Dyson serial) name a list item. */
Result addFromList(size_t i, const char* id, int slot);
Result remove(int slot);
Result undo(int slot);
/** Empty secret keeps the current one when the slot holds the same fan. */
Result manual(int slot, const char* ip, const char* secret, const char* serial, const char* product,
              const char* model);

/** Appends the draft as a JSON object. */
void appendState(String& out);

}  // namespace FanSetupDraft

#endif  // HOMEWIND_FAN_SETUP_DRAFT_H
