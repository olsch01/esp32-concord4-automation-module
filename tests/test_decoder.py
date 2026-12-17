"""Runs the board's C++ decoder on this computer, on made-up messages and (if present) real recordings."""
import glob
import os
import shutil
import struct
import subprocess
import tempfile
import unittest

from test_superbus import HZ, ROOT, SuperBus, concord, sb

SRC = os.path.join(ROOT, "firmware/components/concord_superbus")


@unittest.skipUnless(shutil.which("clang++"), "needs clang++")
class BoardDecoder(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.TemporaryDirectory()
        cls.exe = os.path.join(cls.dir.name, "decoder")
        subprocess.check_call(["clang++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-fsanitize=undefined",
                               "-fsanitize-trap=undefined",
                               "-o", cls.exe, os.path.join(ROOT, "tests/decoder_host.cpp"), SRC + "/superbus_decoder.cpp"])

    @classmethod
    def tearDownClass(cls):
        cls.dir.cleanup()

    def run_words(self, mode, hz, words):
        r = subprocess.run([self.exe, mode], input=struct.pack("<I%dI" % len(words), hz, *words),
                           capture_output=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stderr.decode()[-2000:])
        return r.stdout.decode().splitlines()

    def run_messages(self, mode, messages, offset=0):
        edges = SuperBus().line(messages)[1:]
        return self.run_words(mode, HZ, [(int(t * HZ + offset) & 0xFFFFFFFE) | v for t, v in edges])

    def auto(self, *payload):
        return SuperBus().message(4, 0x30, 9, len(payload), *payload), 0

    def events(self, *payloads):
        return self.run_messages("events", [self.auto(*p) for p in payloads])

    def test_messages_survive_the_clock_wrapping(self):
        want = [(SuperBus().message(4, 0x15, i), i & 1) for i in range(200)]
        got = self.run_messages("messages", want, offset=2**32 - HZ // 10)
        self.assertEqual(got, ["pr"[o] + d.hex() for d, o in want])

    def test_damaged_message_is_dropped(self):
        good, hurt = SuperBus().message(1, 0x10, 0x20), bytearray(SuperBus().message(2, 0x30, 0x40))
        hurt[3] ^= 0x10
        self.assertEqual(self.run_messages("messages", [(bytes(hurt), 0), (good, 0)]), ["p" + good.hex()])

    def test_words_match_python(self):
        for t in range(256):
            body = [0xFF, 0x24, 0xFF, 0, 1, 0x4B, 0x11, 0x11, t, 0x12]
            got = self.run_messages("events", [(SuperBus().message(*body), 0)])
            want = concord.text(bytes([0x11, t, 0x12]))
            squash = lambda s: "".join(c for c in s if c not in " |\n")
            if t not in (0xFD, 0xFE) and t in concord.WORDS:  # backspace; blink marker
                self.assertEqual(squash(got[0][len("display "):]), squash(want), hex(t))

    # Arming and delays follow a real recording; alarms are still from the RS-232 documentation.
    def test_arming_with_exit_and_entry_delay(self):
        arm = lambda level: (0x22, 1, 1, 0, 0, 5, level)
        self.assertEqual(
            self.events(arm(1), (0x22, 3, 1, 0, 0x40, 0, 60), arm(3), (0x22, 3, 1, 0, 0xC0, 0, 0),
                        (0x22, 3, 1, 0, 0x50, 0, 240), (0x22, 3, 1, 0, 0x00, 0, 30), arm(1), arm(2)),
            ["arm disarmed", "arm arming", "arm armed_away", "arm pending", "arm disarmed"])

    def test_arming_without_exit_delay_shows_armed_after_a_moment(self):
        arm = lambda level: self.auto(0x22, 1, 1, 0, 0, 5, level)
        poll = [(SuperBus().message(0xFF, 0x25), 0)]
        self.assertEqual(self.run_messages("events", [arm(1), arm(2)] + poll * 50), ["arm disarmed"])
        self.assertEqual(self.run_messages("events", [arm(1), arm(2)] + poll * 120), ["arm disarmed", "arm armed_home"])

    def test_alarm_until_disarmed(self):
        self.assertEqual(
            self.events((0x22, 1, 1, 0, 0, 5, 3), (0x22, 2, 1, 0, 2, 0, 0, 3, 1, 3, 0, 0), (0x22, 1, 1, 0, 0, 5, 1)),
            ["arm triggered", "event Alarm: police, zone 3", "arm disarmed"])

    def test_event_names_match_python_and_silent_alarms_stay_silent(self):
        import concord_events as ev
        import make_tables
        with open(make_tables.OUT) as f:
            self.assertEqual(f.read(), make_tables.render(), "run tools/make_tables.py")
        for g in range(0, 20):
            for d in range(60):
                got = [x for x in self.events((0x22, 2, 1, 0, 3, 0, 0, 0, g, d, 0, 0))]
                if g in (1, 2, 3) and d in ev.SILENT:
                    self.assertEqual(got, [])
                    continue
                want = ["event " + ev.name(g, d)] if g in (1, 2, 3, 4, 5, 6, 7, 8, 9, 15, 16) else []
                self.assertEqual([x for x in got if x.startswith("event")], want, (g, d))

    def test_other_partitions_are_ignored(self):
        self.assertEqual(self.events((0x22, 1, 2, 0, 0, 5, 3), (0x21, 2, 0, 0, 4, 1)), [])

    def test_codes_and_keys_never_come_out(self):
        key = SuperBus().message(2, 0x82, 0x11, 0, 7), 1
        self.assertEqual(self.run_messages("events", [self.auto(9, 0, 7, 0xFF, 0x13, 0x57), key]), [])

    def test_same_messages_as_python_on_real_recordings(self):
        files = [f for n in ("first-look", "panel-idle", "no-bias") for f in glob.glob(ROOT + "/captures/*%s*.sbcap" % n)]
        if not files:
            self.skipTest("no recordings here")
        for f in files:
            words = []
            for kind, _, payload in sb.read_records(f):
                if kind == sb.REC_PACKET:
                    packet = sb.unpack_packet(payload)
                    words += packet.words
            msgs, _ = sb.parse_messages(sb.decode(sb.deglitch(sb.load_capture(f).edges), 19200, "9N1"))
            same = self.run_words("messages", packet.resolution_hz, words) == [
                ("r" if m.parity == "odd" else "p") + m.data.hex() for m in msgs]
            self.assertTrue(same, os.path.basename(f))  # no diff printed: it could show codes


if __name__ == "__main__":
    unittest.main()
