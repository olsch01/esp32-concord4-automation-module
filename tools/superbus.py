"""SuperBus capture format, signal decoding and frame analysis. Standard library only.

Nothing here assumes a baud rate, parity or message format: the raw bus is undocumented,
so each is measured from the edge timings.
"""
import struct
from collections import Counter, namedtuple

# ---------------------------------------------------------------- device packets
HEADER = struct.Struct("<4sIQIII")  # keep in step with edge_sniffer.h
MAGIC = b"SBE1"
MAX_EDGES = 4096

Packet = namedtuple("Packet", "seq device_us resolution_hz dropped words")


def pack_packet(seq, device_us, resolution_hz, dropped, words):
    return HEADER.pack(MAGIC, seq, device_us, resolution_hz, dropped, len(words)) + struct.pack(
        "<%dI" % len(words), *words)


def unpack_packet(data):
    magic, seq, us, hz, dropped, count = HEADER.unpack_from(data)
    if magic != MAGIC or len(data) != HEADER.size + 4 * count:
        raise ValueError("bad packet")
    return Packet(seq, us, hz, dropped, struct.unpack_from("<%dI" % count, data, HEADER.size))


# ---------------------------------------------------------------- capture files
# File = FILE_MAGIC, then records: type byte, host time (double), length, payload.
FILE_MAGIC = b"SBCAP1\n"
RECORD = struct.Struct("<cdI")
REC_PACKET, REC_MARK = b"P", b"M"


def write_record(f, kind, host_time, payload):
    f.write(RECORD.pack(kind, host_time, len(payload)) + payload)


def read_records(path):
    with open(path, "rb") as f:
        if f.read(len(FILE_MAGIC)) != FILE_MAGIC:
            raise ValueError("%s is not a capture file" % path)
        while True:
            head = f.read(RECORD.size)
            if len(head) < RECORD.size:
                return
            kind, host_time, length = RECORD.unpack(head)
            payload = f.read(length)
            if len(payload) < length:
                return  # capture was cut off mid-record
            yield kind, host_time, payload


Capture = namedtuple("Capture", "edges marks dropped lost_packets missed start")


def load_capture(path):
    """edges: [(seconds, level)], marks: [(seconds, text)], both relative to the capture start.

    The 32-bit tick counter wraps about every 27-54 s. Each packet carries a 64-bit clock, which
    tells us how many wraps went by during a silence.
    """
    edges, marks = [], []
    start = None
    last_word = last_ticks = last_us = first_us = None
    first_dropped = dropped = lost = missed = 0
    prev_seq = None
    for kind, host_time, payload in read_records(path):
        if start is None:
            start = host_time
        if kind == REC_MARK:
            marks.append((host_time, payload.decode("utf-8", "replace")))
            continue
        p = unpack_packet(payload)
        if prev_seq is None:
            first_dropped = p.dropped
        elif p.seq != prev_seq + 1:
            lost += 1
        prev_seq = p.seq
        dropped = p.dropped - first_dropped
        wrap = 1 << 32
        for i, word in enumerate(p.words):
            ticks = word & ~1
            if last_word is None:
                total = 0
                first_us = p.device_us
                offset = host_time - start
            else:
                delta = (ticks - (last_word & ~1)) % wrap
                if i == 0:  # only a gap between packets can hide whole wraps
                    elapsed = (p.device_us - last_us) * p.resolution_hz / 1e6
                    delta += max(0, round((elapsed - delta) / wrap)) * wrap
                total = last_ticks + delta
                if (word & 1) == (last_word & 1):
                    missed += 1
            edges.append((offset + total / p.resolution_hz, word & 1))
            last_word, last_ticks = word, total
        if p.words:
            last_us = p.device_us
    start = start or 0.0
    return Capture(edges, [(t - start, m) for t, m in marks], dropped, lost, missed, start)


def deglitch(edges, min_width=2e-6):
    """Drop pulses shorter than min_width (both of their edges) and repeated levels."""
    out = []
    for t, level in edges:
        if out and out[-1][1] == level:
            continue
        if out and t - out[-1][0] < min_width:
            out.pop()
            continue
        out.append((t, level))
    return out


# ---------------------------------------------------------------- line settings
STANDARD_BAUDS = (1200, 2400, 4800, 9600, 14400, 19200, 28800, 31250, 38400, 57600, 62500, 76800,
                  115200, 125000, 230400, 250000)


