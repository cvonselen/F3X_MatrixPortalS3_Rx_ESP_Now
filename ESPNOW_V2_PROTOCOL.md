# f3k-timer ESPNow Broadcast Protocol v2 — Receiver Update Guide

Self-contained guide for updating a receiver (scoreboard, remote, LED matrix, etc.)
from the v1 to the v2 broadcast format sent by `plugin_espnow.py` in f3k-timer.

Audience: someone updating a receiver project who has not seen the f3k-timer code.

---

## 1. Summary of what changed

| Area                    | v1                                              | v2                                                                       |
| ----------------------- | ----------------------------------------------- | ------------------------------------------------------------------------ |
| `time` payload          | `state.get_dict()` (verbose keys, `time_s`)     | Compact keys (`st`, `rm`, `run`, `of`, `nf`, `sc`, `sl`, `r`, `g`, ...)  |
| Countdown               | Receiver displays whatever string arrived       | Receiver **self-clocks** from `rm` using its own millisecond clock       |
| Display time string     | Sent as `time_s` (`"MM:SS"`)                    | **Removed** — receiver formats it from `st`/`rm` and `of`                |
| Section                 | `sect` long text (`"Working Time"`)             | `sc` two-letter code (`"WT"`)                                            |
| Pause                   | Nothing sent while paused (display froze)       | `run:false` packet on pause, then 1 Hz `run:false` heartbeat             |
| Second boundary         | Up to ~167 ms lag behind audio                  | A packet is sent exactly at each second boundary                         |
| Pilot definitions       | One `p_def` packet per pilot                    | One or more batched `p_defs` packets (array of pilots)                   |
| Time of day             | `time_s` = `"HH:MM"`, `sect` = `"Actual Time HH:MM"` | `sc:"TD"` with `hm:"HH:MM"`                                         |
| Oversize packets        | Assert                                          | Dropped by sender with an error log (limit 235 bytes JSON)               |

Unchanged: broadcast to `FF:FF:FF:FF:FF:FF`, channel 4, JSON envelope
`{"t": <type>, "d": <data>}`, and the remote-control command path
(`{"command": "UN/PAUSE"}` etc. sent back to the host).

---

## 2. Transport

- ESP-NOW broadcast to `FF:FF:FF:FF:FF:FF`, Wi-Fi channel 4. No pairing.
- Payload is ASCII JSON (non-ASCII is escaped as `\uXXXX` by the sender).
- Sender limits each JSON message to **235 bytes**. Batched messages are kept below
  ~220 bytes. Allocate a receive buffer of at least 251 bytes.
- Delivery is unreliable broadcast. Design for lost and duplicated packets.
- **Do not de-duplicate identical consecutive packets in a way that discards state
  you need.** (Some v1 receivers drop a packet identical to the previous one. That is
  still safe for v2 because `rm` changes while running, but paused heartbeats are
  byte-identical and will be dropped — harmless, since the state is unchanged.)

---

## 3. Message types

```json
{"t": "<type>", "d": <data>}
```

| `t`        | Sent when                                                                        | `d`                         |
| ---------- | -------------------------------------------------------------------------------- | --------------------------- |
| `"time"`   | ~3 Hz while running, plus one at every second boundary, on pause, and 1 Hz while paused, and ~1 Hz in time-of-day mode | Timer state object (section 4) |
| `"p_defs"` | During prep: at section start and when 55 s remain in each minute                 | Array of pilot objects      |
| `"p_list"` | Immediately after the `p_defs` packet(s)                                          | Array of pilot IDs (ints)   |

`p_def` (singular, one pilot per packet) **no longer exists**.

---

## 4. `"time"` payload

### 4.1 Countdown mode (all sections except `TD`)

| Key   | Type            | Meaning                                                                                       |
| ----- | --------------- | --------------------------------------------------------------------------------------------- |
| `st`  | int             | Seconds remaining in the current section, rounded **up** (`ceil`). Raw value, excludes `of`.  |
| `rm`  | int             | Milliseconds remaining in the section at the moment the packet was built.                      |
| `run` | bool            | `true` = timer running. `false` = paused.                                                      |
| `of`  | int             | Offset (seconds) to **add** to the countdown for display. `0` when not used.                   |
| `nf`  | bool            | `true` during no-fly periods.                                                                  |
| `sc`  | string          | Section code (section 5).                                                                      |
| `sl`  | int             | Total length of the current section in seconds.                                                |
| `r`   | int \| `"-"`    | Round number.                                                                                  |
| `g`   | string \| `"-"` | Group letter (`"A"`, ...).                                                                     |
| `f`   | int \| `"-"`    | Flight number within this section type in the group.                                           |
| `tn`  | string          | Task name with the `"X - "` prefix stripped (e.g. `"Last Flight"`).                            |

Example:

```json
{"t":"time","d":{"st":300,"rm":299870,"run":true,"of":0,"nf":false,"sc":"PT","sl":300,"r":1,"g":"A","f":1,"tn":"Last Flight"}}
```

