#!/usr/bin/env python3
"""Record the SuperBus to captures/<time>-<label>.sbcap.

While it runs, type a note and press Enter to mark what you're doing ("front door open").
Ctrl-C stops. Captures can contain alarm codes typed on a keypad; keep them private.
"""
import argparse
import os
import re
import select
import socket
import sys
import time

import superbus as sb

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read_token():
    if os.environ.get("SUPERBUS_STREAM_TOKEN"):
        return os.environ["SUPERBUS_STREAM_TOKEN"]
    with open(os.path.join(ROOT, "firmware", "secrets.yaml")) as f:
        m = re.search(r'^superbus_stream_token:\s*"?([^"\s]+)', f.read(), re.M)
    if not m:
        sys.exit("superbus_stream_token is missing from firmware/secrets.yaml")
    return m.group(1)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("label", nargs="?", default="capture", help="short name for the file")
    ap.add_argument("--host", default="superbus-bridge.local")
    ap.add_argument("--port", type=int, default=2485)
    ap.add_argument("--seconds", type=float, help="stop by itself after this long")
    ap.add_argument("--out", default=os.path.join(ROOT, "captures"))
    args = ap.parse_args()

    try:
        sock = socket.create_connection((args.host, args.port), timeout=10)
    except OSError as e:
        sys.exit("Can't reach the sniffer at %s:%d (%s)" % (args.host, args.port, e))
    sock.sendall(read_token().encode() + b"\n")

    os.makedirs(args.out, exist_ok=True)
    name = "%s-%s.sbcap" % (time.strftime("%Y%m%d-%H%M%S"), re.sub(r"[^\w-]+", "-", args.label))
    path = os.path.join(args.out, name)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    print("Recording to %s\nType a note + Enter to mark an event. Ctrl-C to stop." % path, flush=True)

    buf = bytearray()
    edges = since = 0
    begin = last_print = last_rx = time.time()
    watch = [sock, sys.stdin]
    problem = None
    with os.fdopen(fd, "wb") as f:
        f.write(sb.FILE_MAGIC)
        try:
            while not args.seconds or time.time() - begin < args.seconds:
                ready, _, _ = select.select(watch, [], [], 0.5)
                now = time.time()
                if sys.stdin in ready:
                    line = sys.stdin.readline()
                    if not line:
                        watch.remove(sys.stdin)
                    elif line.strip():
                        sb.write_record(f, sb.REC_MARK, now, line.strip().encode())
                        print("  marked at %.1f s" % (now - begin), flush=True)
                if sock in ready:
                    data = sock.recv(65536)
                    if not data:
                        problem = "The sniffer closed the connection (wrong token, or another capture is running)."
                        break
                    last_rx = now
                    buf += data
                    while len(buf) >= sb.HEADER.size:
                        magic, _, _, _, dropped, count = sb.HEADER.unpack_from(buf)
                        if magic != sb.MAGIC or count > sb.MAX_EDGES:
                            problem = "The data stream is out of step; stopping."
                            break
                        size = sb.HEADER.size + 4 * count
                        if len(buf) < size:
                            break
                        sb.write_record(f, sb.REC_PACKET, now, bytes(buf[:size]))
                        del buf[:size]
                        edges += count
                        since += count
                    if problem:
                        break
                if now - last_rx > 10:
                    problem = "No data from the sniffer for 10 s."
                    break
                if now - last_print >= 5:
                    f.flush()
                    print("  %5.0f s  %8d edges  %6.0f/s" % (now - begin, edges, since / (now - last_print)), flush=True)
                    last_print, since = now, 0
        except KeyboardInterrupt:
            pass
    print("\nSaved %s (%d edges)" % (path, edges))
    if problem:
        sys.exit(problem)


if __name__ == "__main__":
    main()