def estimate_baud(edges, max_edges=50000):
    """Returns (measured_baud, nearest_standard_or_None, fit 0..1). None if there's no signal.

    The bit time is the longest one that explains nearly all pulse widths as whole multiples.
    Each level is measured on its own: the idle level also contains the pauses between characters,
    which on the real bus are often half a bit and would make the rate look doubled.
    """
    pairs = list(zip(edges[:max_edges], edges[1:max_edges + 1]))
    results = []
    for level in (0, 1):
        results += _fit_bit_times([b[0] - a[0] for a, b in pairs if a[1] == level])
    if not results:
        return None
    best = max(fit for fit, _ in results)
    fit, bit = max((r for r in results if r[0] >= best - 0.03), key=lambda r: r[1])
    baud = 1.0 / bit
    nearest = min(STANDARD_BAUDS, key=lambda b: abs(b - baud))
    return baud, nearest if abs(nearest - baud) / nearest < 0.03 else None, fit


def _fit_bit_times(widths):
    """[(fit, bit time)] for each candidate rate."""
    if len(widths) < 25:
        return []
    seeds = [1.0 / b for b in STANDARD_BAUDS]
    ordered = sorted(widths)
    seeds += [ordered[int(len(ordered) * q)] for q in (0.02, 0.05, 0.1, 0.25)]
    results = []
    for bit in seeds:
        usable = [w for w in widths if w < 10.5 * bit]
        if len(usable) < 0.3 * len(widths):
            continue
        # Least squares, short pulses first: until the estimate is close, a long pulse can be
        # assigned the wrong number of bits and pull the answer off.
        for longest in (2, 2, 4, 4, 10, 10):
            pairs = [(w, round(w / bit)) for w in usable]
            pairs = [(w, n) for w, n in pairs if 1 <= n <= longest and abs(w / bit - n) < 0.25]
            if not pairs:
                break
            bit = sum(w * n for w, n in pairs) / sum(n * n for _, n in pairs)
        fit = sum(1 for w in usable if w > 0.75 * bit and abs(w / bit - round(w / bit)) < 0.2) / len(usable)
        results.append((fit, bit))
    return results


Char = namedtuple("Char", "t end value bit9 ok")
FORMATS = ("8N1", "8E1", "8O1", "9N1")


def decode(edges, baud, fmt="8N1", invert=False):
    """Software UART. bit9 is the parity bit or ninth data bit (None for 8N1)."""
    bit = 1.0 / baud
    data_bits = 8 if fmt == "8N1" else 9
    chars = []
    n, i = len(edges), 0
    flip = 1 if invert else 0
    while i < n:
        t0, level = edges[i]
        if level ^ flip:  # a start bit is the falling edge out of idle
            i += 1
            continue
        j, value, stop = i, 0, 0
        for k in range(data_bits + 2):
            at = t0 + (k + 0.5) * bit
            while j + 1 < n and edges[j + 1][0] <= at:
                j += 1
            sample = edges[j][1] ^ flip
            if k == 0:
                if sample:
                    break  # too short to be a start bit
            elif k <= data_bits:
                value |= sample << (k - 1)
            else:
                stop = sample
        else:
            byte, ninth = value & 0xFF, (value >> 8 if data_bits == 9 else None)
            ok = stop == 1
            if fmt in ("8E1", "8O1"):
                ok = ok and (bin(byte).count("1") + ninth) % 2 == (fmt == "8O1")
            chars.append(Char(t0, t0 + (data_bits + 2) * bit, byte, ninth, ok))
            i = j + 1  # the next start bit can't come before the sampled stop bit
            continue
        i += 1
    return chars


LineGuess = namedtuple("LineGuess", "fmt invert good chars")


def rank_formats(edges, baud, max_edges=20000):
    """Try each framing and polarity, best first. 9N1 accepts any 11-bit framing, so it only
    wins when neither parity works."""
    sample = edges[:max_edges]
    out = []
    for invert in (False, True):
        for fmt in FORMATS:
            chars = decode(sample, baud, fmt, invert)
            good = sum(c.ok for c in chars) / len(chars) if chars else 0.0
            out.append(LineGuess(fmt, invert, good, len(chars)))
    return sorted(out, key=lambda g: g.good - (0.05 if g.fmt == "9N1" else 0), reverse=True)


# ---------------------------------------------------------------- frames
Frame = namedtuple("Frame", "t end data ninth errors")


def split_frames(chars, gap_chars=1.5):
    """Group bytes into frames wherever the line goes quiet for gap_chars character times."""
    frames, cur = [], []

    def close():
        frames.append(Frame(cur[0].t, cur[-1].end, bytes(c.value for c in cur),
                            tuple(c.bit9 for c in cur), sum(not c.ok for c in cur)))

    for c in chars:
        if cur and c.t - cur[-1].end > gap_chars * (c.end - c.t):
            close()
            cur = []
        cur.append(c)
    if cur:
        close()
    return frames


def _crc8(data, poly, init, reflect):
    crc = init
    for b in data:
        crc ^= b
        for _ in range(8):
            if reflect:
                crc = (crc >> 1) ^ poly if crc & 1 else crc >> 1
            else:
                crc = ((crc << 1) ^ poly) & 0xFF if crc & 0x80 else crc << 1
    return crc


