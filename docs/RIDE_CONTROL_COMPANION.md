# Virtual Ride Control: Karoo Companion Channel

Specification of the channel from the Karoo app to Homewind (brief decision 14). Status: **built in package 3 (firmware side)**. The names of the session endpoint, the UDP packet and the state key `rc_sess` are final (package 3); the other state keys are final since package 1. The receive path is built in package 3; the module's input side (package 1) must fit it.

Test sender for the Mac: `tools/karoo_sender.py` (`--help`).

Scope: one session call (HTTP) and one UDP stream. The protocol towards MyWhoosh and Zwift is not part of it (library `homewind-ride-controler-lib`).

---

## Roles and Decisions

- The Karoo is **read-only** in the first version: it cannot switch the feature or the input on Homewind. There is no answer per command; the state keys (below) are enough.
- "Direct" or "through Homewind" is the Karoo app's own mode: **Homewind Companion** = through Homewind (this channel), **Homewind Karoo** = direct (the Karoo runs its own OBC/Zwift server). Homewind does not decide that. Never both in one network.
- Defaults: feature **off**; input on the Touch = **Touch**; on the Basic the input is always the Karoo.

## State Keys (`GET /api/v1/state`)

New keys go **before** the `*_name` block; the 768-byte buffer fits (checked in package 1; with `rc_sess`, 10 bytes with its newline, the longest answer is 593 bytes, checked in package 3). Older firmware has none of them: the app detects the feature by the missing keys or by `404` on the session call.

| Key | Values | Meaning |
|-----|--------|---------|
| `rc` | `off`, `nowifi`, `waiting`, `app`, `lost` | Virtual Ride Control: feature off, no Wi-Fi, waiting for an app, an app is connected, app lost |
| `rc_proto` | `obc`, `zwift` | Protocol chosen on Homewind (applies with a reboot) |
| `rc_input` | `touch`, `karoo` | Selected input. Basic: always `karoo` |
| `rc_comp` | `0`, `1` | Companion connected: a valid packet within the last 3 s. Always `0` with `rc_input=touch` (no receiver) |
| `rc_sess` | `0`, `1` | Session valid **for the caller**: a session exists and the HTTP caller's IP equals the session IP. The value depends on who asks; other clients see `0`. |
| `rc_app` | name | Name of the connected app (empty unless `rc=app`). Comes from the network: printable ASCII only, other bytes `?`, `=` and `,` become `_`, leading and trailing spaces dropped, at most 32 bytes. Last key of the block (stays after `rc_sess`), value to end of line |

---

## 1. Session

**Endpoint: `POST /api/v1/action/ridecontrol/session`**, header `X-Homewind: 1` (as every action POST; without it `403`). Reason: all state-changing calls live under `/api/v1/action/<area>/<verb>`, and the brief's test entry is `/api/v1/action/ridecontrol/cmd`; the session sits in the same `ridecontrol` area. No parameters. Unlike `cmd`, it is in release builds.

| Case | Answer (plain text like the other action endpoints) |
|------|--------|
| OK | `200` `text/plain`: `token=<8 lowercase hex>` newline `port=47112` |
| Header missing | `403 Forbidden` |
| Feature off | `409` `ERR:ridecontrol_off` (no UDP socket is open) |
| Input is Touch | `409` `ERR:input_touch` (no UDP socket is open) |
| Maintenance (OTA, factory reset, fan reset, manual) | `409` `ERR:maintenance_active` |
| Protocol change or Zwift reset waits for its restart | `409` `ERR:restart_pending` |
| Caller's address not IPv4 | `409` `ERR:ipv4_only` |
| Ride Control not started yet (boot) | `503` `ERR:not_started` |
| Fan setup mode | `503` `{"ok":false,"error":"fan_setup"}` (existing answer of every `/api/` path there; the feature never starts) |
| Less than 2 s since the last accepted call | `429` `ERR:wait` (wait time in the `Retry-After` header, seconds) |
| System not ready | `503` `System not ready` |
| Firmware without the feature | `404` |

