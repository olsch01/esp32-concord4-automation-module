"""Runs the board's responder on this computer, against a made-up panel and (if present) real recordings."""
import glob
import os
import shutil
import subprocess
import tempfile
import unittest

from test_superbus import ROOT, concord, sb, um

OFF, LISTENING, ANNOUNCING, JOINED, REFUSED, FAULT = range(6)
K_IDLE, K_BUSY, K_DONE, K_FAILED = range(4)
SERIAL = b"\x12\x34\x56"
msg = um.message


@unittest.skipUnless(shutil.which("clang++"), "needs clang++")
class Responder(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.TemporaryDirectory()
        cls.exe = os.path.join(cls.dir.name, "unit")
        subprocess.check_call(["clang++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-fsanitize=undefined",
                               "-fsanitize-trap=undefined", "-o", cls.exe, os.path.join(ROOT, "tests/unit_host.cpp"),
                               os.path.join(ROOT, "firmware/components/superbus_unit/bus_unit.cpp")])

    @classmethod
    def tearDownClass(cls):
        cls.dir.cleanup()

    def setUp(self):
        self.open()

    def open(self, shadow=-1, start=0):
        self.close()
        self.p = subprocess.Popen([self.exe, SERIAL.hex(), str(shadow)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  text=True)
        self.now = start
        self.state, self.unit, self.synced, self.fault = OFF, -1, 0, ""

    def close(self):
        if getattr(self, "p", None):
            self.p.stdin.close()
            self.p.wait(10)
            self.p.stdout.close()
            self.p = None

    tearDown = close

    def tell(self, line):
        self.p.stdin.write(line + "\n")

    def say(self, data, sent=True, pause=25000):
        """The panel (or another unit) says this; returns our reply."""
        self.now += pause
        self.tell("t %d" % self.now)
        self.tell("m %d %s %d" % (self.now, data.hex(), sent))
        self.p.stdin.flush()
        f = self.p.stdout.readline().rstrip("\n").split(" ", 7)
        self.delay, self.latest = int(f[1]), int(f[2])
        self.state, self.unit, self.synced, self.keys, self.fault = int(f[3]), int(f[4]), int(f[5]), int(f[6]), f[7]
        return None if f[0] == "-" else bytes.fromhex(f[0])

    def call(self, command, **kw):
        return self.say(msg(0xFF, command), **kw)

    def enable(self, on=True):
        self.tell("e %d %d" % (self.now, on))

    def listen(self):
        self.enable()
        for _ in range(250):
            self.assertIsNone(self.call(0x25))
        self.assertEqual(self.state, ANNOUNCING)

    def join(self, unit=5):
        self.listen()
        self.call(0x27)
        self.assertEqual(self.call(0x26), msg(0xFA, 0x8F, SERIAL + b"\x00"))
        self.assertIsNone(self.say(msg(0xFA, 0x04, SERIAL)))
        self.assertEqual(self.say(msg(0xFF, 0x29, SERIAL + bytes([unit]))), msg(unit, 0x80))
        self.assertEqual((self.state, self.unit), (JOINED, unit))

    def ready(self, unit=5):
        self.join(unit)
        self.assertEqual(self.say(msg(unit, 0x02, b"\xff")), msg(unit, 0x82, b"\xff\x00\x40\x00\x00"))

    def test_silent_until_switched_on(self):
        for _ in range(300):
            self.assertIsNone(self.call(0x26))
        self.assertEqual(self.state, OFF)

    def test_joins_then_asks_for_status_and_zones(self):
        self.ready()
        self.assertEqual(self.say(msg(5, 0x15, b"\xff")), msg(5, 0x82, b"\x09\x00\x01\x20"))
        self.assertLessEqual(self.delay, 1200)
        self.assertEqual(self.say(msg(5, 0x15, b"\xff")), msg(5, 0x82, b"\x09\x00\x01\x20"))  # no "got it": again
        self.assertIsNone(self.say(msg(5, 0x04, b"\x09")))
        self.assertEqual(self.say(msg(5, 0x15, b"\xff")), msg(5, 0x82, b"\x09\x00\x02\x02\x03"))
        self.assertIsNone(self.say(msg(5, 0x04, b"\x09")))
        self.assertEqual(self.say(msg(5, 0x15, b"\xff")), msg(5, 0x81))
        self.assertEqual(self.say(msg(5, 0x30, b"\x09\x09\x03\x01\x00\x01\x00\x01\x00\x00\x6e")), msg(5, 0x80))
        self.assertEqual(self.synced, 0)
        self.assertEqual(self.say(msg(5, 0x30, b"\x09\x01\x08")), msg(5, 0x80))
        self.assertEqual(self.synced, 1)
        self.assertEqual(self.say(msg(5, 0x15, b"\xff")), msg(5, 0x81))
        self.assertEqual(self.say(msg(5, 0x30, b"\x09\x01\x20")), msg(5, 0x80))  # "start over"
        self.assertEqual(self.say(msg(5, 0x15, b"\xff")), msg(5, 0x82, b"\x09\x00\x01\x20"))

    def test_gives_up_asking(self):
        self.ready()
        replies = [self.say(msg(5, 0x15, b"\xff")) for _ in range(20)]
        self.assertEqual(sum(r != msg(5, 0x81) for r in replies), 5)

    def test_one_roll_call_answer_per_round(self):
        self.join()
        here = msg(5, 0x82, SERIAL)
        self.call(0x27)
        self.assertEqual(self.call(0x26), here)
        self.assertTrue(1100 <= self.delay < self.latest <= 10000)
        self.assertEqual(self.call(0x26), here)  # not acknowledged yet
        self.say(msg(5, 0x04, SERIAL))
        self.assertIsNone(self.call(0x26))
        self.call(0x27)
        self.assertEqual(self.call(0x26), here)

    def test_open_call_replies_are_spread_out(self):
        self.join()
        self.call(0x27)
        delays = set()
        for _ in range(40):
            self.assertIsNotNone(self.call(0x26, sent=False))
            delays.add(self.delay // 1000)
        self.assertGreaterEqual(len(delays), 6)

    def test_heartbeat_every_two_seconds(self):
        self.ready()
        beats = sum(self.call(0x25) is not None for _ in range(160))  # 4 s
        self.assertIn(beats, (2, 3))

    def test_never_answers_for_others(self):
        self.ready()
        for other in [u for u in range(16) if u != 5] + [0xFA]:
            for body in (b"\x15\xff", b"\x02\xff", b"\x03", b"\x30\x09\x01\x08"):
                self.assertIsNone(self.say(msg(other, body[0], body[1:])))
        for c in range(0x80):
            if c not in (0x25, 0x26):
                self.assertIsNone(self.call(c))

    def test_unknown_commands_get_silence(self):
        self.ready()
        for c in (0x24, 0x41, 0x4B, 0x54, 0x5B, 0x5D):
            self.assertIsNone(self.say(msg(5, c, b"\x11\x04")))

    def test_damaged_or_run_on_messages_get_silence(self):
        self.ready()
        poll = msg(5, 0x15, b"\xff")
        for i in range(len(poll)):
            for bit in range(8):
                hurt = bytearray(poll)
                hurt[i] ^= 1 << bit
                self.assertIsNone(self.say(bytes(hurt)))
        self.assertIsNone(self.say(b"\x00" + poll))  # no pause before it
        self.assertIsNotNone(self.say(poll))

    def test_refused_after_a_minute_and_then_silent(self):
        self.listen()
        said = 0
        for _ in range(60):
            self.call(0x27)
            said += self.call(0x26) is not None
            self.assertIsNone(self.call(0x26))
        self.assertEqual((said, self.state), (40, REFUSED))

    def test_panel_power_up_joins_first_roll_call(self):
        self.enable()
        for _ in range(20):
            self.assertIsNone(self.call(0x25))
        self.assertEqual(self.state, LISTENING)
        self.assertIsNone(self.say(msg(0xFF, 0x1D, bytes(25)), pause=30_000_000))  # panel power-up broadcast
        self.assertIsNone(self.call(0x27, pause=600_000))
        self.assertIsNone(self.call(0x27, pause=9000))
        self.assertEqual(self.call(0x26, pause=9000), msg(0xFA, 0x8F, SERIAL + b"\x00"))
        self.assertEqual(self.say(msg(0xFF, 0x29, SERIAL + b"\x06"), pause=17000), msg(6, 0x80))
        self.assertEqual((self.state, self.unit), (JOINED, 6))

    def test_no_quick_start_without_a_silence(self):
        self.enable()
        for _ in range(20):
            self.call(0x25)
        self.call(0x27)
        self.assertIsNone(self.call(0x26))
        self.assertEqual(self.state, LISTENING)

    def test_panel_restart_means_join_again(self):
        self.ready()
        self.assertIsNone(self.call(0x26, pause=3_000_000))
        self.assertEqual((self.state, self.unit), (LISTENING, -1))

    def test_dropped_by_the_panel(self):
        self.ready()
        for _ in range(210):
            self.call(0x2B)
        self.assertNotEqual(self.state, JOINED)

    def test_number_given_to_someone_else(self):
        self.ready()
        self.assertIsNone(self.say(msg(0xFF, 0x29, b"\x01\x02\x03\x05")))
        self.assertEqual(self.state, LISTENING)

    def test_second_device_on_our_number_stops_us(self):
        self.ready()
        self.say(msg(5, 0x81))
        self.say(msg(5, 0x81))
        self.assertEqual(self.state, FAULT)
        self.assertIsNone(self.say(msg(5, 0x15, b"\xff")))

    def test_runaway_stops_us(self):
        self.ready()
        for _ in range(45):
            self.say(msg(5, 0x15, b"\xff"), pause=8000)
        self.assertEqual((self.state, self.fault), (FAULT, "too many replies"))

    def test_clock_wrap(self):
        self.open(start=2**32 - 8_000_000)
        self.ready()
        for _ in range(400):
            self.say(msg(5, 0x15, b"\xff"), pause=100000)
        self.assertEqual(self.state, JOINED)

    def test_bytes_stamped_out_of_order_are_not_a_silence(self):
        # The board stamps a batch of bytes back from the time it read them. After a stall, a second
        # batch can be stamped a little before the end of the first: that is not a 2 s silence.
        self.ready()
        self.say(msg(5, 0x15, b"\xff"))
        self.say(msg(5, 0x15, b"\xff"), pause=-10000)
        self.assertEqual((self.state, self.unit), (JOINED, 5))
        for _ in range(10):
            self.say(msg(5, 0x15, b"\xff"))
        self.assertEqual((self.state, self.unit), (JOINED, 5))

    def press(self, keys, then=b""):
        self.tell("k %d %s %s" % (self.now, keys.hex(), then.hex() or "-"))
        self.p.stdin.flush()
        return self.p.stdout.readline().strip() == "1"

    def synced_unit(self):
        self.ready()
        for r in (b"\x09\x00\x01\x20", b"\x09\x00\x02\x02\x03"):
            self.assertEqual(self.say(msg(5, 0x15, b"\xff")), msg(5, 0x82, r))
            self.say(msg(5, 0x04, b"\x09"))
        self.say(msg(5, 0x30, b"\x09\x01\x08"))
        self.assertEqual(self.synced, 1)

    def poll(self):
        return self.say(msg(5, 0x15, b"\xff"))

    def test_arm_stay_and_away(self):
        self.synced_unit()
        for key in (2, 3):
            self.assertTrue(self.press(bytes([key])))
            self.assertFalse(self.press(b"\x02"))  # one at a time
            self.assertEqual(self.poll(), msg(5, 0x82, bytes([9, 0, 4, 0x40, 1, 0, key])))
            self.assertEqual(self.poll(), msg(5, 0x81))  # waiting for "got it"
            self.assertIsNone(self.say(msg(5, 0x04, b"\x09"), pause=140000))
            self.assertEqual(self.keys, K_DONE)
            self.assertEqual(self.poll(), msg(5, 0x81))

    def test_disarm_sends_code_after_the_1_is_acknowledged(self):
        self.synced_unit()
        self.assertTrue(self.press(b"\x01", bytes([1, 2, 3, 4])))
        self.assertEqual(self.poll(), msg(5, 0x82, bytes([9, 0, 4, 0x40, 1, 0, 1])))
        self.assertEqual(self.poll(), msg(5, 0x81))
        self.say(msg(5, 0x04, b"\x09"))
        self.assertEqual(self.keys, K_BUSY)
        self.assertEqual(self.poll(), msg(5, 0x82, bytes([9, 0, 7, 0x40, 1, 0, 1, 2, 3, 4])))
        self.say(msg(5, 0x04, b"\x09"))
        self.assertEqual(self.keys, K_DONE)
        for _ in range(5):
            self.assertEqual(self.poll(), msg(5, 0x81))

    def test_no_answer_is_not_repeated(self):
        self.synced_unit()
        self.assertTrue(self.press(b"\x01", bytes([1, 2, 3, 4])))
        self.assertIsNotNone(self.poll())
        replies = [self.say(msg(5, 0x15, b"\xff"), pause=600000) for _ in range(5)]  # 3 s and no "got it"
        self.assertEqual(self.keys, K_FAILED)
        self.assertTrue(all(r == msg(5, 0x81) for r in replies))
        self.assertTrue(self.press(b"\x02"))  # free again afterwards

    def test_only_the_three_commands(self):
        self.synced_unit()
        bad = [(b"\x01", b""), (b"\x01", b"\x01\x02\x03"), (b"\x01", b"\x01\x02\x03\x0a"), (b"\x02", b"\x01"),
               (b"\x04", b""), (b"\x0a", b""), (b"\x0b", b""), (b"\x2c", b""), (b"\x02\x02", b""), (b"\x00", b""),
               (b"\x01", b"\x01\x02\x03\x04\x05")]
        for keys, then in bad:
            self.assertFalse(self.press(keys, then), (keys, then))

    def test_no_keys_unless_joined(self):
        self.assertFalse(self.press(b"\x02"))
        self.join()
        self.assertFalse(self.press(b"\x02"))  # capabilities not asked yet

    def test_rejoin_drops_pending_keys(self):
        self.synced_unit()
        self.assertTrue(self.press(b"\x01", bytes([1, 2, 3, 4])))
        self.assertIsNone(self.call(0x26, pause=3_000_000))
        self.assertEqual(self.keys, K_FAILED)

    # ---- panel clock: 9, code, (hold for program mode), #, HHMM #, B, MMDDYY #, *, A, A, #
    def set_clock(self, code="1234", hhmm="1435", date="121826"):
        self.tell("c %d %s %s %s" % (self.now, code, hhmm, date))
        self.p.stdin.flush()
        return self.p.stdout.readline().strip() == "1"

    def holding(self):
        self.tell("q")
        self.p.stdin.flush()
        return self.p.stdout.readline().strip() == "1"

    def next_keys(self, limit=20):
        """Poll until a key message comes out; acknowledge it and return its keys."""
        for _ in range(limit):
            r = self.say(msg(5, 0x15, b"\xff"), pause=600000)
            if r is not None and r[2:5] == b"\x82\x09\x00":
                self.say(msg(5, 0x04, b"\x09"))
                return r[9:-1]
        return None

    def test_set_clock_sequence(self):
        self.synced_unit()
        self.assertTrue(self.set_clock())
        self.assertEqual(self.next_keys(), b"\x09")
        self.assertEqual(self.next_keys(), bytes([1, 2, 3, 4]))
        self.assertTrue(self.holding())
        for _ in range(3):  # nothing more until the caller has seen program mode
            self.assertEqual(self.poll(), msg(5, 0x81))
        self.tell("r %d" % self.now)
        got = []
        while True:
            k = self.next_keys()
            if k is None:
                break
            got.append(k)
        self.assertEqual(got, [b"\x0b", bytes([1, 4, 3, 5, 0x0B]), b"\x30", bytes([1, 2, 1, 8, 2, 6, 0x0B]),
                               b"\x0a", b"\x2c", b"\x2c", b"\x0b"])
        self.assertEqual(self.keys, K_DONE)

    def test_set_clock_stages_are_a_second_apart(self):
        self.synced_unit()
        self.assertTrue(self.set_clock())
        self.next_keys()
        self.assertEqual(self.say(msg(5, 0x15, b"\xff"), pause=300000), msg(5, 0x81))  # 0.3 s later: too soon

    def test_set_clock_stops_without_program_mode(self):
        self.synced_unit()
        self.assertTrue(self.set_clock())
        self.next_keys()
        self.next_keys()
        for _ in range(10):
            self.assertEqual(self.poll(), msg(5, 0x81))
            self.say(msg(0xFF, 0x25), pause=600000)
        self.assertEqual(self.keys, K_FAILED)
        self.tell("r %d" % self.now)  # too late: nothing more is sent
        for _ in range(5):
            self.assertEqual(self.say(msg(5, 0x15, b"\xff"), pause=600000)[2], 0x81)

    def test_set_clock_checks_digits(self):
        self.synced_unit()
        self.assertFalse(self.set_clock(hhmm="2460"))
        self.assertFalse(self.set_clock(date="131826"))
        self.assertFalse(self.set_clock(date="120026"))
        self.assertFalse(self.set_clock(code="12:4"))

    def test_refresh_asks_for_status_again(self):
        self.synced_unit()
        self.tell("f")
        self.assertEqual(self.poll(), msg(5, 0x82, b"\x09\x00\x01\x20"))

    def test_never_presses_keys(self):
        """Without a request, no key is ever pressed."""
        self.ready()
        for _ in range(3000):
            for r in (self.call(0x25), self.say(msg(5, 0x15, b"\xff")), self.say(msg(5, 0x30, b"\x09\x01\x20"))):
                if r and r[2] == 0x82:
                    self.assertIn(r[3:-1], (b"\x09\x01", b"\x09\x00\x01\x20", b"\x09\x00\x02\x02\x03"))

    def test_same_answers_as_the_real_automation_unit(self):
        files = [f for n in ("live-session", "after-install-long") for f in glob.glob(ROOT + "/captures/*%s*.sbcap" % n)]
        if not files:
            self.skipTest("no recordings here")
        for f in files:
            msgs, _ = sb.parse_messages(sb.decode(sb.deglitch(sb.load_capture(f).edges), 19200, "9N1"))
            self.open(shadow=4)
            self.enable()
            base, same, real_data, wrong, silent = msgs[0].t, 0, 0, [], 0
            for m, nxt in zip(msgs, msgs[1:]):
                end = int((m.t - base + 1) * 1e6) + len(m.data) * 599
                self.now = end
                r = self.say(m.data, sent=True, pause=0)
                if m.parity == "odd" or m.data[0] != 4 or self.state != JOINED:
                    continue
                real = nxt.data if nxt.parity == "odd" and nxt.data[0] == 4 else None
                if real is None:
                    silent += r is not None  # it missed one, or its reply was damaged
                elif r == real:
                    same += 1
                elif m.data[2] == 0x15 and real[2] == 0x82:
                    real_data += 1  # it had a request of its own to send
                elif m.data[2] == 0x03:
                    pass  # serial numbers differ
                else:
                    wrong.append((m.data[2], real[2]))
            self.assertGreater(same, 300)
            self.assertEqual(wrong, [])
            self.assertLess(silent, 5)


if __name__ == "__main__":
    unittest.main()