def _crc16(data, poly, reflect):
    crc = 0
    for b in data:
        crc ^= b if reflect else b << 8
        for _ in range(8):
            if reflect:
                crc = (crc >> 1) ^ poly if crc & 1 else crc >> 1
            else:
                crc = ((crc << 1) ^ poly) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def _by_length(diff):
    """CRC init/xor-out constants differ by frame length, so count the best constant per length."""
    per = {}
    for length, value in diff:
        per.setdefault(length, Counter())[value] += 1
    return per


def find_checksums(frames, min_unique=12):
    """Search for a trailing checksum over unique clean frames.

    Rather than guess seeds, look for a constant difference between the trailing byte(s) and
    each candidate. Returns [(hit_rate, description, tested)], best first. Chance level is near 0.
    """
    unique = sorted({f.data for f in frames if not f.errors and len(f.data) >= 3})
    if len(unique) < min_unique:
        return []
    results = []
    for skip in (0, 1, 2):
        usable = [d for d in unique if len(d) >= skip + 3]
        if len(usable) < min_unique:
            continue
        where = "bytes %d..-2" % skip
        simple = {
            "sum8": lambda d: (d[-1] - sum(d[skip:-1])) & 0xFF,
            "negative sum8": lambda d: (d[-1] + sum(d[skip:-1])) & 0xFF,
            "xor8": lambda d: d[-1] ^ _xor(d[skip:-1]),
        }
        for name, fn in simple.items():
            (const, hits), = Counter(fn(d) for d in usable).most_common(1)
            results.append((hits / len(usable), "%s over %s, constant 0x%02X" % (name, where, const), len(usable)))
        for poly, reflect in ((0x07, False), (0x31, False), (0x8C, True), (0xE0, True), (0x9B, False)):
            rate = _crc_rate([(len(d), d[-1] ^ _crc8(d[skip:-1], poly, 0, reflect)) for d in usable])
            results.append((rate, "crc8 poly 0x%02X%s over %s" % (poly, " reflected" if reflect else "", where),
                            len(usable)))
        wide = [d for d in usable if len(d) >= skip + 4]
        if len(wide) < min_unique:
            continue
        for poly, reflect in ((0xA001, True), (0x8408, True), (0x1021, False), (0x8005, False)):
            for order in ("little", "big"):
                rate = _crc_rate([(len(d), int.from_bytes(d[-2:], order) ^ _crc16(d[skip:-2], poly, reflect))
                                  for d in wide])
                results.append((rate, "crc16 poly 0x%04X%s, %s-endian, over bytes %d..-3" %
                                (poly, " reflected" if reflect else "", order, skip), len(wide)))
    return sorted(results, key=lambda r: r[0], reverse=True)


def _xor(data):
    x = 0
    for b in data:
        x ^= b
    return x


def _crc_rate(diffs):
    # A length seen only once always "matches" itself, so only lengths with several frames count.
    per = {k: c for k, c in _by_length(diffs).items() if sum(c.values()) >= 4}
    total = sum(sum(c.values()) for c in per.values())
    return sum(c.most_common(1)[0][1] for c in per.values()) / total if total else 0.0


def frames_new_after(frames, marks, window=5.0):
    """For each mark, the frames within `window` seconds whose content never appeared before it."""
    out = []
    for t, text in marks:
        before = {f.data for f in frames if f.t < t}
        new, seen = [], set()
        for f in frames:
            if t <= f.t <= t + window and f.data not in before and f.data not in seen:
                seen.add(f.data)
                new.append(f)
        out.append((t, text, new))
    return out


# ---------------------------------------------------------------- SuperBus messages
# Measured on the live panel 2026-12-16: 19200 baud, 8 data bits + parity.
#   address, length (whole message), command, data..., checksum = (sum of all before + 1) & 0xFF
# Every byte of a message shares one parity: one kind for polls/broadcasts, the other for replies.
Message = namedtuple("Message", "t end data parity")  # parity: "even" or "odd"


def char_parity(c):
    return "odd" if (bin(c.value).count("1") + c.bit9) % 2 else "even"


def parse_messages(chars, max_length=64):
    """Split 9N1 characters into messages. Returns (messages, leftover characters)."""
    out, bad, i = [], [], 0
    while i < len(chars):
        length = chars[i + 1].value if i + 1 < len(chars) else 0
        part = chars[i:i + length]
        data = bytes(c.value for c in part)
        if (4 <= length <= max_length and len(part) == length and all(c.ok for c in part)
                and len({char_parity(c) for c in part}) == 1 and data[-1] == (sum(data[:-1]) + 1) & 0xFF):
            out.append(Message(part[0].t, part[-1].end, data, char_parity(part[0])))
            i += length
        else:
            bad.append(chars[i])
            i += 1
    return out, bad
