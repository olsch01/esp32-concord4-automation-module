import os
import random
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import concord  # noqa: E402
import superbus as sb  # noqa: E402
import unit_model as um  # noqa: E402

HZ = 80_000_000


def make_frames(count, seed=1):
    """Made-up traffic, NOT the real SuperBus format: random bytes plus a sum8 trailer."""
    rng = random.Random(seed)
    out = []
    for _ in range(count):
        body = bytes(rng.randrange(256) for _ in range(rng.randrange(3, 9)))
        out.append(body + bytes([sum(body) & 0xFF]))
    return out


def synth(frames, baud, fmt, invert=False, gap=0.004, jitter=0.0, start=0.01, seed=2):
    rng = random.Random(seed)
    bit, t, level, edges = 1 / baud, start, 1, []

    def put(value):
        nonlocal t, level
        if value != level:
            edges.append((t + rng.uniform(-jitter, jitter) * bit, value ^ invert))
            level = value
        t += bit

    for frame in frames:
        for pos, byte in enumerate(frame):
            ones = bin(byte).count("1")
            bits = [0] + [(byte >> i) & 1 for i in range(8)]
            if fmt == "8E1":
                bits.append(ones % 2)
            elif fmt == "8O1":
                bits.append(1 - ones % 2)
            elif fmt == "9N1":
                bits.append(int(pos == 0))
            for b in bits + [1]:
                put(b)
        t += gap
    return edges


def to_packets(edges, chunk=100, base=0xFFFF0000):
    for seq, i in enumerate(range(0, len(edges), chunk)):
        part = edges[i:i + chunk]
        words = [((base + int(t * HZ)) & 0xFFFFFFFE) | lvl for t, lvl in part]
        yield part[-1][0], sb.pack_packet(seq, int(part[-1][0] * 1e6) + 500, HZ, 0, words)


class LineDetection(unittest.TestCase):
    def test_every_baud_format_and_polarity(self):
        frames = make_frames(150)
        for baud in (9600, 19200, 38400):
            for fmt in sb.FORMATS:
                for invert in (False, True):
                    with self.subTest(baud=baud, fmt=fmt, invert=invert):
                        edges = sb.deglitch(synth(frames, baud, fmt, invert, jitter=0.05))
                        measured, standard, _ = sb.estimate_baud(edges)
                        self.assertEqual(standard, baud, measured)
                        top = sb.rank_formats(edges, standard)[0]
                        self.assertEqual((top.fmt, top.invert), (fmt, invert))
                        got = sb.split_frames(sb.decode(edges, baud, fmt, invert))
                        self.assertEqual([f.data for f in got], frames)

    def test_nonstandard_baud(self):
        measured, standard, _ = sb.estimate_baud(synth(make_frames(150), 23000, "8N1"))
        self.assertIsNone(standard)
        self.assertAlmostEqual(measured, 23000, delta=100)

    def test_silence_and_noise_give_no_answer(self):
        self.assertIsNone(sb.estimate_baud([]))

    def test_glitches_are_removed(self):
        edges = synth(make_frames(20), 19200, "8N1")
        t = (edges[10][0] + edges[11][0]) / 2
        noisy = sorted(edges + [(t, 1 - edges[10][1]), (t + 1e-6, edges[10][1])])
        self.assertEqual(sb.deglitch(noisy), edges)


class Frames(unittest.TestCase):
    def test_checksum_found(self):
        edges = synth(make_frames(150), 19200, "8N1")
        best = sb.find_checksums(sb.split_frames(sb.decode(edges, 19200)))[0]
        self.assertEqual(best[0], 1.0)
        self.assertIn("sum8 over bytes 0", best[1])

    def test_no_checksum_is_not_invented(self):
        rng = random.Random(9)
        frames = [sb.Frame(0, 0, bytes(rng.randrange(256) for _ in range(6)), (), 0) for _ in range(200)]
        self.assertLess(sb.find_checksums(frames)[0][0], 0.2)

    def test_new_frames_after_mark(self):
        f = [sb.Frame(t, t, d, (None,), 0) for t, d in ((1, b"a"), (2, b"b"), (3, b"a"), (4, b"c"), (30, b"d"))]
        (_, _, new), = sb.frames_new_after(f, [(2.5, "door")])
        self.assertEqual([x.data for x in new], [b"c"])


