# Virtual Ride Control: Karoo Companion Channel

Specification of the channel from the Karoo app to Homewind (brief decision 14). Status: **specification, nothing built yet**. The state keys are final (package 1). Names marked *proposed* (session endpoint, UDP) are final only in the package 3 code. The receive path is built in package 3; the module's input side (package 1) must fit it.

Scope: one session call (HTTP) and one UDP stream. The protocol towards MyWhoosh and Zwift is not part of it (library `homewind-ride-controler-lib`).

---

## Roles and Decisions

- The Karoo is **read-only** in the first version: it cannot switch the feature or the input on Homewind. There is no answer per command; the state keys (below) are enough.
- "Direct" or "through Homewind" is the Karoo app's own mode: **Homewind Companion** = through Homewind (this channel), **Homewind Karoo** = direct (the Karoo runs its own OBC/Zwift server). Homewind does not decide that. Never both in one network.
- Defaults: feature **off**; input on the Touch = **Touch**; on the Basic the input is always the Karoo.

## State Keys (`GET /api/v1/state`)

New keys go **before** the `*_name` block; the 768-byte buffer fits (checked in package 1). Older firmware has none of them: the app detects the feature by the missing keys or by `404` on the session call.

| Key | Values | Meaning |
|-----|--------|---------|
| `rc` | `off`, `nowifi`, `waiting`, `app`, `lost` | Virtual Ride Control: feature off, no Wi-Fi, waiting for an app, an app is connected, app lost |
| `rc_proto` | `obc`, `zwift` | Protocol chosen on Homewind (applies with a reboot) |
| `rc_app` | name | Name of the connected app (empty unless `rc=app`). Comes from the network: printable ASCII only, other bytes `?`, `=` and `,` become `_`, leading and trailing spaces dropped, at most 32 bytes. Last key of the block, value to end of line |
| `rc_input` | `touch`, `karoo` | Selected input. Basic: always `karoo` |
| `rc_comp` | `0`, `1` | Companion connected: a valid packet within the last 3 s |

---

## 1. Session

**Endpoint: `POST /api/v1/action/ridecontrol/session`**, header `X-Homewind: 1` (as every action POST; without it `403`). Reason: all state-changing calls live under `/api/v1/action/<area>/<verb>`, and the brief's test entry is `/api/v1/action/ridecontrol/cmd`; the session sits in the same `ridecontrol` area. No parameters. Unlike `cmd`, it is in release builds.

| Case | Answer (proposed, plain text like the other action endpoints) |
|------|--------|
| OK | `200` `text/plain`: `token=<8 lowercase hex>` newline `port=47112` |
| Header missing | `403 Forbidden` |
| Feature off | `409` `ERR:ridecontrol_off` (no UDP socket is open) |
| Maintenance (OTA, factory reset, fan reset, manual) | `409` `ERR:maintenance_active` |
| Fan setup mode | `503` `{"ok":false,"error":"fan_setup"}` (existing answer of every `/api/` path there; the feature never starts) |
| Less than 2 s since the last accepted call | `429` `ERR:wait` (wait time in the `Retry-After` header, seconds) |
| System not ready | `503` `System not ready` |
| Firmware without the feature | `404` |

- The token is a random 32-bit value (never 0), **bound to the caller's IP**. Only one session exists: a new call, from any IP, **replaces** the old one and resets all counters (steer seq, event ids, dedupe table, the 3 s liveness).
- The session ends on: a new session, feature off, protocol change or reboot, maintenance, Wi-Fi reconnect with a new IP of the Karoo (source IP check fails). There is no explicit end call.
- **How the Karoo learns it is invalid:** UDP has no answer. The Karoo keeps polling `GET /api/v1/state` (as in Companion mode today). It registers again when it has sent packets for more than 3 s and `rc_comp=0` in two consecutive state answers, or when a state call fails and then works again, or when `rc` was `off`/`nowifi` and is not any more. Re-registering is idempotent for the Karoo: it takes the new token, restarts its counters at any value and continues. It must respect the 2 s rate limit.