- The token is a random 32-bit value (never 0), **bound to the caller's IP**. Only one session exists: a new call, from any IP, **replaces** the old one and resets all counters (steer seq, event ids, dedupe table, the 3 s liveness).
- The session ends on: a new session, feature off, protocol change or Zwift reset (when accepted, before the restart) or reboot, maintenance, the input changing to Touch. There is no explicit end call. A new IP of the Karoo (Wi-Fi reconnect) does not end the session, but its packets fail the source check and `rc_sess` is `0` for the new address. A Wi-Fi reset ends it only with the reboot that follows.
- Ending or replacing a session is not a cancel. From the owner task's next pass (5 ms) on, queued events of the old session are dropped and a steer it held is released before the new session's angle is used. Commands the owner already took in that pass, and shifts or a turn already handed to the library, still run. Feature off, an input change and every stop release everything (also in the library).
- **When the Karoo sends:** only while it is really connected to Homewind. That needs all of these: its session call succeeded, and the state keys show `rc` not `off`/`nowifi`, `rc_input=karoo` and `rc_sess=1`. UDP has no answer, so the Karoo keeps polling `GET /api/v1/state` (as in Companion mode today). If any of them is missing, it sends nothing and starts a new session when the state allows it (feature on, input `karoo`, Wi-Fi up). The new call must respect the 2 s rate limit. A new session is idempotent for the Karoo: it takes the new token, restarts its counters at any value and continues.

## 2. UDP Packet

Port **47112**, UDP, to the device IP. 16 bytes, little endian, one packet per datagram. Homewind listens whenever the feature is on **and** the input is the Karoo, independent of whether the Karoo records a ride. With the feature off or the input Touch there is no listening socket. Packets without a valid session token are dropped.

| Offset | Size | Field | Meaning |
|--------|------|-------|---------|
| 0 | 1 | magic 0 | `'H'` (0x48) |
| 1 | 1 | magic 1 | `'W'` (0x57) |
| 2 | 1 | version | `1` |
| 3 | 1 | type | see below |
| 4 | 4 | token | u32, from the session call |
| 8 | 2 | steer seq | u16, own counter for types 1 and 6 |
| 10 | 2 | value | i16, angle in 0.1 degrees for types 1 and 6, else 0 |
| 12 | 2 | event id | u16, own counter for types 2 to 5 |
| 14 | 2 | reserved | u16, send 0, ignored |

| Type | Name | Fields used |
|------|------|-------------|
| 1 | steer | steer seq, value |
| 2 | shift up | event id |
| 3 | shift down | event id |
| 4 | turn left | event id |
| 5 | turn right | event id |
| 6 | keep-alive | steer seq, value (current angle) |

Unused fields are ignored. **Angle:** 0.1 degree units, right positive (value 150 = 15.0 degrees right, -80 = 8.0 degrees left); 0 = straight. One shift or one turn event is one action; turn duration is Homewind's choice.

**Validation (in the lwIP receive callback, short):** drop unless length is exactly 16, magic is `HW`, version is 1, type is 1 to 6, token equals the session token, source IP equals the session IP. Everything else is **dropped silently**, no answer, no log of contents. Only a counter per reason (length, magic, version, type, token, source, age, input filter, duplicate, queue full) is kept for diagnostics.

## 3. Two Streams

| Stream | Types | Ordering | Delivery |
|--------|-------|----------|----------|
| Steer | 1, 6 | steer seq, wrap-aware (newer = `int16(seq - last) > 0`); older or equal dropped | into **one latest-value slot** (spinlock); only the newest counts, nothing is queued |
| Events | 2 to 5 | event id | duplicate id inside **2 s** dropped (table of the last 16 ids with ESP receive time; an id stays for its 2 s, a new id while all 16 are kept is dropped and counted as duplicate); new events go into the command queue (`xQueueSend`, no wait; full = drop and count) |

Each event is sent **3 times, 30 ms apart**, with the same event id, so a lost first copy is never "old". The first copy that arrives is the one acted on. The first steer packet after a new session is accepted whatever its seq.

## 4. Rates and Liveness

| Item | Value |
|------|-------|
| Steer packet | on a change of 0.5 degrees or more, up to 20 Hz |
| Keep-alive | **4 Hz**: sent whenever 250 ms have passed without another steer or keep-alive packet; carries the current angle and counts as a steer sample (shares the steer seq counter) |
| Companion connected (`rc_comp=1`) | a valid packet (any type) within the last **3 s**, by ESP receive time |