Paused (frozen at 1:12 remaining):

```json
{"t":"time","d":{"st":72,"rm":72000,"run":false,"of":0,"nf":false,"sc":"WT","sl":600,"r":2,"g":"B","f":1,"tn":"Poker"}}
```

Notes:

- When `run` is `false`, `rm` is simply `st * 1000` (it is not a live value).
- `of` is the "countdown to working time" feature: during prep/test/no-fly the host can
  show the total time until working time starts. Display value is `slot + of`.
  Use the **raw** `st` (without `of`) for section-relative logic such as
  flashing/colour changes in the last seconds, to match the audio callouts.
- `nf` is the flag to drive fly/no-fly colour. Do not infer it from `sc`
  (for example, prep can be no-fly or not depending on event config).

### 4.2 Time-of-day mode (`sc == "TD"`)

Sent while the event is not running (before start). This is **not a countdown**.
Only two keys are present:

| Key  | Type   | Meaning                                       |
| ---- | ------ | --------------------------------------------- |
| `sc` | string | `"TD"`                                        |
| `hm` | string | Current local time on the host, `"HH:MM"`     |

```json
{"t":"time","d":{"sc":"TD","hm":"09:45"}}
```

Receiver behaviour: display `hm` exactly as sent; no self-clocking; treat as not
no-fly; show round/group as `-`. Section label (if shown): `"Actual Time HH:MM"`.
All of `st`, `rm`, `run`, `nf`, `r`, `g`, `f`, `tn` are absent — use defaults
(`|` / `.get()` with fallbacks) and do not treat absence as an error.

---

## 5. Section codes (`sc`)

| Code | Section                    | Suggested label               | Countdown? |
| ---- | -------------------------- | ----------------------------- | ---------- |
| `PT` | Preparation time           | `Preparation Time`            | yes        |
| `TT` | Test flying time           | `Test Flying Time`            | yes        |
| `NF` | No-fly time                | `No Fly Time`                 | yes        |
| `WT` | Working time               | `Working Time`                | yes        |
| `LT` | Landing window             | `Landing Window`              | yes        |
| `WA` | Waiting for next group     | `Waiting for next group`      | yes        |
| `AN` | Announcement in progress   | `Announcement in progress`    | **no** — show `--:--` (blank) |
| `TD` | Time of day (event idle)   | `Actual Time HH:MM`           | **no** — show `hm` |
| `ST` | Unknown / no section       | (blank)                       | —          |

Note: earlier planning notes used `WK`, `LD`; the real codes are `WT` and `LT`.
Treat unknown codes as "show the countdown, blank label".

While `AN` is active the host is playing the pilot roster announcement; `st`/`rm`
are stale and must not be displayed.

---

## 6. Self-clocking countdown (required)

The display must be driven by the receiver's **own millisecond clock**, not by packet
arrival. Packets (about 3 per second) only re-anchor the clock. This gives smooth,
audio-aligned digit changes and survives packet loss.

No unix time or NTP is needed on the receiver. `rm` is relative, so there are no
single-precision float problems (unix time ~1.75e9 loses precision in a 32-bit float).

### 6.1 On receiving a countdown `time` packet

```
anchor_ms  = now_ms()        # take this timestamp as early as possible,
                             # ideally in the receive callback, not after queuing
anchor_rm  = rm              # int
running    = run
frozen_st  = st
offset     = of
# apply immediately; no interpolation (covers skips/jumps)
```

### 6.2 Every ~50–100 ms (display refresh)

```
if running:
    remaining = max(0, anchor_rm - (now_ms() - anchor_ms))
    slot = ceil(remaining / 1000)          # (remaining + 999) / 1000 in ints
else:
    slot = frozen_st                       # paused: frozen, do not count

shown = slot + offset
text  = format("%02d:%02d", shown / 60, shown % 60)   # clamp minutes to 99
```

`ceil(remaining / 1000)` is the same rule the host uses, so digits change at the
same instant as the audio callouts. Only redraw when the string changes.

Use unsigned-safe arithmetic for the elapsed time, e.g. in C:
`int32_t remaining = anchor_rm - (int32_t)(millis() - anchor_ms);`

### 6.3 Flip / animation scheduling (matrix/flip-digit displays)

The next digit change happens when `remaining` reaches `(slot - 1) * 1000`. In local
time that is:

```
flip_at_ms = anchor_ms + anchor_rm - (slot - 1) * 1000
start_animation_at = flip_at_ms - flip_duration_ms
```

- Recompute on every packet.
- If the target time has already passed, snap straight to the new digit without
  animating.
- Flip timing must **never** depend on packet arrival.

### 6.4 Packet build-to-receipt delay

The few milliseconds between the host building the packet and the receiver getting
it is not compensated. Packets arrive ~3 times per second, so the error does not
accumulate.