class CaptureFile(unittest.TestCase):
    def test_counter_wrap_and_long_silence(self):
        edges = synth(make_frames(30), 19200, "8N1")
        later = [(t + 200.0, lvl) for t, lvl in synth(make_frames(30, 5), 19200, "8N1")]
        with tempfile.NamedTemporaryFile(suffix=".sbcap") as tmp:
            tmp.write(sb.FILE_MAGIC)
            for block in (edges, later):
                for t, data in to_packets(block):
                    sb.write_record(tmp, sb.REC_PACKET, 1000 + t, data)
            tmp.flush()
            got = sb.load_capture(tmp.name).edges
        want = edges + later
        self.assertEqual(len(got), len(want))
        for (a, la), (b, lb) in zip(got, want):
            self.assertEqual(la, lb)
            self.assertAlmostEqual(a - got[0][0], b - want[0][0], places=6)

    def test_header_matches_firmware(self):
        self.assertEqual(sb.HEADER.size, 28)
        self.assertEqual(struct.calcsize("<I"), 4)

    def test_capture_then_analyze_against_a_fake_sniffer(self):
        edges = synth(make_frames(150), 19200, "8O1")
        server = socket.create_server(("127.0.0.1", 0))
        seen = []

        def serve():
            conn, _ = server.accept()
            with conn:
                seen.append(conn.makefile("rb").readline().strip().decode())
                stream = b"".join(d for _, d in to_packets(edges))
                for i in range(0, len(stream), 777):  # split packets across reads
                    conn.sendall(stream[i:i + 777])
                time.sleep(3)

        threading.Thread(target=serve, daemon=True).start()
        with tempfile.TemporaryDirectory() as out:
            run = subprocess.run(
                [sys.executable, os.path.join(ROOT, "tools", "capture.py"), "bench test", "--host", "127.0.0.1",
                 "--port", str(server.getsockname()[1]), "--seconds", "1.5", "--out", out],
                env=dict(os.environ, SUPERBUS_STREAM_TOKEN="made-up-test-token"),
                input="front door open\n", capture_output=True, text=True, timeout=30)
            self.assertEqual(run.returncode, 0, run.stderr)
            path = os.path.join(out, os.listdir(out)[0])
            self.assertEqual(os.stat(path).st_mode & 0o777, 0o600)
            report = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "analyze.py"), path],
                                    capture_output=True, text=True, timeout=30)
        server.close()
        self.assertEqual(seen, ["made-up-test-token"])
        self.assertEqual(report.returncode, 0, report.stderr)
        for text in ("nearest standard 19200", "Using 8O1", "front door open", "150 frames"):
            self.assertIn(text, report.stdout)


class SuperBus(unittest.TestCase):
    """Timing and message rules seen on the real panel; the contents here are made up."""

    def line(self, messages):
        bit, t, edges = 1 / 19200.0, 0.01, [(0.0, 1)]
        for data, odd in messages:
            for b in data:
                ninth = (bin(b).count("1") + odd) % 2
                for i, v in enumerate([0] + [b >> k & 1 for k in range(8)] + [ninth, 1]):
                    if v != edges[-1][1]:
                        edges.append((t + i * bit, v))
                t += 11.5 * bit  # half-bit pause between bytes, as on the real bus
            t += 0.002
        return edges

    def message(self, *body):
        head = bytes([body[0], len(body) + 2]) + bytes(body[1:])
        return head + bytes([(sum(head) + 1) & 0xFF])

    def test_half_bit_pauses_do_not_double_the_baud_and_messages_parse(self):
        rng = random.Random(4)
        want = []
        for _ in range(200):
            addr, odd = rng.randrange(8), rng.randrange(2)
            want.append((self.message(addr, *[rng.randrange(256) for _ in range(rng.randrange(1, 8))]), odd))
        edges = self.line(want)
        self.assertEqual(sb.estimate_baud(edges)[1], 19200)
        chars = sb.decode(edges, 19200, "9N1")
        msgs, bad = sb.parse_messages(chars)
        self.assertEqual([(m.data, m.parity == "odd") for m in msgs], [(d, bool(o)) for d, o in want])
        self.assertEqual(bad, [])

    def test_damaged_message_is_rejected_and_the_next_one_survives(self):
        good, hurt = self.message(1, 0x10, 0x20), bytearray(self.message(2, 0x30, 0x40))
        hurt[3] ^= 0x10
        msgs, bad = sb.parse_messages(sb.decode(self.line([(bytes(hurt), 0), (good, 0)]), 19200, "9N1"))
        self.assertEqual([m.data for m in msgs], [good])
        self.assertEqual(len(bad), len(hurt))


