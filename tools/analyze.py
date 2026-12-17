#!/usr/bin/env python3
"""Work out the SuperBus line settings from a capture, then show the traffic."""
import argparse
from collections import Counter

import concord
import superbus as sb


def hexes(frame, show_ninth):
    # In 9-bit mode a * marks bytes whose ninth bit is set (often the address byte).
    return " ".join("%02X%s" % (b, "*" if show_ninth and n else "") for b, n in zip(frame.data, frame.ninth))


def line(parity, data, show_codes):
    """Hex plus meaning. Hex is left out where it would reveal a user code or a typed digit."""
    meaning = concord.describe(data, parity == "odd", show_codes)
    hidden = not show_codes and meaning and ("user code" in meaning or "digit" in meaning)
    return "%s  %s" % ("(hidden)" if hidden else data.hex(" ").upper(), meaning or "?")


def show_messages(chars, marks, window, show_codes=False):
    """SuperBus messages, if this looks like SuperBus traffic."""
    msgs, bad = sb.parse_messages(chars)
    if len(msgs) < 5:
        return False
    print("\nSuperBus: %d messages with correct length and checksum, %d stray bytes out of %d" %
          (len(msgs), len(bad), len(chars)))
    print("(even parity: polls and broadcasts; odd parity: replies)")
    seen = Counter((m.parity, m.data) for m in msgs)
    for (parity, data), count in sorted(seen.items(), key=lambda x: (x[0][0], x[0][1])):
        print("  %-4s %6d x  %s" % (parity, count, line(parity, data, show_codes)))
    for t, text in marks:
        before = {(m.parity, m.data) for m in msgs if m.t < t}
        print("\nMark %.1f s: %s" % (t, text))
        for m in msgs:
            if t <= m.t <= t + window and (m.parity, m.data) not in before:
                before.add((m.parity, m.data))
                print("  +%.3f s  %-4s %s" % (m.t - t, m.parity, line(m.parity, m.data, show_codes)))
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("file")
    ap.add_argument("--baud", type=float, help="override the measured baud rate")
    ap.add_argument("--format", choices=sb.FORMATS, help="override the detected framing")
    ap.add_argument("--invert", action="store_true", help="with --format: A and B are swapped")
    ap.add_argument("--gap", type=float, default=1.5, help="quiet time that ends a frame, in characters")
    ap.add_argument("--frames", type=int, default=60, help="how many frames to list (0 = all)")
    ap.add_argument("--window", type=float, default=5, help="seconds after each mark to look for new frames")
    ap.add_argument("--raw", action="store_true", help="also print the raw frame listing (shows user codes)")
    ap.add_argument("--show-codes", action="store_true", help="don't mask user codes and typed digits")
    args = ap.parse_args()

    cap = sb.load_capture(args.file)
    edges = sb.deglitch(cap.edges)
    span = cap.edges[-1][0] - cap.edges[0][0] if len(cap.edges) > 1 else 0
    print("%d edges over %.1f s, %d marks" % (len(cap.edges), span, len(cap.marks)))
    print("glitches removed: %d   missed edges: %d   buffer drops: %d   lost packets: %d" %
          (len(cap.edges) - len(edges), cap.missed, cap.dropped, cap.lost_packets))

    est = sb.estimate_baud(edges)
    if est is None and not args.baud:
        print("\nToo little signal to measure. Check A/B, the shared ground, and that /RE is low.")
        return
    if est:
        print("\nBaud: measured %.0f, nearest standard %s, %.0f%% of pulses fit" %
              (est[0], est[1] or "none within 3%", est[2] * 100))
    baud = args.baud or est[1] or est[0]

    ranked = sb.rank_formats(edges, baud)
    print("\nFraming at %.0f baud (share of characters that check out):" % baud)
    for g in ranked:
        print("  %s %-9s %5.1f%%  of %d" % (g.fmt, "inverted" if g.invert else "normal", g.good * 100, g.chars))
    fmt, invert = (args.format, args.invert) if args.format else (ranked[0].fmt, ranked[0].invert)
    print("Using %s%s" % (fmt, " inverted (A and B are swapped at the module; harmless for sniffing)" if invert else ""))
    if not args.format and ranked[0].good < 0.95:
        print("WARNING: no framing fits well. Treat the bytes below as unreliable.")

    if fmt == "9N1" and not invert:
        found = show_messages(sb.decode(edges, baud, fmt), cap.marks, args.window, args.show_codes)
        if found and not args.raw:
            return
    frames = sb.split_frames(sb.decode(edges, baud, fmt, invert), args.gap)
    if not frames:
        print("No frames decoded.")
        return
    ninth = fmt == "9N1"
    print("\n%d frames, %d distinct, %d with errors" %
          (len(frames), len({f.data for f in frames}), sum(f.errors > 0 for f in frames)))
    print("lengths:     " + "  ".join("%d:%d" % x for x in sorted(Counter(len(f.data) for f in frames).items())))
    print("first bytes: " + "  ".join("%02X:%d" % x for x in Counter(f.data[0] for f in frames).most_common(16)))
    gaps = sorted(b.t - a.end for a, b in zip(frames, frames[1:]))
    if gaps:
        print("gaps between frames (ms): min %.2f  median %.2f  max %.2f" %
              (gaps[0] * 1e3, gaps[len(gaps) // 2] * 1e3, gaps[-1] * 1e3))

    print("\nTrailing checksum candidates (real ones sit near 100%):")
    sums = sb.find_checksums(frames)
    for rate, what, tested in sums[:5]:
        print("  %5.1f%%  %s  (%d distinct frames)" % (rate * 100, what, tested))
    if not sums:
        print("  not enough distinct frames yet")

    print("\nMost common frames:")
    for data, count in Counter(hexes(f, ninth) for f in frames).most_common(15):
        print("  %6d x  %s" % (count, data))

    for t, text, new in sb.frames_new_after(frames, cap.marks, args.window):
        print("\nMark %.1f s: %s  (%d never-before-seen frames)" % (t, text, len(new)))
        for f in new[:20]:
            print("  +%.3f s  %s" % (f.t - t, hexes(f, ninth)))

    shown = frames if args.frames == 0 else frames[:args.frames]
    print("\nFirst %d frames:" % len(shown))
    prev = None
    for f in shown:
        print("  %10.4f  +%8.2f ms  %s%s" % (f.t, 0 if prev is None else (f.t - prev) * 1e3, hexes(f, ninth),
                                            "  [%d bad]" % f.errors if f.errors else ""))
        prev = f.end


if __name__ == "__main__":
    main()