### 6.5 What happens when packets stop arriving

While `run == true` the receiver keeps counting from the last anchor and will hold at
`00:00` at the end of the section. It is up to the receiver whether to show a
"no signal" indication after some timeout (for example, 3–5 s without a packet).
Pause heartbeats and the second-boundary packets mean a healthy link delivers at
least one packet per second.

---

## 7. Pause and resume

- On pause the host sends a `time` packet with `run:false`, then repeats one every
  second while paused (so receivers that missed the first one recover).
- While `run == false`: **freeze the display at `st + of`** and cancel any scheduled
  or in-progress flips. Do not count down.
- On resume, the next packet has `run:true` and a fresh `rm`; re-anchor as normal.
  Resume rewrites the end time on the host, so the first packet after resume is
  authoritative.
- Pause state is not sent at all before the event starts (time-of-day mode is
  used instead).

## 8. Skips (FWD, REW, `<SKIP`, `SKIP>`)

These rewrite the host's end time. The next packet (at most ~333 ms later) carries
the new `rm` and (possibly) new `sc`/`g`/`r`. Apply it immediately without
interpolation and reschedule any pending flip.

---

## 9. Pilot data

### 9.1 `"p_defs"` — batched pilot definitions

`d` is an array of pilot objects:

```json
{"t":"p_defs","d":[{"id":1,"name":"Jane Smith"},{"id":2,"name":"Alan Jones"}]}
```

| Field  | Type   | Meaning                           |
| ------ | ------ | --------------------------------- |
| `id`   | int    | Pilot ID (matches entries in `p_list`) |
| `name` | string | Full display name                 |

A large group may be split across **several** `p_defs` packets (each kept under
~220 bytes). Upsert each pilot into a map keyed by `id`.

### 9.2 `"p_list"` — group composition and flying order

```json
{"t":"p_list","d":[2,1,5,3,4]}
```

Sent immediately after the last `p_defs` packet of a burst. Treat it as "roster
transmission complete": at this point every ID in the list should be in your pilot
map, and the list gives the flying order for the current group.

### 9.3 Timing

Only sent during the prep section: at the start of the section, and again once a
minute (when 55 s remain in each minute of prep). Cache the roster for use during
working time. Note that `p_defs` + `p_list` now arrive back-to-back in the same
second, rather than `p_list` ~5 s after a run of `p_def` packets.

---

## 10. Remote control (unchanged)

Remotes send a broadcast JSON packet the host maps to player commands:

```json
{"command": "UN/PAUSE"}
```

| `command`  | Host action      |
| ---------- | ---------------- |
| `UN/PAUSE` | pause / resume   |
| `REW`      | skip back 10 s   |
| `FWD`      | skip forward 10 s|
| `<SKIP`    | restart section  |
| `SKIP>`    | next section     |

Unknown values fall back to pause/resume.

---

## 11. Migration checklist

1. Parse the new `time` keys (`st`, `rm`, `run`, `of`, `nf`, `sc`, `sl`, `r`, `g`,
   `f`, `tn`). Use safe defaults for missing keys.
2. Stop reading `time_s`, `slot_time`, `no_fly`, `r_num`, `g_let`, `f_num`, `sect`,
   `task_name`.
3. Map `sc` to your display mode/label (section 5). Show `--:--` for `AN`.
4. Handle `sc == "TD"`: show `hm` as-is, no self-clocking.
5. Implement the self-clocking countdown (section 6): timestamp packets on receipt,
   refresh every 50–100 ms, `slot = ceil(remaining/1000)`, display `slot + of`.
6. Implement the frozen display for `run == false` (section 7); cancel flips.
7. For flip displays, schedule flips from the local clock (section 6.3).
8. Replace `p_def` handling with `p_defs` (array) and keep `p_list` as the
   "roster complete" marker.
9. Ensure your receive buffer is at least 251 bytes and JSON parse capacity covers a
   `p_defs` array of several pilots.
10. Test: normal run, pause/resume, skips, countdown-to-working-time (`of > 0`),
    announcement (`AN`), waiting (`WA`), and idle time of day (`TD`).

## 12. Quick reference — v1 to v2 key mapping

| v1 key      | v2 equivalent                                                   |
| ----------- | --------------------------------------------------------------- |
| `slot_time` | `st` (raw) and `of` (offset); display = `ceil(remaining/1000) + of` |
| `time_s`    | computed by receiver from the self-clocked value                |
| `no_fly`    | `nf`                                                            |
| `r_num`     | `r`                                                             |
| `g_let`     | `g`                                                             |
| `f_num`     | `f`                                                             |
| `sect`      | `sc` (code) — map to label on the receiver                      |
| `task_name` | `tn` (prefix already stripped)                                  |
| —           | `rm`, `run`, `sl` (new)                                         |
| `p_def`     | `p_defs` (array)                                                |
| `p_list`    | `p_list` (unchanged)                                            |
