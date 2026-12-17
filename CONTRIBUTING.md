# Contributing

Help is welcome, especially test reports from other panels.

## Most useful right now
- **Does it work on yours?** Open an issue with the panel model and version, the devices on the bus (keypads, voice,
  communicator), and which entities get values.
- **A recording of a genuine SuperBus 2000 Automation Module** joining the bus and being used.
- Real alarm, trouble, fire and multi-partition behavior, recorded with the system on test.

## Never post a raw recording publicly
`.sbcap` files can contain your **user codes in clear text**, device serial numbers and zone names. Don't attach them to
issues. Share `tools/events.py` output instead: it masks codes and digits. Read it first and remove names and serials.
To record arming, use a temporary user code and delete it afterwards.

## Ground rules
- **Receive only on `main`.** Transmit work belongs in a separate branch and needs discussion in an issue first.
- Mark protocol claims *Proven*, *Strong* or *Guess*, as in `docs/PROTOCOL.md`. Keep that file and `tools/concord.py` in step.
- `superbus_decoder.*` stays plain C++ with no ESPHome code, so the tests can run it on a computer.
- `superbus_words.h` is generated: run `python3 tools/make_tables.py` after changing the word or event tables.
- The packet layout is defined in both `edge_sniffer.h` and `tools/superbus.py`. Change them together.

Run `python3 -m unittest discover -s tests` (needs `clang++`) before opening a pull request.
