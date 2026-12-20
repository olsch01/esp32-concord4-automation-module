# SuperBus 2000 Status Bridge

[![CI](https://github.com/olsch01/superbus-2000-status-bridge/actions/workflows/ci.yml/badge.svg)](https://github.com/olsch01/superbus-2000-status-bridge/actions/workflows/ci.yml)
[![License: Apache 2.0](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)

An ESP32 bridge that listens directly to the RS-485 **SuperBus 2000** inside a **Concord 4** alarm panel and shows
zones, arming state and keypad text in **Home Assistant**. Version 2 also joins the bus as an automation unit, so Home
Assistant can arm, disarm and set the panel's clock.

The usual way to connect a Concord 4 to home automation is the SuperBus 2000 Automation Module and its RS-232 port,
and that module is hard to find. This project reads the bus itself, with a small ESP32 board and an RS-485 module.

> **Status: working.** Version 1 (`bridge.yaml`) is receive only. Version 2 (`bridge-join.yaml`) joins the bus and can arm
> stay, arm away, disarm, and set the panel clock from internet time. Both have been tested on **one** Concord 4.

> [!IMPORTANT]
> **Version 1 needs an automation-capable device already on the bus for zones and arming state.** The panel only
> sends those messages to such a device. On our panel that is an Alula communicator. Without one, expect only the keypad
> text and bus health. **Version 2 doesn't need one**: once the panel has learned the board (on ours, only at a panel
> power-up), it sends the board zones, arming, delays and time directly. [How to check yours](#will-it-work-on-my-panel)

> [!WARNING]
> This is a hobby project, not a life-safety device. **Don't rely on it for burglary, fire or carbon monoxide alerts.**
> Keep your keypads, sirens and monitoring. Wiring mistakes can take keypads off the bus.

## Contents
[Features](#features) · [How it works](#how-it-works) · [Will it work on my panel?](#will-it-work-on-my-panel) ·
[Hardware](#hardware) · [Wiring](#wiring) · [Install](#install) · [Home Assistant](#home-assistant) ·
[Configuration](#configuration) · [Tools](#recording-and-decoding-tools) · [Limitations](#known-limitations) ·
[Troubleshooting](#troubleshooting) · [Security](#security-and-privacy) · [Roadmap](#roadmap) ·
[Contributing](#contributing) · [Credits](#credits-and-license)

## Features

| Feature | Status |
|---|---|
| Door and window zones | Tested on a real panel |
| Arming state: disarmed, stay, away, exit delay, entry delay | Tested on a real panel |
| Keypad display text | Tested on a real panel |
| Bypassed zones, chime on/off | Tested on a real panel |
| Bus health, and a warning when a bus device stops answering | Tested on a real panel |
| Alarm triggered, zone faults and trouble, about 200 event names | Built from documentation, **not tested against a real event** |
| Smoke and glass break zones | Same zone messages, **not tested by tripping a detector** |
| Partitions 2 to 6, armed night | Built, not tested |
| Raw bus recording over Wi-Fi, with decoding tools | Tested on a real panel |
| Join the bus as an automation unit (version 2) | Tested on a real panel, overnight runs with no missed polls |
| Arm stay, arm away, disarm from a Home Assistant alarm panel (version 2) | Tested on a real panel |
| Set the panel clock from internet time, one button (version 2) | Tested on a real panel |
| Bypass, panic, other key presses | **Not built, on purpose** |

Everything runs locally: no cloud service or MQTT broker.

## How it works

```mermaid
flowchart LR
  P[Concord 4 panel] <-->|SuperBus, RS-485| K[Keypads, voice,<br/>communicator]
  P <-->|A / B / GND| M[3.3 V RS-485 module]
  M <-->|GPIO2 receive<br/>GPIO0, GPIO1 transmit, v2| E[ESP32-C6<br/>ESPHome]
  E -->|ESPHome API, encrypted| H[Home Assistant]
  E -.->|TCP 2485, raw timings| T[Recording tools]
```

1. `edge_sniffer` uses the ESP32's capture hardware to timestamp every change on the line.
2. `concord_superbus` rebuilds the bytes (19200 baud, with a parity bit that shows who is talking), checks each
   message's checksum, and works out the alarm's state.
3. ESPHome publishes it to Home Assistant.
4. Version 2 only: `superbus_unit` answers the panel's polls as an automation unit, about 1 ms after each one, and sends
   key presses when Home Assistant asks. It turns the module's transmitter on only while a reply is going out.

The bus protocol isn't publicly documented as far as we could find, so we worked it out from recordings.
**[docs/PROTOCOL.md](docs/PROTOCOL.md)** has the details, with a confidence level for each claim. The short version:

    unit | length | command | data ... | checksum = (sum of all earlier bytes + 1) & 0xFF

The panel's automation messages turn out to be the documented RS-232 messages inside a small bus wrapper.

## Will it work on my panel?

| Panel | Expectation |
|---|---|
| Concord 4 with an Alula communicator | This is what we tested |
| Concord 4 with another automation-capable bus device | Likely, not tested |
| Concord 4 with only keypads | Version 1: keypad text and bus health only. Version 2: everything, since the board is itself the automation device. Not yet tested on a panel without another one |
| Concord Express, older Concord, Advent | Unknown. Reports welcome |

After wiring it up, record a few minutes while you open and close a door:

```bash
python3 tools/capture.py first-look --seconds 120
python3 tools/events.py captures/*first-look*.sbcap
```

Lines like `zone 3, partition 1: tripped` mean zones will work. If only display text appears, no automation-capable
device is being sent zone data.

## Hardware

| Part | Notes |
|---|---|
| **Seeed Studio XIAO ESP32-C6** | What the config is written for. Other ESP32s need the MCPWM capture hardware, and pin, board and antenna changes; not tested |
| **3.3 V RS-485 module** (MAX3485 or SP3485) | Ours is marked `ZY-SP485` / `ZY-MAX485`. **Not a 5 V MAX485 board.** It must bring out the enable pin (EN, or DE and /RE); "automatic direction" modules can't have the transmitter held off |
| **USB power supply** and USB-C cable | Powers the XIAO. We don't power it from the panel |
| **Hookup wire** | Three wires to the panel: A, B, GND |
| **Soldering iron** | Three small resistors must come off the module |
| **Multimeter and one AA battery** | For the safety checks before touching the panel |

You also need Home Assistant, Python 3 and [ESPHome](https://esphome.io) (developed with 2026.11.1).

## Wiring

**Read [docs/WIRING.md](docs/WIRING.md) before connecting anything to the panel.** It has the full checks.

```text
   XIAO ESP32-C6                RS-485 module                Concord 4 panel
  +--------------+           +------------------+           +----------------+
  |          3V3 |-----+-----| VCC              |           |                |
  |              |     +-----| RXD (DI)       A |-----------| BUS A          |
  |          GND |-----+-----| GND            B |-----------| BUS B          |
  |              |     +-----| EN (DE, /RE) GND |-----------| GND            |
  |   D2 (GPIO2) |<----------| TXD (RO)         |           |                |
  |          USB |<-- USB    +------------------+     X-----| +12V  (unused) |
  +--------------+    power                                 +----------------+
```

| Module pin | Goes to | Purpose |
|---|---|---|
| VCC | XIAO 3V3 | Power |
| GND | XIAO GND | |
| EN (DE and /RE) | XIAO GND | **Keeps the transmitter off** |
| RXD (DI) | XIAO 3V3 | Transmit input held idle, as a second safeguard |
| TXD (RO) | XIAO D2 / GPIO2 | Received data |
| A, B, GND | Panel BUS A, BUS B, GND | In parallel with the existing devices |

This is the version 1 (receive only) wiring. Version 2 moves two wires and adds a resistor:
**[docs/WIRING-V2.md](docs/WIRING-V2.md)**.

Four rules that matter:

1. **Remove the module's 120 ohm (`121`) and both 4.7 k (`472`) resistors first.** With the 4.7 k ones fitted, our panel
   lost two devices and showed `BUS FAILURE`.
2. **Never connect the panel's +12V.**
3. **Do the desk test first**, to prove that the transmitter is off.
4. Connect GND before A and B. If a keypad shows `BUS FAILURE`, unplug A and B.

If the alarm is monitored, have it put on test while you work.

## Install

```bash
git clone https://github.com/olsch01/superbus-2000-status-bridge.git
cd superbus-2000-status-bridge
pip install esphome
cp firmware/secrets.yaml.example firmware/secrets.yaml
```

1. Fill in `firmware/secrets.yaml`. The comments show how to generate each key. Git ignores this file.
2. In `firmware/bridge.yaml`, replace the example zones with yours. If you don't know the numbers, leave them for now,
   then open each door and watch `tools/events.py`.
3. Plug in the XIAO by USB-C, with A and B not connected, and flash it:

   ```bash
   cd firmware
   esphome run bridge.yaml
   ```

   If it isn't detected, hold BOOT while plugging it in. Later updates can go over Wi-Fi.
4. Do the desk test, remove the resistors, and connect the panel as in [docs/WIRING.md](docs/WIRING.md).
5. In Home Assistant, go to **Settings > Devices & services**. Add the discovered device, or add ESPHome with the board's
   address. Enter the `superbus_api_key` from your secrets file.

**Version 2:** after version 1 works, rewire as in [docs/WIRING-V2.md](docs/WIRING-V2.md), do its desk checks, and
install `bridge-join.yaml`. Set your time zone in it. Have the alarm on test while it joins.

**Zones and alarm state start as "unknown".** The board learns each one when the panel next reports it: open and close
each door once, and arm and disarm once.

## Home Assistant

| Entity | Type | Values |
|---|---|---|
| One per zone | binary sensor | on = open or in alarm |
| Alarm state | text sensor | `disarmed`, `arming`, `armed_home`, `armed_away`, `armed_night`, `pending`, `triggered`, `unknown` |
| Keypad display | text sensor | What the keypad shows |
| Last alarm event | text sensor | For example `Bypass: direct bypass, zone 3` |
| Zone problems | text sensor | `none`, or for example `zone 3 bypassed` |
| Chime | binary sensor | on / off |
| Alarm bus | binary sensor | Connected while valid messages arrive |
| Alarm bus device missing | binary sensor | On if a device stops answering the panel |
| Bus edge rate, Shortest pulse, Dropped edges, WiFi signal | sensor | Diagnostics |

Version 2 adds:

| Entity | Type | Does |
|---|---|---|
| Alarm | alarm control panel | Arm home (stay), arm away, disarm. Disarming asks for a code each time |
| Last alarm command | text sensor | What happened to the last command, for example `the panel accepted it` or `no answer from the panel` |
| Join the bus | switch | On by default; off makes the board silent (the panel will then report it missing) |
| Panel clock code, Set panel clock | text (password), button | Type the master code, then press within 2 minutes. If the panel clock is more than a minute off, the board sets it |
| Bus participation, Bus participation problem, Slowest reply, Late replies | sensors | Diagnostics |

`arming` is the exit delay and `pending` is the entry delay. Entity IDs depend on your device name and area, so
check them in Home Assistant before copying these examples.

```yaml
# Dashboard card
type: entities
title: House alarm
entities:
  - sensor.superbus_bridge_alarm_state
  - sensor.superbus_bridge_keypad_display
  - sensor.superbus_bridge_zone_problems
  - binary_sensor.superbus_bridge_front_door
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

`bridge.yaml` includes `sniffer.yaml` (board, Wi-Fi and capture) and adds the decoder:

| `concord_superbus:` option | Default | Meaning |
|---|---|---|
| `partition` | `1` | Partition to follow, 1 to 6 |
| `zones` | none | List of `number`, `name` and any [binary sensor](https://esphome.io/components/binary_sensor/) option, such as `device_class` |
| `alarm_state`, `display`, `last_event`, `zone_problems` | off | Text sensors |
| `chime`, `bus_online`, `unit_problem` | off | Binary sensors |

| `superbus_unit:` option (version 2) | Default | Meaning |
|---|---|---|
| `rx_pin`, `tx_pin`, `enable_pin` | | Receive, transmit and enable GPIOs. Only 0, 1 and 2 are accepted for output on the XIAO |
| `dry_run` | `true` | Works out replies without sending anything; `shadow_unit` names the unit to imitate |
| `join`, `alarm_panel`, `last_command` | off | Join switch, alarm panel and command result |
| `set_clock` | off | `code` (text) and `button`; needs an ESPHome `time` component (found automatically, or set `time_id`) |
| `status`, `problem`, `slowest_reply`, `missed_replies` | off | Diagnostics |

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
unless you pass `--show-codes`.

```text
firmware/   ESPHome configs and the two components
tools/      Recorder, decoder, message meanings, offline model of a bus device
tests/      Run with: python3 -m unittest discover -s tests   (the C++ tests need clang++)
docs/       WIRING.md, WIRING-V2.md, PROTOCOL.md
```

## Known limitations
- Version 1 is receive only. Version 2 can arm stay, arm away, disarm and set the clock, and nothing else: no bypass,
  no panic, no other programming.
- Version 1's zones and arming need an automation-capable device on the bus (see the top of this page). Version 2
  gets them directly.
- A panel learns a new bus device only at power-up, on ours. Once learned, it reports `BUS FAILURE` whenever the board
  is silent (unplugged, or Join off). Removing it is a step in installer programming: see docs/WIRING-V2.md.
- Setting the clock refuses unless the alarm is disarmed, and near midnight.
- After a restart, or 10 seconds without bus traffic, everything is "unknown" until the panel reports it again.
- A triggered alarm clears when the panel reports "disarmed". How fire alarms behave here isn't known.
- Duress and holdup alarms are **deliberately not shown**, so a screen can't give them away. That also means this can't
  be used to detect them.

## Troubleshooting

| Problem | Try |
|---|---|
| Keypad shows `BUS FAILURE UNIT nn` | **Unplug A and B.** Check that all three resistors are off and EN is at GND |
| Bus edge rate is 0 | Check A, B and GND, and that the module's receiver output goes to D2 |
| Plenty of edges, but Alarm bus stays off | A and B may be swapped. `analyze.py` reports the polarity it finds |
| Display works, zones stay unknown | Open and close the door once. Still nothing: see [Will it work on my panel?](#will-it-work-on-my-panel), or use version 2 |
| Weak or lost Wi-Fi | Move the board out of the metal can, or use an external antenna ([how](docs/WIRING.md#antenna)) |
| Dropped edges climbs | Recording over weak Wi-Fi. The on-board decoder is served first, so Home Assistant is usually fine |

## Security and privacy
- **The bus carries user codes in clear text.** The bridge never sends codes or key presses to Home Assistant, but
  recordings contain them. `captures/` is ignored by Git. Never post an `.sbcap` file publicly.
- Codes typed into Home Assistant for disarming or the clock are used once, wiped and never stored or logged.
- **Version 2 can disarm your alarm** for anyone who can use your Home Assistant with a valid code. Protect Home Assistant
  accordingly.
- The recording port is protected by a token, but **isn't encrypted**. Keep the board on a trusted network and don't
  forward its ports.
- The Home Assistant connection is encrypted, and updates need a password.
- Anyone who can see your Home Assistant dashboard can see whether the alarm is armed.

## Roadmap
- [x] Record the bus and work out the framing, checksum and polling
- [x] Decode zones, arming, delays, bypass, chime and display
- [x] On-board decoder and Home Assistant entities
- [x] **Join the bus as a device**, alongside an existing automation unit
- [x] **Control:** arm stay, arm away and disarm as a Home Assistant alarm panel
- [x] Set the panel clock from internet time
- [ ] Reports from other panels; real alarm and trouble recordings
- [ ] Version 2 on a panel with no other automation device (expected to work, not tested)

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
