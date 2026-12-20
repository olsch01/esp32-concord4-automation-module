# Install, stage 1: listen only

The board first goes on the bus with its transmitter wired off, to prove the wiring and the signal on your panel
safely. Stage 2, joining, is in [INSTALL-JOIN.md](INSTALL-JOIN.md).

Read this whole page first. A mistake on A/B can knock your keypads off the bus; the checks below exist because
our first attempt did exactly that.

## Parts
See the [README](../README.md#hardware). The module must be a **3.3 V** part (MAX3485 or SP3485). A 5 V MAX485 board
can put 5 V on an ESP32 pin.

## Connections

| RS-485 module | Connect to | Why |
|---|---|---|
| VCC | XIAO 3V3 | 3.3 V part; don't use 5 V |
| GND (logic side) | XIAO GND | |
| EN (DE and /RE) | XIAO **GND** | Transmitter off, receiver on |
| TXD (RO) | XIAO **D2** (GPIO2) | Bus data into the ESP32 |
| RXD (DI) | XIAO **3V3** | Transmit input held idle, a second safeguard |
| A | Panel BUS A | Only after the desk test |
| B | Panel BUS B | Only after the desk test |
| GND (bus side) | Panel GND | Only after the desk test |

The TXD and RXD labels differ between modules. On ours (`ZY-SP485` / `ZY-MAX485`) **TXD is the receiver's output**.
On a board with separate pins: RO to D2, DE and /RE both to GND, DI to 3V3.

- **Never connect the panel's +12V to the module or the XIAO.**
- Never use D6 (GPIO16) for the module's input, even in a later transmit version: the ESP32-C6 boot ROM prints on it
  at every reset.

## Remove three resistors
The bus is already terminated and biased. Module-mounted resistors load it down. On our board, remove all three in
the row beside EN/B/A/GND:

| Marking | Value | Job | If left on |
|---|---|---|---|
| `121` | 120 ohm, A to B | Termination | Weakens the signal for everything on the bus |
| `472` (two) | 4.7 k, A to VCC and B to GND | Bias | **Our panel showed `BUS FAILURE UNIT 0` and `4`** until these were removed |

Other modules have other layouts. Find the resistors between A, B, VCC and GND, whatever they are labelled.

## Desk test, before the panel
You need a multimeter and one AA battery. Keep A, B and bus GND off the panel. Flash the board first (see the README).

**With the 120 ohm resistor still fitted:**
1. Unpowered, measure A to B: about 120 ohm means the termination resistor is there.
2. Powered, measure DC volts from A to B. Under 0.5 V: the transmitter is off. **1.5 V or more, either way round: it is
   driving the line. Stop and recheck EN.**
3. Touch the battery across A (+) and B (-), then reverse it, a few times. The log's 10 s line should count edges.

**After removing all three resistors, unpowered:**
1. A to B reads far above 120 ohm.
2. A to VCC and B to GND no longer read about 4.7 k.
3. EN to GND still reads about 0 ohm, and RXD to VCC about 0 ohm.

With A and B open, the receiver may show random edges. That's normal.

## Connect to the panel
1. If the alarm is monitored, ask the monitoring company to put it on test.
2. Power the XIAO from a small USB wall charger, or a laptop on battery. A plugged-in laptop can tie the panel's ground
   to mains earth.
3. Stay away from the transformer terminals. Connect **GND first**, then A and B, in parallel with an existing keypad or
   at the panel's bus terminals.
4. Watch the keypads for a few minutes. **If `BUS FAILURE` appears or a keypad stops responding, unplug A and B** and go
   back to the resistor checks. Ours recovered by itself once they were unplugged.
5. Check that the keypads work normally, then take the alarm off test.

A healthy bus shows roughly 1,500 edges per second and a shortest pulse near 52 us (one bit at 19200 baud). An
occasional much shorter pulse is noise and is filtered out.

## Antenna
The config uses the XIAO's onboard antenna. A metal alarm can will block it: mount the board outside, or fit a U.FL
antenna and set the GPIO14 switch in `firmware/sniffer.yaml` to `ALWAYS_ON`.