**Keep-alives go out while connected, also without an app (`rc=waiting`)**, so Homewind can show "Companion connected". Shift, turn and steer go out only with `rc=app`. Without a live companion: no steering. The steer is also released when the newest angle is older than 1.5 s, even while events keep `rc_comp=1`. When liveness is lost, Homewind clears the angle slot and calls `steer(NONE)` **once**. A late packet after that revives the companion and the slot. With input Touch there is no receiver, so no liveness and `rc_comp=0`.

## 5. Age

- Age is counted from the **ESP's receive time** (the callback stamps `millis`). The packet has no timestamp, and the Karoo's clock is not used.
- An event is dropped when more than **1.5 s** have passed between receive and the moment the owner task takes it from the queue. Stale commands are never sent late.
- At most **4 events pending** are handed on; further ones are dropped. Drops (age, queue full, over 4) are counted.

## 6. Angle to Steer

Done in the firmware, not in the library (decision 5). Constants in `Config.h`; the strength 0 point is the `dead_zone` setting (`ridecontrol/settings?dead_zone=`, 3, 6, 9 or 12 degrees, default `HW_RC_STEER_START_DECIDEG` = 3 degrees, NVS key `ride_dz`). The same mapping, with the same setting, serves the Touch gyro.

| Constant | Value | Meaning |
|----------|-------|---------|
| strength 0 point (start) | `dead_zone`, default 3 degrees | at or below: strength 0 |
| release point | 1 degree below the start | an active steer ends below |
| strength 1 point | 8 degrees above the start (default 11 degrees) | at or above: strength 1 |

- Strength = `(|angle| - start) / 8`, clamped to 0..1 (linear between).
- **Sign:** positive angle = right, negative = left. Steering is held by `steer(dir, strength)` until `steer(NONE)`.
- **Hysteresis around the start (default 3 degrees):** steering starts when `|angle| >= start`, and ends only when `|angle| < start - 1` (release point set in package 3; device test pending). Between the two an active steer keeps its direction. The sign flipping through 0 passes the release point.
- A changed `dead_zone` applies at the owner task's next pass: a held steer is released once, and the next angle steers with the new start.
- Light smoothing (about 100 ms) against Wi-Fi bursts.
- **Turns while steering:** the library refuses a turn while a steer is held, also strength 0 inside the hysteresis band (2 to 3 degrees with the default start); such a turn is dropped and counted in `rc_d_burst`. Homewind applies the angle before it takes events from the queue, but with the smoothing a held steer ends only about 100 to 250 ms after the bar is straight (from 8 to 30 degrees); a turn sent sooner is dropped.

## 7. Outside a Recorded Ride

The firmware treats packets the same whether or not a ride is recorded. **Decision:** when the Karoo sends is the Karoo app's own rule, the same as in its direct mode: during a recorded or paused ride, or without recording when "Control without recording (indoor)" is on. Homewind does not check it. The conditions of section 1 (connected to Homewind) apply on top.

## 8. Input Filter

Applied when a command is taken from the queue, in the owner task: with `rc_input=touch` there is no receiver, so no Karoo packet arrives; a command still in the queue when the input changes to Touch is dropped and counted. With `rc_input=karoo` Touch commands are dropped. On the Basic the input is always the Karoo, so Karoo commands are always accepted. A Karoo that sees `rc_input=touch` sends nothing (section 1). The session ends when the input changes to Touch.

## 9. Security

Threat model: **Homewind's existing LAN trust**, stated, not solved. Anyone on the LAN can call the session endpoint, take the session and send commands; the token is sent in clear over HTTP and UDP. The token only stops stray packets and accidental senders; the source IP check stops a second host that did not register. Tokens and Wi-Fi data never go into logs, state, `system/info` or the repo. The session call is the only place where the token appears.

## 10. Modem Sleep and Latency

With BLE active Wi-Fi runs in modem sleep. Packets to the ESP arrive in DTIM-sized bursts of **100 to 300 ms**, whatever the sender does; the smoothing absorbs it. Package 3 measures the delay from packet to frame with modem sleep on: **target p95 under 300 ms** and no lost shift. If it fails, report with numbers; modem sleep is not switched off without Martin.
