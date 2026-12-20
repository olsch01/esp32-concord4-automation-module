# Install, stage 2: join the bus

Read this whole page before installing `bridge-join.yaml`. Do [stage 1](INSTALL-LISTEN.md) first: its wiring, resistor
removal and desk test. **For this stage two wires move and one resistor is added.** Everything else stays, including the
three resistors already removed from the module.

| Module pin | Stage 1 (listen only) | Stage 2 (joined) |
|---|---|---|
| **EN** | XIAO GND | **XIAO D1 (GPIO1), and a 10k resistor from EN to GND** |
| **RXD** | XIAO 3V3 | **XIAO D0 (GPIO0)** |
| TXD | XIAO D2 (GPIO2) | No change |
| VCC | XIAO 3V3 | No change |
| GND (VCC side) | XIAO GND | No change |
| A, B, GND (bus side) | Panel BUS A, BUS B, GND | No change |

```text
   XIAO ESP32-C6                     RS-485 module               Concord 4 panel
  +---------------+                +-----------------+          +---------------+
  |           3V3 |----------------| VCC           A |----------| BUS A         |
  |           GND |--+-------------| GND           B |----------| BUS B         |
  |               |  |             |             GND |----------| GND           |
  |               | [10k]          |                 |          |               |
  |               |  |             |                 |     X----| +12V (unused) |
  |    D1 (GPIO1) |--+------------>| EN              |  NEW     +---------------+
  |    D0 (GPIO0) |--------------->| RXD (DI)        |  NEW
  |    D2 (GPIO2) |<---------------| TXD (RO)        |
  |           USB |<-- USB power   +-----------------+
  +---------------+
```

**The 10k resistor isn't optional.** It holds the transmitter off while the board restarts or is being updated. Without
it, EN floats and the module could block the bus. Fit it at the module, EN to GND. Anything from 4.7k to 10k works.

Never use D6 (GPIO16), which prints boot text, or D3, D8, D9 and D10, which are pulled up at reset.

## Step 1 (optional): timing check, still listening only
Nothing to rewire. `bridge-dryrun.yaml` silently imitates the automation unit already on your bus (set `shadow_unit` to its number). The transmit code isn't in this
build, and the transmitter is still wired off.

Pass, over at least an hour including some recording and Home Assistant use:
- "Bus participation" says `dry run as unit N`.
- Log line each minute: direct replies at about 1000 us, none above 2200, and late replies at 0 or very close to it.

If this fails, fix the timing first. Don't go on to step 2.

## Step 2: rewire and check on the desk
1. Unplug A and B from the panel, then bus GND, then USB.
2. Move EN and RXD, and add the resistor, as above.
3. Unpowered, measure: EN to GND is about the resistor's value, **not 0 and not open**. EN to 3V3 and RXD to 3V3 are not 0.
4. Plug in USB. EN to GND must read under 0.3 V. Keep measuring while you press RESET a few times and unplug and replug
   USB. **If it ever rises above 0.5 V, stop.**
5. Install `bridge-join.yaml` over Wi-Fi and repeat step 4. Then turn on "Join the bus": the status stays `listening`
   and EN stays at 0 V, because the board won't speak until it has heard 5 s of a healthy bus. Turn it off.

## Step 3: join, on the panel
Before starting: alarm disarmed and **on test** with the monitoring company, someone at a keypad, and the installer code
to hand. On our panel a new device was only learned when the panel powered up with the board already asking to join
(see PROTOCOL.md), so be ready to power-cycle the panel. The panel may remember our board after it joins; see "Afterwards".

1. "Join the bus" off. Connect GND, then A and B. Wait 5 minutes: no `BUS FAILURE`, and every keypad works.
2. Start a recording. It shows everything except our own replies, because the receiver is off while we talk.
3. Turn on "Join the bus". Expect `listening`, then `asking to join`, then `joined as unit N` within about 10 s, then
   `status received`, with the Unknown tiles filled in.
