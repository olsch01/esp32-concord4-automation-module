# SuperBus 2000 Status Bridge

[![CI](https://github.com/olsch01/superbus-2000-status-bridge/actions/workflows/ci.yml/badge.svg)](https://github.com/olsch01/superbus-2000-status-bridge/actions/workflows/ci.yml)
[![License: Apache 2.0](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)

An ESP32 bridge that listens directly to the RS-485 **SuperBus 2000** inside a **Concord 4** alarm panel and shows
zones, arming state and keypad text in **Home Assistant**.

The usual way to connect a Concord 4 to home automation is the SuperBus 2000 Automation Module and its RS-232 port,
and that module is hard to find. This project reads the bus itself, with a small ESP32 board and an RS-485 module.

> **Status: working, receive only.** It can't arm, disarm or send anything. Full read-write control is the goal; see the
> [roadmap](#roadmap). It has been tested on **one** Concord 4.

> [!IMPORTANT]
> **You currently need an automation-capable device already on the bus for zones and arming state.** The panel only
> sends those messages to such a device. On our panel that is an Alula communicator. Without one, expect only the keypad
> text and bus health. Removing this requirement means joining the bus as a device, which is the next big step.
> [How to check yours](#will-it-work-on-my-panel)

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
| Arm, disarm, bypass, key presses | **Not built yet** |

Everything runs locally: no cloud service or MQTT broker.

## How it works

```mermaid
flowchart LR
  P[Concord 4 panel] <-->|SuperBus, RS-485| K[Keypads, voice,<br/>communicator]
  P -->|A / B / GND| M[3.3 V RS-485 module<br/>transmitter disabled]
  M -->|GPIO2| E[ESP32-C6<br/>ESPHome]
  E -->|ESPHome API, encrypted| H[Home Assistant]
  E -.->|TCP 2485, raw timings| T[Recording tools]
```

1. `edge_sniffer` uses the ESP32's capture hardware to timestamp every change on the line.
2. `concord_superbus` rebuilds the bytes (19200 baud, with a parity bit that shows who is talking), checks each
   message's checksum, and works out the alarm's state.
3. ESPHome publishes it to Home Assistant.

The bus protocol isn't publicly documented as far as we could find, so we worked it out from recordings.
**[docs/PROTOCOL.md](docs/PROTOCOL.md)** has the details, with a confidence level for each claim. The short version:

    unit | length | command | data ... | checksum = (sum of all earlier bytes + 1) & 0xFF

The panel's automation messages turn out to be the documented RS-232 messages inside a small bus wrapper.

## Will it work on my panel?

| Panel | Expectation |
|---|---|
| Concord 4 with an Alula communicator | This is what we tested |
| Concord 4 with another automation-capable bus device | Likely, not tested |
| Concord 4 with only keypads | Keypad text and bus health only |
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
docs/       WIRING.md, PROTOCOL.md
```

## Known limitations
- Receive only: no arming, disarming or bypassing.
- Zones and arming need an automation-capable device on the bus (see the top of this page). If it's removed, they stop.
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
| Display works, zones stay unknown | Open and close the door once. Still nothing: see [Will it work on my panel?](#will-it-work-on-my-panel) |
| Weak or lost Wi-Fi | Move the board out of the metal can, or use an external antenna ([how](docs/WIRING.md#antenna)) |
| Dropped edges climbs | Recording over weak Wi-Fi. The on-board decoder is served first, so Home Assistant is usually fine |

## Security and privacy
- **The bus carries user codes in clear text.** The bridge never sends codes or key presses to Home Assistant, but
  recordings contain them. `captures/` is ignored by Git. Never post an `.sbcap` file publicly.
- The recording port is protected by a token, but **isn't encrypted**. Keep the board on a trusted network and don't
  forward its ports.
- The Home Assistant connection is encrypted, and updates need a password.
- Anyone who can see your Home Assistant dashboard can see whether the alarm is armed.

## Roadmap
- [x] Record the bus and work out the framing, checksum and polling
- [x] Decode zones, arming, delays, bypass, chime and display
- [x] On-board decoder and Home Assistant entities
- [ ] Reports from other panels; real alarm and trouble recordings
- [ ] **Join the bus as a device**, so no other automation device is needed and state can be requested at start-up
- [ ] **Control:** arm, disarm and bypass as a Home Assistant alarm panel

What we know is encouraging: we have recorded how devices join and how an Alula app arms and disarms. The main open
question is whether the panel accepts a second automation device. Transmitting also needs the module's enable pin under
hardware control, so that a crash can't block the bus. Don't try it on a live alarm.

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