## 2. UDP Packet

Port **47112**, UDP, to the device IP. 16 bytes, little endian, one packet per datagram. Homewind listens only while the feature is on (no listening socket otherwise).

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
| Events | 2 to 5 | event id | duplicate id inside **2 s** dropped (small table of recent ids with ESP receive time); new events go into the command queue (`xQueueSend`, no wait; full = drop and count) |

Each event is sent **3 times, 30 ms apart**, with the same event id, so a lost first copy is never "old". The first copy that arrives is the one acted on. The first steer packet after a new session is accepted whatever its seq.

## 4. Rates and Liveness

| Item | Value |
|------|-------|
| Steer packet | on a change of 0.5 degrees or more, up to 20 Hz |
| Keep-alive | **4 Hz**: sent whenever 250 ms have passed without another steer or keep-alive packet; carries the current angle and counts as a steer sample (shares the steer seq counter) |
| Companion connected (`rc_comp=1`) | a valid packet (any type) within the last **3 s**, by ESP receive time |

Without a live companion: no steering. When liveness is lost, Homewind clears the angle slot and calls `steer(NONE)` **once**. A late packet after that revives the companion and the slot. `rc_comp` counts valid packets even when the input filter (section 8) drops the commands.

## 5. Age

- Age is counted from the **ESP's receive time** (the callback stamps `millis`). The packet has no timestamp, and the Karoo's clock is not used.
- An event is dropped when more than **1.5 s** have passed between receive and the moment the owner task takes it from the queue. Stale commands are never sent late.
- At most **4 events pending** are handed on; further ones are dropped. Drops (age, queue full, over 4) are counted.

## 6. Angle to Steer

Done in the firmware, not in the library (decision 5). Constants in `Config.h`.

| Constant | Value | Meaning |
|----------|-------|---------|
| strength 0 point | 4 degrees | at or below: strength 0 |
| strength 1 point | 12 degrees | at or above: strength 1 |

- Strength = `(|angle| - 4) / (12 - 4)`, clamped to 0..1 (linear between).
- **Sign:** positive angle = right, negative = left. Steering is held by `steer(dir, strength)` until `steer(NONE)`.
- **Hysteresis around 4 degrees:** steering starts when `|angle| >= 4`, and ends only when `|angle| < 3` (proposed release point, **to be confirmed in package 3**). Between 3 and 4 an active steer keeps its direction. The sign flipping through 0 passes the release point.
- Light smoothing (about 100 ms) against Wi-Fi bursts.

## 7. Outside a Recorded Ride

The firmware treats packets the same whether or not a ride is recorded. Whether the Karoo app sends outside a recorded ride is the **Karoo app's choice**. **Open point for the hand-over note (package 4).** Recommendation: it sends whenever its Companion mode is active, the session is valid and `rc` is `waiting` or `app`.

## 8. Input Filter

Applied when a command is taken from the queue, in the owner task: with `rc_input=touch` all Karoo commands (events and angle) are dropped and counted; with `rc_input=karoo` Touch commands are dropped. On the Basic the input is always the Karoo, so Karoo commands are always accepted. A Karoo that sees `rc_input=touch` should stop sending; liveness still counts.

## 9. Security

Threat model: **Homewind's existing LAN trust**, stated, not solved. Anyone on the LAN can call the session endpoint, take the session and send commands; the token is sent in clear over HTTP and UDP. The token only stops stray packets and accidental senders; the source IP check stops a second host that did not register. Tokens and Wi-Fi data never go into logs, state, `system/info` or the repo. The session call is the only place where the token appears.

## 10. Modem Sleep and Latency

With BLE active Wi-Fi runs in modem sleep. Packets to the ESP arrive in DTIM-sized bursts of **100 to 300 ms**, whatever the sender does; the smoothing absorbs it. Package 3 measures the delay from packet to frame with modem sleep on: **target p95 under 300 ms** and no lost shift. If it fails, report with numbers; modem sleep is not switched off without Martin.