class Meaning(unittest.TestCase):
    """Serial numbers, names and codes are made up."""

    def say(self, *body, reply=False, show=False):
        data = bytes([body[0], len(body) + 2]) + bytes(body[1:])
        return concord.describe(data + bytes([(sum(data) + 1) & 0xFF]), reply, show)

    def auto(self, *payload, show=False):
        return self.say(4, 0x30, 9, len(payload), *payload, show=show)

    def test_zone_and_arming(self):
        self.assertEqual(self.auto(0x21, 1, 0, 0, 2, 1), "zone 2, partition 1: tripped")
        self.assertEqual(self.auto(0x21, 1, 0, 0, 2, 0), "zone 2, partition 1: normal")
        self.assertEqual(self.auto(3, 1, 0, 13, 0, 3, 0, 0, 0x82, 0x57),
                         "zone 3, partition 1, group 13, kind 0: KITCHEN DOOR, normal")
        self.assertEqual(self.auto(0x22, 1, 1, 0, 0, 5, 2), "partition 1 arming: stay, by user 5")
        self.assertEqual(self.auto(0x22, 0x0E, 15, 52, 12, 16, 26), "time and date: 2026-12-16 15:52")

    def test_replies(self):
        self.assertEqual(self.say(4, 0x82, 0xFF, 0, 0x40, 0, 0, reply=True), "my capabilities: automation")
        self.assertEqual(self.say(3, 0x82, 0xFF, 0, 0, 0x10, 0, reply=True), "my capabilities: voice")
        self.assertEqual(self.say(4, 0x82, 9, 0, 2, 2, 3, reply=True), "request list: zones")
        self.assertEqual(self.say(2, 0x82, 0x11, 0, 0x0A, reply=True), "key pressed: *")

    def test_codes_are_masked_by_default(self):
        self.assertNotIn("1357", self.auto(9, 0, 7, 0xFF, 0x13, 0x57))
        self.assertIn("1357", self.auto(9, 0, 7, 0xFF, 0x13, 0x57, show=True))
        self.assertEqual(self.say(2, 0x82, 0x11, 0, 7, reply=True), "key pressed: digit")
        self.assertEqual(self.say(4, 0x82, 9, 0, 5, 0x40, 1, 0, 7, 10, reply=True), "press keys on partition 1: digit *")
        import analyze
        hidden = analyze.line("even", bytes([4, 12, 0x30, 9, 6, 9, 0, 7, 0xFF, 0x13, 0x57, 0]), False)
        self.assertNotIn("13 57", hidden)


class UnitModel(unittest.TestCase):
    def test_joins_and_answers(self):
        u = um.Unit(b"\x01\x02\x03", [0x09])
        poll = um.message(4, 0x15, b"\xff")
        self.assertIsNone(u.answer(poll))  # silent until it has a number
        self.assertIsNone(u.answer(um.message(0xFF, 0x29, b"\x09\x09\x09\x04")))  # someone else's
        self.assertEqual(u.answer(um.message(0xFF, 0x29, b"\x01\x02\x03\x04")), um.message(4, 0x80))
        self.assertEqual(u.answer(poll), um.message(4, 0x81))
        self.assertEqual(concord.describe(u.answer(um.message(4, 0x02, b"\xff")), True), "my capabilities: automation")
        self.assertEqual(u.answer(um.message(4, 0x30, b"\x09\x01\x08")), um.message(4, 0x80))
        self.assertIsNone(u.answer(um.message(3, 0x15, b"\xff")))

    def test_events_hide_digits_and_repeats(self):
        import events
        keep = events.Filter()
        key = sb.Message(0, 0, um.key_press(1, 7), "odd")
        self.assertEqual(keep.line(key), "key pressed: digit")
        show = lambda minute: sb.Message(0, 0, um.message(0xFF, 0x24, bytes(
            [0xFF, 0, 1, 0x4B, 0x11, 0x27, 0x15, 0x14, 0x2B, 0, 4, 0x0D, 0, minute, 0x2B, 0x20, 0x1D])), "even")
        self.assertIsNotNone(keep.line(show(1)))
        self.assertIsNone(keep.line(show(2)))  # only the clock moved


if __name__ == "__main__":
    unittest.main()
