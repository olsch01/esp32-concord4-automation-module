#!/usr/bin/env python3
"""Timeline of what happened on the bus: zones, arming, keys, display, troubles. Polling is left out.

  events.py captures/*overnight*.sbcap     everything in those recordings
  events.py --follow                       live, from the newest recording (run capture.py first)
User codes and typed digits are masked unless --show-codes is given.
"""
import argparse
import glob
import os
import re
import sys
import time

import concord
import superbus as sb

ROUTINE = ("accepted", "nothing to send", "anything to send", "got it", "still here", "who is there", "siren sync",
           "siren setup", "end of list", "request", "device ", "user code", "automation status", "lights state", "panel type", "time and date")


def decode(path):
    cap = sb.load_capture(path)
    msgs, bad = sb.parse_messages(sb.decode(sb.deglitch(cap.edges), 19200, "9N1"))
    return cap, msgs, bad


class Filter:
    """Keeps the interesting messages, and unexplained ones the first time they appear."""

    def __init__(self, show_codes=False, everything=False):
        self.show_codes, self.everything = show_codes, everything
        self.last_display, self.status, self.seen = None, {}, set()

    def line(self, msg):
        d, reply = msg.data, msg.parity == "odd"
        what = concord.describe(d, reply, self.show_codes)
        if what is None:
            kind = (msg.parity, d) if d[2] != 0x24 else (d[2], d[6:8])
            if kind in self.seen:
                return None
            self.seen.add(kind)
            return "? new: %s %s" % (msg.parity, d.hex(" ").upper())
        if what.startswith("request") and "press keys" not in what and not self.everything:
            return None
        if what.startswith(ROUTINE) and not self.everything:
            return None
        if "display" in what:
            if d[2] == 0x24 and not d[5] & 1 or d[2] == 0x30 and d[7] != 1:
                return None  # other partitions repeat the same text
            text = re.sub(r"\d\d:\d\d [AP]M", "", what.split(": ", 1)[1])
            if text == self.last_display:
                return None
            self.last_display = text
            return "display: " + what.split(": ", 1)[1]
        m = re.match(r"(partition \d+ (?:arming|features)): (.*)", what)
        if m:
            if self.status.get(m.group(1)) == m.group(2):
                return None
            self.status[m.group(1)] = m.group(2)
        return what


def stamp(t):
    return time.strftime("%m-%d %H:%M:%S", time.localtime(t)) + ".%d" % (t % 1 * 10)


def tail(path):
    """Yield the newest messages of a recording that is still being written."""
    done = 0.0
    while True:
        cap, msgs, _ = decode(path)
        for m in msgs:
            if cap.start + m.t > done:
                done = cap.start + m.t
                yield cap.start + m.t, m
        time.sleep(1)
        newest = max(glob.glob(os.path.join(os.path.dirname(path), "*.sbcap")), key=os.path.getmtime)
        if newest != path:
            path = newest


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="*")
    ap.add_argument("--follow", action="store_true")
    ap.add_argument("--all", action="store_true", help="include routine requests and status")
    ap.add_argument("--show-codes", action="store_true")
    args = ap.parse_args()
    keep = Filter(args.show_codes, args.all)
    if args.follow:
        here = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "captures", "*.sbcap")
        path = args.files[0] if args.files else max(glob.glob(here), key=os.path.getmtime)
        try:
            for t, m in tail(path):
                line = keep.line(m)
                if line:
                    print(stamp(t), line, flush=True)
        except KeyboardInterrupt:
            return
    elif not args.files:
        sys.exit("Name one or more recordings, or use --follow.")
    for path in sorted(args.files):
        cap, msgs, bad = decode(path)
        print("== %s: %d messages, %d stray bytes, %d drops" % (os.path.basename(path), len(msgs), len(bad), cap.dropped))
        todo = [(m.t, keep.line(m)) for m in msgs] + [(t, "MARK: " + s) for t, s in cap.marks]
        for t, line in sorted(x for x in todo if x[1]):
            print(stamp(cap.start + t), line)


if __name__ == "__main__":
    main()