4. Check the keypads and any other bus devices, and arm and disarm from any other automation device or app you have.
5. Leave it joined for 30 minutes and watch for `BUS FAILURE`, missed polls by other units, and late replies.

| Result | Meaning |
|---|---|
| `joined as unit N`, other devices still work | The panel accepts the board. Continue to a multi-day run |
| `no answer from the panel` | Not accepted while running. Power the panel down and up (AC and battery) with Join on |
| `stopped: ...` | One of our own safety checks tripped. Nothing more is sent until Join is turned off and on |
| `BUS FAILURE` for another unit, or keypads misbehave | **Turn off Join. If it doesn't clear in a minute, unplug A and B** |

## Removing the board later
Turning Join off makes our unit go silent, so the panel will probably show `BUS FAILURE UNIT N` for **our** number. That
is expected; turning Join back on should clear it.

To remove our unit for good (installation manual, printed pages 32 and 71), with Join off or the board unplugged:
1. Enter programming: `8`, installer code, `0`, `0`.
2. Go to ACCESSORY MODULES, then BUS DEVICES, and press `#`. Each unit shows as `UNIT - ID n-xxxxxxxx`.
3. Press `A` or `B` until **our** unit number shows, check it twice, and press `D`. It changes to None.
4. Exit programming.

**Don't delete the other units**: those are the real devices. Before the test, step through the list and write down every unit
and ID. **Never use "Clear memory"**: it erases all the programming.

The manual describes learning devices at power-up, by a bus scan, or after clearing memory. It doesn't describe adding a
device to a running panel, and on our panel that held: a new device was learned only at power-up. It gives no limit on automation modules; ours accepted the
board beside an existing one.

## Built-in limits
- Join keeps its last setting across restarts (on by default), because the panel reports `BUS FAILURE UNIT N` for the board
  whenever it is silent. It needs 5 s and 100 good messages before speaking, except at the first roll call after a panel power-up.
- It answers only messages that arrive intact, are addressed to it, and are no more than about 2 ms old (direct) or
  10 ms old (open calls). It gives way if anyone else is talking.
- It stops if another device uses its number, if the panel keeps dropping it, or at more than 40 replies a second.
- After 40 unanswered requests to join (about a minute) it gives up.
- The transmitter is on only while a reply is going out: 3 to 6 ms, with a time limit. Nothing else can run on the chip
  in that time.
- Key presses: only arm stay (`2`), arm away (`3`) and disarm (`1`, then the four code digits once the panel has
  acknowledged the `1`). Arming only from disarmed, disarming only when armed, arming or in alarm. A key message is never
  repeated: with no "got it" within 2 s it reports "no answer from the panel". The code is typed each time, wiped as soon
  as it's sent, and never logged.

## Check: control (the alarm on test)
1. Arm stay from the Home Assistant alarm card. The keypads should show arming; "Last alarm command" says accepted.
2. Disarm from the card with your code.
3. Arm away, leave the house's exit delay running, and disarm with the code before it ends.
4. Try a wrong code: the panel should refuse it as it would at a keypad.
5. Try arming with a door open: the panel decides, as it would at a keypad.

## Check: setting the panel clock
Alarm disarmed, someone at a keypad. The panel sends menu text only to the device in use, so the keypads
may not show the menu; watch for the date and time line.
1. Type the master code in **Panel clock code**, then press **Set panel clock** within 2 minutes.
2. Last alarm command: "reading the panel's clock", then either "Panel clock is right ... nothing changed" or
   "Panel clock is N minutes fast/slow: setting it". It waits for the end of the minute (up to a minute), then
   "entering the new time"; about 12 s later "Panel clock set: it was ..., now reads HH:MM".
3. Check a keypad shows the right time and the normal display (not a programming menu).
4. Press Set panel clock again with the code: it should now say the clock is right and change nothing.
5. Type a wrong master code: "the panel didn't go into program mode", nothing changed, keypads normal.
If anything stops partway, a keypad may show the programming menu: press `*`, then `A` until EXIT PROGRAMMING, then `#`.
