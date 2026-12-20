# SuperBus protocol knowledge base

What each bus message means, how we know, and what is still open. `tools/concord.py` is the same
knowledge as code; change them together. Don't put serial numbers, people's names or user codes in this file.

**Confidence:** *Proven* = matched something we saw happen. *Strong* = layout and context both fit.
*Guess* = plausible only.
**Evidence so far:** recordings from one Concord 4, well over 100,000 valid messages, including a scripted session
of door, chime, bypass, arming and disarming steps. The RS-232 side is
from [concord232](https://github.com/JasonCarter80/concord232) and
[concord4-rs](https://github.com/JoeyEamigh/concord4-rs).

## The line
19200 baud, 8 data bits LSB first, parity, 1 stop bit. **Even parity = from the panel, odd = from a unit.** *Proven.*

    unit | length of whole message | command | data ... | checksum = (sum of all earlier bytes + 1) & 0xFF

Unit `FF` = everyone. Unit `FA` = a device with no unit number yet.

## Conversation
| Step | Panel | Unit | Confidence |
|---|---|---|---|
| Regular poll, each unit every 0.6 s | `uu 05 15 FF` | `81` nothing to send, or `82 ...` data | Proven |
| Open invitation, about every 25 ms | `FF 04 25` | any unit with news sends `82 ...`; key presses arrive here | Proven |
| Roll call. `FF 04 27` (sent twice) starts a round, about every 1.5 s; a unit answers `26` until it's acknowledged, then stays quiet for the rest of the round | `FF 04 26` | `82 serial` | Proven: 99.4% of 15,700 answers |
| Automation unit's heartbeat, every 2 s, on an open invitation | `FF 04 25` | `82 09 01` | Proven |
| Panel asks a unit to identify itself (after power-up) | `uu 04 03` | `82 serial` | Strong |
| Panel acknowledges data | `uu .. 04 ..`, repeating the capability or serial | | Proven |
| Panel gives a command | `uu .. cmd capability data` | `80` accepted | Proven |

Units answer within 0.76 to 2 ms of the end of the message (keypads 0.76, voice about 1.35, Alula 1 to 2).
Two units can answer `25` or `26` at once; the bytes then merge as a bitwise OR and the checksum fails. That's
normal and the panel just asks again. The panel marks a silent unit as `BUS FAILURE UNIT n`.
On open calls (`25`, `26`) they wait a random time instead: the Alula 1.1 to 9.2 ms, the others up to 14.7. The panel
waits about 7 ms for a unit that doesn't answer its own poll.

## Joining the bus (the template for our module)
1. Panel: `FF 04 26`.
2. New unit: `FA .. 8F serial` ("here I am"). A unit that keeps its number uses it instead of `FA`.
3. Panel: `FA 07 04 serial`.
4. Panel: `FF 08 29 serial unit`: assigns the unit number. Unit: `80`.
5. Panel: `uu 05 02 FF`. Unit: `82 FF` + 4-byte capability bitmap, first bit = capability 0.
6. Panel sends that capability's set-up commands, then polls it.

*Strong:* seen for five units, once each or twice.

Devices also rejoined **while the panel was running** (a communicator and a keypad, reconnected), in about 20 ms, with
no power cycle. The panel already knew those serials.

**A new serial is only learned during the power-up scan.** While the panel runs, it acknowledges `FA 08 8F serial 00`
with `FA 07 04 serial` but never sends `FF 08 29`. When the panel powered up with our board asking at the first roll
call, it gave the board a unit number and treated it like the existing automation unit: capabilities, heartbeat
acknowledged, status sent after `82 09 00 01 20`. **A second automation unit beside an existing one is accepted.**
From then on the panel sends the new unit the same automation messages as the existing one: zone list (`03`), zone
changes (`21`), arming (`22 01`), delays, events, lights and time. So a joined board needs no other automation device.
The panel answers `FF 08 29 serial FA` (unit unknown) to a garbled serial; the unit just identifies itself again.

## Model check
`tools/unit_model.py` predicts a unit's replies to polls and commands. Against the power-up recording it matched over
15,600 real replies from all five units. The misses were units still starting up, real data that a
unit chose to send, and two rules since added (`03`, `15 09`). It doesn't yet model the optional `25` and `26` calls.

## Capabilities
| Code | Meaning | On this panel |
|---|---|---|
| `11` | Text touchpad | Units 0, 1, 2 |
| `13` | Voice | Unit 3 |
| `09` | Automation module | Unit 4 |
| `10` | LED touchpad | None, but the panel still broadcasts for it |

Units 0 and 4 have consecutive serials: probably both the Alula. Unit numbers may change after a rescan, so
software should go by capability, never by unit number.

## Automation messages = the RS-232 protocol in a wrapper
**Panel to module:** `uu len 30 09 n payload`. **Module to panel:** `uu len 82 09 00 n payload`.
`payload` is the documented RS-232 message without its length and checksum; `n` is the payload length.

| Payload | Meaning | Confidence |
|---|---|---|
| `01` | Panel type and version | Strong (type 14 = Concord) |
| `03` | Zone: partition, area, group, number, kind, state, name | Proven: names match the installed zones |
| `06` | Bus device capability | Proven |
| `08` | End of list | Strong |
| `09` | **User code, in clear text** | Strong |
| `20` | Start over; request everything again | Strong, at power-up |
| `21` | Zone changed: partition, area, zone, state | Proven with two doors |
| `22 01` | Arming: partition, area, user(2), level. 1 off, 2 stay, 3 away | Proven from keypad and app |
| `22 02` | Alarm or trouble: partition, area, source, number, type, detail | Strong: the one seen was 15.21, `Bus Device Failure`, from a bus wiring fault |
| `22 03` | Entry/exit delay: partition, area, flags, seconds(2). `40` exit, `80` ended, `10` extended | Proven. When the exit delay ends, an *extended* exit period (240 s on our panel) starts, but the alarm is already armed |
| `22 04`, `05`, `06` | Siren set-up, sync (every 4 s), go | Guess beyond the names |
| `22 09` | Display text | Proven |
| `22 0C` | Features: `01` chime (proven), quick arm on; bit `40` unknown | Proven for chime |
| `22 0E` | Time: hour, minute, month, day, year | Proven |
| `23 01` | Lights | Strong |

| Module request | Meaning | Confidence |
|---|---|---|
| `20` | Send current status: arming, features and lights for each partition, and the time. Not zones | Proven at power-up |
| `02 03`, `02 06`, `02 09` | Send zones, device capabilities, user codes | Proven: that list follows |
| `40 partition area keys...` | Press keys | **Proven: the Alula app, and this project's board, arm and disarm this way.** Arm stay: one message with `2` (with the panel's quick arm option on, no code is needed). Disarm: one message with `1`, then after `ENTER CODE` one message with the four digits |

Zone state bits: 1 tripped, 10 bypassed (proven); 2 faulted, 4 alarm, 8 trouble (documentation).

### Event codes (`22 02`)
Payload: `22 02 partition area source number(3) type detail data(2)`. Source: 0 bus device, 1 local phone, 2 zone,
3 system, 4 remote phone. Full list: `tools/concord_events.py`, about 200 codes. **Proven here: 15.21 (bus device
failure), 8.0 and 9.0 (bypass, removed), 10.0 and 11.0 (disarm, arm), 18.5 and 18.6 (output on, off)**; the rest are from concord232. concord4-rs has the same alarm, fire-trouble,
bypass and system-trouble numbers, except 38 and 39, where we follow it.
The official "Automation Module Protocol" is on Scribd (72992097) but needs an account, so not checked.

| Type | Meaning | To Home Assistant? |
|---|---|---|
| 1, 2, 3 | Alarm, cancelled, restored | Yes, **except duress (x.16) and holdup (x.23)**, which must not show on a screen |
| 4-7 | Zone and fire trouble, cleared | Yes |
| 8, 9 | Bypass, removed | Yes |
| 10-14 | Opening, closing, user settings, partition events, tests | No; shown by `events.py` |
| 15, 16 | System trouble, cleared | Yes |
| 17, 18 | System settings and events | No; shown by `events.py` |

### Keypad trouble messages (Concord 4 manuals)
The manuals give words, not numbers. The likely-code column is our guess from matching names.

| Keypad says | Meaning | Likely code |
|---|---|---|
| AC POWER FAILURE | Transformer unplugged or power out; reported after 15 minutes | 15.5 |
| SYSTEM LOW BATTERY | Backup battery low; replace if still shown 24 h after power returns | 15.2 |
| SENSOR nn LOW BATTERY | Replace the sensor's battery | 6.5 (fire: 4.5) |
| SENSOR nn SUPERVISORY | Panel stopped hearing the sensor: battery, range, mounting | 6.4 (fire: 4.4) |
| SENSOR nn TAMPER | Cover open; close it, then trip the sensor | 6.6 (fire: 4.6) |
| SENSOR TROUBLE | Sensor fault, smoke not reset or dirty; wired: check the 2k end-of-line resistor | 6.1 or 6.3 |
| PHONE FAILURE | Couldn't reach the monitoring station after 3 + 5 tries; hides other troubles | 15.22 or 15.11 |
| AUXILIARY PHONE TROUBLE | Cellular backup fault | 15.28 or 15.23 |
| RECEIVER FAILURE / INTERFERENCE | Wireless receiver fault or jamming | 15.0 / 6.9 |
| AUXILIARY POWER FAILURE | Accessory power overloaded or faulty | 15.8 |
| MEMORY FAILURE | Panel memory fault; needs service | 15.15 or 15.16 |
| BUS FAILURE UNIT nn | Bus device nn not answering | 15.21, proven |

Trouble beeps: once a minute. `*` or arming/disarming silences them for 4 hours or more.
Sources: [quick guide p5](https://www.manualslib.com/manual/818116/Ge-Concord-4.html?page=5),
[installation manual pp108-116](https://www.manualslib.com/manual/2867629/Ge-Concord-4.html?page=108),
[4 Series user manual p51](https://www.manualslib.com/manual/57939/Ge-4-Series.html?page=51).

## Keypads (capability 11)
- **Key press:** unit sends `uu 07 82 11 00 key`, one key per message, after `FF 04 25`. *Proven* for `*` (`0A`) and the
  lower arrow / B key (`30`). Same key codes as RS-232.
- **Display:** `FF .. 24 FF partition-mask(2) 4B 11 text`. *Proven.*

## Not understood yet
| Message | Seen | Idea |
|---|---|---|
| `FF 27`, `FF 28`, `FF 2B` | Often, in pairs | Timing or end-of-broadcast marks |
| `uu 06 82 09 01` from the automation unit | Every 2 s | Heartbeat: also the answer to the direct poll `uu 05 15 09`. Meaning of `01` unknown |
| `54 11`, `5D 11`, `5B 11`, `41 13`, `5D 13`, `5B 13` | Power-up, then rarely | Keypad and voice set-up |
| `FF 24 .. 31/40/68/30 10`, `68 11`, `31 13` | With each display update | LED keypad status, beeps, speech |
| `82 13 ..` from the voice unit | 14 | Voice module status |

## Still to record
- A real alarm, a wrong code and a fire test, with the alarm on test: `22 02` type 1, siren messages.
- Trouble conditions: AC failure, low battery, tamper, supervisory.
- More than one partition, armed night, key fobs, lights and outputs.
- Any other panel model, and a genuine SuperBus 2000 Automation Module joining the bus.

## Control options
| | As a second automation module (`09`) | As another keypad (`11`) |
|---|---|---|
| Zone names and status | Directly | By listening to the Alula's messages |
| Control | `40` keypress message | Key presses, format already proven |
| Main risk | Panel may allow only one | Needs the Alula to stay for zone details |

A device can announce several capabilities, so one board might be both. Untested.

Chosen and proven: a second automation unit. Key messages `uu len 82 09 00 n 40 01 00 keys`: arm stay `02`, arm away
`03` (quick arm), disarm `01` then, after the panel's `04 09` ack, the four code digits. All worked on a live panel, from
Home Assistant, alongside an existing automation unit and the keypads. Panic keys are `0C` to `0E`; the board never
sends them.

## Setting the clock
There is no "set time" message: it is done through the keypad's system menu, with the master code.
- `9` then the master code: display `SYSTEM MENU`, then event 17.0 "program mode entry". The menu starts at TIME AND DATE.
- In program mode the panel sends the menu text only to the device in use, as `uu .. 4B 11 text`; a keypad answers `80`.
- `#` opens TIME (`HH:MM`); type HHMM (24-hour), `#` saves. `B` moves to DATE; type MMDDYY, `#` saves. `*` goes back to
  TIME AND DATE.
- System menu, in `B` order (it wraps): TIME AND DATE, USER CODES, OPTIONS, SET UP SCHEDULES, ATTACH SCHEDULES TO EVENTS,
  ENERGY SAVER, ATTACH LIGHTS TO SENSORS, EXIT PROGRAMMING, SYSTEM VERSION. `A` goes the other way.
- `#` on EXIT PROGRAMMING: event 17.2 "program mode exit with change" (17.1 without), then "clear automation image"
  and fresh status, including `22 0E` time and date.
- Key codes: `*` 0A, `#` 0B, A 2C, B 30.
- The panel keeps whole minutes only; `22 0E` = hour, minute, month, day, two-digit year.
- Proven: the same keys sent by the board as an automation unit set the clock.
