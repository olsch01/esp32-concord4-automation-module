# ESP32 Concord 4 Automation Module

[![CI](https://github.com/olsch01/esp32-concord4-automation-module/actions/workflows/ci.yml/badge.svg)](https://github.com/olsch01/esp32-concord4-automation-module/actions/workflows/ci.yml)
[![License: Apache 2.0](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)

An ESP32 board that joins the RS-485 **SuperBus 2000** inside a **Concord 4** alarm panel as an automation module, and
connects it to **Home Assistant**: zones, arming state and keypad text, plus arm stay, arm away, disarm, and setting the
panel's clock from internet time.

The usual way to connect a Concord 4 to home automation is the SuperBus 2000 Automation Module and its RS-232 port,
and that module is hard to find. This project takes its place on the bus, with a small ESP32 board and an RS-485 module.

> **Status: working, tested on one Concord 4**, beside an existing automation device (an Alula communicator), with
> overnight runs and no missed polls.

> [!WARNING]
> This is a hobby project, not a life-safety device. **Don't rely on it for burglary, fire or carbon monoxide alerts.**
> Keep your keypads, sirens and monitoring. It talks on your alarm's bus: wiring mistakes can take keypads off the bus,
> and anyone who can use your Home Assistant with a valid code can disarm the alarm.

## Contents
[Features](#features) · [How it works](#how-it-works) · [Will it work on my panel?](#will-it-work-on-my-panel) ·
[Hardware](#hardware) · [Wiring](#wiring) · [Install](#install) · [Home Assistant](#home-assistant) ·
[Configuration](#configuration) · [Tools](#recording-and-decoding-tools) · [Limitations](#known-limitations) ·
[Troubleshooting](#troubleshooting) · [Security](#security-and-privacy) · [Roadmap](#roadmap) ·
[Contributing](#contributing) · [Credits](#credits-and-license)

## Features

| Feature | Status |
|---|---|
| Joins the bus as an automation module | Tested on a real panel |
| Door and window zones | Tested on a real panel |
| Arming state: disarmed, stay, away, exit delay, entry delay | Tested on a real panel |
| Arm stay, arm away and disarm from a Home Assistant alarm panel | Tested on a real panel |
| Set the panel clock from internet time, one button | Tested on a real panel |
| Keypad display text | Tested on a real panel |
| Bypassed zones, chime on/off | Tested on a real panel |
| Bus health, and a warning when a bus device stops answering | Tested on a real panel |
| Alarm triggered, zone faults and trouble, about 200 event names | Built from documentation, **not tested against a real event** |
| Smoke and glass break zones | Same zone messages, **not tested by tripping a detector** |
| Partitions 2 to 6, armed night | Built, not tested |
| Raw bus recording over Wi-Fi, with decoding tools | Tested on a real panel |
| Bypass, panic and other key presses | **Left out on purpose** |

Everything runs locally: no cloud service or MQTT broker.

## How it works

```mermaid
flowchart LR
  P[Concord 4 panel] <-->|SuperBus, RS-485| K[Keypads, voice,<br/>communicator]
  P <-->|A / B / GND| M[3.3 V RS-485 module]
  M <-->|receive GPIO2<br/>transmit GPIO0, enable GPIO1| E[ESP32-C6<br/>ESPHome]
  E <-->|ESPHome API, encrypted| H[Home Assistant]
  E -.->|TCP 2485, raw timings| T[Recording tools]
```

1. `edge_sniffer` uses the ESP32's capture hardware to timestamp every change on the line.
2. `concord_superbus` rebuilds the bytes (19200 baud, with a parity bit that shows who is talking), checks each
   message's checksum, and works out the alarm's state.
3. `superbus_unit` answers the panel's polls as an automation module, about 1 ms after each one, and sends key presses
   when Home Assistant asks. The transmitter is on only while a reply is going out.
4. ESPHome connects it all to Home Assistant.

The bus protocol isn't publicly documented as far as we could find, so we worked it out from recordings.
**[docs/PROTOCOL.md](docs/PROTOCOL.md)** has the details, with a confidence level for each claim. The short version:

    unit | length | command | data ... | checksum = (sum of all earlier bytes + 1) & 0xFF

The panel's automation messages turn out to be the documented RS-232 messages inside a small bus wrapper.

## Will it work on my panel?

| Panel | Expectation |
|---|---|
| Concord 4 with an Alula communicator | This is what we tested |
| Concord 4 with only keypads, or another automation device | Expected to work: once joined, the panel sends the board everything directly. Not tested |
| Concord Express, older Concord, Advent | Unknown. Reports welcome |

**The panel learns a new bus device only when it powers up** (on ours). Plan to power the panel down and up, AC and
battery, once the board is asking to join. [docs/INSTALL-JOIN.md](docs/INSTALL-JOIN.md) has the steps.

## Hardware

| Part | Notes |
|---|---|
| **Seeed Studio XIAO ESP32-C6** | What the config is written for. Other ESP32s need the MCPWM capture hardware, and pin, board and antenna changes; not tested |
| **3.3 V RS-485 module** (MAX3485 or SP3485) | Ours is marked `ZY-SP485` / `ZY-MAX485`. **Not a 5 V MAX485 board.** It must bring out the enable pin (EN, or DE and /RE); "automatic direction" modules can't be controlled safely |
| **10 k resistor** | Holds the transmitter off while the board restarts or updates |
| **USB power supply** and USB-C cable | Powers the XIAO. We don't power it from the panel |
| **Hookup wire** | Three wires to the panel: A, B, GND |
| **Soldering iron** | Three small resistors must come off the module |
| **Multimeter and one AA battery** | For the safety checks before touching the panel |

You also need Home Assistant, Python 3 and [ESPHome](https://esphome.io) (developed with 2026.11.1).

## Wiring

```text
   XIAO ESP32-C6                     RS-485 module               Concord 4 panel
  +---------------+                +-----------------+          +---------------+
  |           3V3 |----------------| VCC           A |----------| BUS A         |
  |           GND |--+-------------| GND           B |----------| BUS B         |
  |               |  |             |             GND |----------| GND           |
  |               | [10k]          |                 |          |               |
  |               |  |             |                 |     X----| +12V (unused) |
  |    D1 (GPIO1) |--+------------>| EN              |          +---------------+
  |    D0 (GPIO0) |--------------->| RXD (DI)        |
  |    D2 (GPIO2) |<---------------| TXD (RO)        |
  |           USB |<-- USB power   +-----------------+
  +---------------+
```

| Module pin | Goes to | Purpose |
|---|---|---|
| VCC, GND | XIAO 3V3, GND | Power |
| EN (DE and /RE) | XIAO D1 / GPIO1, **and 10 k to GND** | Transmitter on only while the board replies |
| RXD (DI) | XIAO D0 / GPIO0 | Data to send |
| TXD (RO) | XIAO D2 / GPIO2 | Received data |
| A, B, GND | Panel BUS A, BUS B, GND | In parallel with the existing devices |

Rules that matter:

1. **Remove the module's 120 ohm (`121`) and both 4.7 k (`472`) resistors first.** With the 4.7 k ones fitted, our panel
   lost two devices and showed `BUS FAILURE`.
2. **The 10 k resistor from EN to GND isn't optional.** Without it, EN floats during a restart and could block the bus.
3. **Never connect the panel's +12V.**
4. Connect GND before A and B. If a keypad shows `BUS FAILURE` for another unit, unplug A and B.

If the alarm is monitored, have it put on test while you work.

## Install
Installation goes in two stages: first the board only listens, with its transmitter wired off, to prove the wiring and
timing on your panel; then it is rewired and joins.

```bash
git clone https://github.com/olsch01/esp32-concord4-automation-module.git
cd esp32-concord4-automation-module
pip install esphome
cp firmware/secrets.yaml.example firmware/secrets.yaml
```

1. Fill in `firmware/secrets.yaml`. The comments show how to generate each key. Git ignores this file.
2. In `firmware/bridge.yaml`, replace the example zones with yours. If you don't know the numbers, leave them for now,
   then open each door and watch `tools/events.py`.
3. **Listen first.** Wire the module with EN and RXD tied off as in [docs/INSTALL-LISTEN.md](docs/INSTALL-LISTEN.md), do its desk test,
   and flash `bridge.yaml` by USB-C with A and B not connected (`cd firmware && esphome run bridge.yaml`; hold BOOT
   while plugging in if it isn't detected). Connect the panel and check the display text and bus health in Home
   Assistant. Optionally run `bridge-dryrun.yaml` to measure reply timing without sending anything.
4. **Join.** Rewire as above and follow [docs/INSTALL-JOIN.md](docs/INSTALL-JOIN.md): desk checks, then install
   `bridge-join.yaml` over Wi-Fi with A and B unplugged. Set your time zone in it first. Connect the panel, and power the
   panel down and up if it doesn't take the board within a minute.
5. In Home Assistant, go to **Settings > Devices & services**. Add the discovered device, or add ESPHome with the board's
   address. Enter the `superbus_api_key` from your secrets file.

After joining, the panel sends the board its full status. Zones it hasn't reported yet show "unknown" until they change.

## Home Assistant

| Entity | Type | Does |
|---|---|---|
| Alarm | alarm control panel | Arm home (stay), arm away, disarm. Disarming asks for a code each time |
| Last alarm command | text sensor | What happened to the last command, for example `the panel accepted it` or `no answer from the panel` |
| One per zone | binary sensor | on = open or in alarm |
| Alarm state | text sensor | `disarmed`, `arming`, `armed_home`, `armed_away`, `armed_night`, `pending`, `triggered`, `unknown` |
| Keypad display | text sensor | What the keypad shows |
| Last alarm event | text sensor | For example `Bypass: direct bypass, zone 3` |
| Zone problems | text sensor | `none`, or for example `zone 3 bypassed` |
| Chime | binary sensor | on / off |
| Panel clock code, Set panel clock | text (password), button | Type the master code, then press within 2 minutes. If the panel clock is more than a minute off, the board sets it |
| Join the bus | switch | On by default; off makes the board silent (the panel will then report it missing) |
| Alarm bus, Alarm bus device missing | binary sensors | Bus health |
| Bus participation, Bus participation problem, Slowest reply, Late replies | sensors | How the board is doing on the bus |
| Bus edge rate, Shortest pulse, Dropped edges, WiFi signal | sensors | Diagnostics |

`arming` is the exit delay and `pending` is the entry delay. Entity IDs depend on your device name and area, so
check them in Home Assistant before copying these examples.

```yaml
# Dashboard card
type: alarm-panel
entity: alarm_control_panel.superbus_bridge_alarm
states: [arm_home, arm_away]
```

```yaml
# Automation: turn on the hall light when someone comes in during the entry delay
triggers:
  - trigger: state
    entity_id: sensor.superbus_bridge_alarm_state
    to: pending
actions:
  - action: light.turn_on
    target:
      entity_id: light.hall
```

## Configuration

`bridge-join.yaml` includes `bridge.yaml` (zones and decoder), which includes `sniffer.yaml` (board, Wi-Fi and capture).

| `superbus_unit:` option | Default | Meaning |
|---|---|---|
| `rx_pin`, `tx_pin`, `enable_pin` | | Receive, transmit and enable GPIOs. Only 0, 1 and 2 are accepted for output on the XIAO |
| `dry_run` | `true` | Works out replies without sending anything; `shadow_unit` names the unit to imitate. `bridge-join.yaml` sets it to `false` |
| `join`, `alarm_panel`, `last_command` | off | Join switch, alarm panel and command result |
| `set_clock` | off | `code` (text) and `button`; needs an ESPHome `time` component (found automatically, or set `time_id`) |
| `status`, `problem`, `slowest_reply`, `missed_replies` | off | Diagnostics |

| `concord_superbus:` option | Default | Meaning |
|---|---|---|
| `partition` | `1` | Partition to follow, 1 to 6 |
| `zones` | none | List of `number`, `name` and any [binary sensor](https://esphome.io/components/binary_sensor/) option, such as `device_class` |
| `alarm_state`, `display`, `last_event`, `zone_problems` | off | Text sensors |
| `chime`, `bus_online`, `unit_problem` | off | Binary sensors |

| `edge_sniffer:` option | Default | Meaning |
|---|---|---|
| `rx_pin` | required | GPIO number connected to the module's receiver output |
| `token` | required | 16 to 64 characters; needed to record from the board |
| `port` | `2485` | TCP port for recording |
| `edge_rate`, `shortest_pulse`, `dropped_edges` | off | Diagnostic sensors |

## Recording and decoding tools
Python 3 only, no packages to install. Developed on macOS.

| Command | Does |
|---|---|
| `python3 tools/capture.py my-test --seconds 300` | Records the bus. Type a note and press Enter to mark what you're doing |
| `python3 tools/events.py captures/<file>.sbcap` | Readable timeline: zones, arming, keys, display, trouble |
| `python3 tools/events.py --follow` | Same, live, while `capture.py` runs |
| `python3 tools/analyze.py captures/<file>.sbcap` | Line settings, signal quality, every message type |

If `superbus-bridge.local` isn't found, give the address: `--host 192.0.2.10`. User codes and typed digits are masked
unless you pass `--show-codes`. The board's own replies don't appear in recordings, because its receiver is off while it
talks.

```text
firmware/   ESPHome configs and the three components
tools/      Recorder, decoder, message meanings, offline model of a bus device
tests/      Run with: python3 -m unittest discover -s tests   (the C++ tests need clang++)
docs/       INSTALL-LISTEN.md (stage 1), INSTALL-JOIN.md (stage 2), PROTOCOL.md
```

## Known limitations
- Control is limited to arm stay, arm away, disarm and setting the clock. No bypass, panic or other programming.
- The panel learned the board only at power-up. Once learned, it reports `BUS FAILURE` whenever the board is silent
  (unplugged, or Join off). Removing it is a step in installer programming: see [docs/INSTALL-JOIN.md](docs/INSTALL-JOIN.md#removing-the-board-later).
- Setting the clock refuses unless the alarm is disarmed, and near midnight.
- After a restart, or 10 seconds without bus traffic, everything is "unknown" until the panel reports it again.
- A triggered alarm clears when the panel reports "disarmed". How fire alarms behave here isn't known.
- Duress and holdup alarms are **deliberately not shown**, so a screen can't give them away. That also means this can't
  be used to detect them.

## Troubleshooting

| Problem | Try |
|---|---|
| Keypad shows `BUS FAILURE UNIT nn` for another unit | **Unplug A and B.** Check the three module resistors are off and the 10 k is fitted |
| Keypad shows `BUS FAILURE` for the board's own unit | The board is silent: check it's powered and Join is on |
| Bus participation stays at `asking to join` or `no answer from the panel` | Power the panel down and up with the board asking to join |
| Bus edge rate is 0 | Check A, B and GND, and that the module's receiver output goes to D2 |
| Plenty of edges, but Alarm bus stays off | A and B may be swapped. `analyze.py` reports the polarity it finds |
| A command says `no answer from the panel` | Check Bus participation says joined; the panel decides, as it would at a keypad |
| Weak or lost Wi-Fi | Move the board out of the metal can, or use an external antenna ([how](docs/INSTALL-LISTEN.md#antenna)) |
| Dropped edges climbs | Recording over weak Wi-Fi. The on-board decoder is served first, so Home Assistant is usually fine |

## Security and privacy
- **The board can disarm your alarm** for anyone who can use your Home Assistant with a valid code. Protect Home
  Assistant accordingly.
- Codes typed into Home Assistant for disarming or the clock are used once, wiped and never stored or logged.
- **The bus carries user codes in clear text.** Recordings contain them. `captures/` is ignored by Git. Never post an
  `.sbcap` file publicly.
- The recording port is protected by a token, but **isn't encrypted**. Keep the board on a trusted network and don't
  forward its ports.
- The Home Assistant connection is encrypted, and updates need a password.
- Anyone who can see your Home Assistant dashboard can see whether the alarm is armed.

## Roadmap
- [x] Work out the bus framing, checksum, polling and joining
- [x] Decode zones, arming, delays, bypass, chime and display
- [x] Join the bus as an automation module
- [x] Arm stay, arm away and disarm as a Home Assistant alarm panel
- [x] Set the panel clock from internet time
- [ ] Reports from other panels, including ones with no other automation device
- [ ] Real alarm and trouble recordings

## Contributing
Reports from other panels are the most useful thing right now. See [CONTRIBUTING.md](CONTRIBUTING.md), especially the
part about **not posting raw recordings**.

## Credits and license
- [concord232](https://github.com/JasonCarter80/concord232) (Apache-2.0): RS-232 message layouts, display words and
  event names. See [NOTICE](NOTICE).
- [concord4-rs](https://github.com/JoeyEamigh/concord4-rs) (MIT): cross-check of the RS-232 layouts and event codes.
- [ESPHome](https://esphome.io) and [Home Assistant](https://www.home-assistant.io).

Licensed under the [Apache License 2.0](LICENSE), with no warranty.

Not affiliated with or endorsed by the makers of Concord, SuperBus, Alula or any other product named here. Those names
belong to their owners and are used only to say what this works with.
