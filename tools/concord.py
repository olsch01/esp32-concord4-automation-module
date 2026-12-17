"""Meaning of SuperBus messages. Evidence and confidence for each entry: docs/PROTOCOL.md.

The word table and automation command numbers come from JasonCarter80/concord232 (Apache-2.0), which
documents the automation module's RS-232 side. The bus layer was worked out from our own captures.
User codes and key presses are masked unless show_codes=True.
"""

import concord_events

WORDS = {
    0x30: "AC POWER", 0x31: "ACCESS", 0x32: "ACCOUNT", 0x33: "ALARM", 0x34: "ALL", 0x35: "ARM",
    0x36: "ARMING", 0x37: "AREA", 0x38: "ATTIC", 0x39: "AUTO", 0x3A: "AUXILIARY", 0x3B: "AWAY",
    0x3C: "BACK", 0x3D: "BATTERY", 0x3E: "BEDROOM", 0x3F: "BEEPS", 0x40: "BOTTOM", 0x41: "BREEZEWAY",
    0x42: "BASEMENT", 0x43: "BATHROOM", 0x44: "BUS", 0x45: "BYPASS", 0x46: "BYPASSED", 0x47: "CABINET",
    0x48: "CANCELED", 0x49: "CARPET", 0x4A: "CHIME", 0x4B: "CLOSET", 0x4C: "CLOSING", 0x4D: "CODE",
    0x4E: "CONTROL", 0x4F: "CPU", 0x50: "DEGREES", 0x51: "DEN", 0x52: "DESK", 0x53: "DELAY", 0x54: "DELETE",
    0x55: "DINING", 0x56: "DIRECT", 0x57: "DOOR", 0x58: "DOWN", 0x59: "DOWNLOAD", 0x5A: "DOWNSTAIRS",
    0x5B: "DRAWER", 0x5C: "DISPLAY", 0x5D: "DURESS", 0x5E: "EAST", 0x5F: "ENERGY SAVER", 0x60: "ENTER",
    0x61: "ENTRY", 0x62: "ERROR", 0x63: "EXIT", 0x64: "FAIL", 0x65: "FAILURE", 0x66: "FAMILY",
    0x67: "FEATURES", 0x68: "FIRE", 0x69: "FIRST", 0x6A: "FLOOR", 0x6B: "FORCE", 0x6C: "FORMAT",
    0x6D: "FREEZE", 0x6E: "FRONT", 0x6F: "FURNACE", 0x70: "GARAGE", 0x71: "GALLERY", 0x72: "GOODBYE",
    0x73: "GROUP", 0x74: "HALL", 0x75: "HEAT", 0x76: "HELLO", 0x77: "HELP", 0x78: "HIGH", 0x79: "HOURLY",
    0x7A: "HOUSE", 0x7B: "IMMEDIATE", 0x7C: "IN SERVICE", 0x7D: "INTERIOR", 0x7E: "INTRUSION",
    0x7F: "INVALID", 0x80: "IS", 0x81: "KEY", 0x82: "KITCHEN", 0x83: "LAUNDRY", 0x84: "LEARN", 0x85: "LEFT",
    0x86: "LIBRARY", 0x87: "LEVEL", 0x88: "LIGHT", 0x89: "LIGHTS", 0x8A: "LIVING", 0x8B: "LOW",
    0x8C: "MAIN", 0x8D: "MASTER", 0x8E: "MEDICAL", 0x8F: "MEMORY", 0x90: "MIN", 0x91: "MODE",
    0x92: "MOTION", 0x93: "NIGHT", 0x94: "NORTH", 0x95: "NOT", 0x96: "NUMBER", 0x97: "OFF", 0x98: "OFFICE",
    0x99: "OK", 0x9A: "ON", 0x9B: "OPEN", 0x9C: "OPENING", 0x9D: "PANIC", 0x9E: "PARTITION", 0x9F: "PATIO",
    0xA0: "PHONE", 0xA1: "POLICE", 0xA2: "POOL", 0xA3: "PORCH", 0xA4: "PRESS", 0xA5: "QUIET", 0xA6: "QUICK",
    0xA7: "RECEIVER", 0xA8: "REAR", 0xA9: "REPORT", 0xAA: "REMOTE", 0xAB: "RESTORE", 0xAC: "RIGHT",
    0xAD: "ROOM", 0xAE: "SCHEDULE", 0xAF: "SCRIPT", 0xB0: "SEC", 0xB1: "SECOND", 0xB2: "SET",
    0xB3: "SENSOR", 0xB4: "SHOCK", 0xB5: "SIDE", 0xB6: "SIREN", 0xB7: "SLIDING", 0xB8: "SMOKE", 0xB9: "Sn",
    0xBA: "SOUND", 0xBB: "SOUTH", 0xBC: "SPECIAL", 0xBD: "STAIRS", 0xBE: "START", 0xBF: "STATUS",
    0xC0: "STAY", 0xC1: "STOP", 0xC2: "SUPERVISORY", 0xC3: "SYSTEM", 0xC4: "TAMPER", 0xC5: "TEMPERATURE",
    0xC6: "TEMPORARY", 0xC7: "TEST", 0xC8: "TIME", 0xC9: "TIMEOUT", 0xCA: "TOUCHPAD", 0xCB: "TRIP",
    0xCC: "TROUBLE", 0xCD: "UNBYPASS", 0xCE: "UNIT", 0xCF: "UP", 0xD0: "VERIFY", 0xD1: "VIOLATION",
    0xD2: "WARNING", 0xD3: "WEST", 0xD4: "WINDOW", 0xD5: "MENU", 0xD6: "RETURN", 0xD7: "POUND",
    0xD8: "HOME",
}
WORDS.update({0x0C: "#", 0x0D: ":", 0x0E: "/", 0x0F: "?", 0x10: ".", 0x2B: " ", 0x2C: "'", 0x2D: "-", 0x2E: "_",
              0x2F: "*", 0xF9: " | ", 0xFA: " ", 0xFB: " | ", 0xFE: "[blink]"})
WORDS.update({i: str(i) for i in range(10)})
WORDS.update({0x11 + i: chr(65 + i) for i in range(26)})

CAPABILITY = {0x00: "power supervision", 0x08: "input zones", 0x09: "automation", 0x0A: "phone interface",
              0x0B: "relay outputs", 0x0C: "RF receiver", 0x10: "LED touchpad", 0x11: "text touchpad",
              0x12: "GUI touchpad", 0x13: "voice", 0xFF: "any"}
ARMING = {0: "zone test", 1: "off", 2: "stay", 3: "away", 4: "night", 5: "silent"}
ZONE_BITS = {1: "tripped", 2: "faulted", 4: "alarm", 8: "trouble", 16: "bypassed"}
FEATURE_BITS = {1: "chime", 2: "energy saver", 4: "no delay", 8: "latchkey", 16: "silent arming", 32: "quick arm"}
LISTS = {0: "everything", 3: "zones", 4: "partitions", 5: "bus devices", 6: "bus device capabilities", 7: "outputs",
         9: "users", 10: "schedules", 11: "events", 12: "light attachments"}
USERS = {246: "system master", 247: "installer", 248: "dealer", 249: "AVM", 250: "quick arm", 251: "key switch",
         252: "system"}
KEYS = {10: "*", 11: "#", 0x2C: "A", 0x30: "B", 0x2D: "C", 0x33: "D", 0x2E: "E", 0x36: "F", 0x0C: "police panic",
        0x0D: "aux panic", 0x0E: "fire panic"}


def text(tokens):
    out = ""
    for t in tokens:
        if t == 0xFD:  # backspace
            out = out[:-1]
            continue
        word = WORDS.get(t, "<%02X>" % t)
        out += word + (" " if 0x30 <= t <= 0xD8 else "")
    return out.strip()


def bits(value, names):
    found = [n for b, n in sorted(names.items()) if value & b]
    rest = value & ~sum(names)
    return ", ".join(found + (["bit 0x%02X" % rest] if rest else [])) or "normal"


def capabilities(data):
    """Bitmap, most significant bit of the first byte = capability 0."""
    return [i for i in range(len(data) * 8) if data[i // 8] & 0x80 >> i % 8]


def user(n):
    if n in USERS:
        return USERS[n]
    if 230 <= n <= 245:
        return "partition %d %s" % ((n - 230) % 8 + 1, "master" if n < 238 else "duress")
    return "user %d" % n


def automation(p, show_codes=False):
    """A panel-to-automation command: the RS-232 message without its length and checksum."""
    c, sub = p[0], p[1] if len(p) > 1 else None
    if c == 0x01 and len(p) >= 10:
        return "panel type 0x%02X, hardware %02X %02X, software %02X %02X" % tuple(p[1:6])
    if c == 0x02:
        return "automation events lost"
    if c == 0x03 and len(p) >= 8:
        return "zone %d, partition %d, group %d, kind %d: %s, %s" % (
            p[4] << 8 | p[5], p[1], p[3], p[6], text(p[8:]) or "(no name)", bits(p[7], ZONE_BITS))
    if c == 0x04 and len(p) >= 4:
        return "partition %d: %s %s" % (p[1], ARMING.get(p[3], p[3]), text(p[4:]))
    if c == 0x06 and len(p) >= 6:
        return "device %s can do: %s" % (p[1:4].hex(), CAPABILITY.get(p[4], "0x%02X" % p[4]))
    if c == 0x08:
        return "end of list"
    if c == 0x09 and len(p) >= 3:
        return "user code for %s: %s" % (user(p[2]), p[4:].hex() if show_codes else "****")
    if c == 0x20:
        return "clear automation image (start over)"
    if c == 0x21 and len(p) == 6:
        return "zone %d, partition %d: %s" % (p[3] << 8 | p[4], p[1], bits(p[5], ZONE_BITS))
    if c == 0x22:
        if sub == 0x01 and len(p) == 7:
            return "partition %d arming: %s, by %s" % (p[2], ARMING.get(p[6], p[6]), user(p[5]))
        if sub == 0x02 and len(p) == 12:
            return "partition %d event %d.%d: %s (%s %d)" % (
                p[2], p[8], p[9], concord_events.name(p[8], p[9]),
                concord_events.SOURCES.get(p[4], "source %d" % p[4]), int.from_bytes(p[5:8], "big"))
        if sub == 0x03 and len(p) == 7:
            return "partition %d %s%s delay %s, %d s" % (p[2], "extended " if p[4] & 0x30 else "",
                                                       "exit" if p[4] & 0x40 else "entry",
                                                     "ends" if p[4] & 0x80 else "starts", p[5] << 8 | p[6])
        if sub == 0x09:
            return "partition %d display: %s" % (p[2], text(p[5:]))
        if sub == 0x0C and len(p) == 5:
            return "partition %d features: %s" % (p[2], bits(p[4], FEATURE_BITS).replace("normal", "none"))
        if sub == 0x0E and len(p) == 7:
            return "time and date: 20%02d-%02d-%02d %02d:%02d" % (p[6], p[4], p[5], p[2], p[3])
        name = {4: "siren setup", 5: "siren sync", 6: "siren go", 0x0B: "siren stop", 0x0D: "temperature"}.get(sub)
        if name:
            return name + (" " + p[2:].hex(" ") if len(p) > 2 else "")
    if c == 0x23 and sub in (1, 2, 3):
        return {1: "lights state ", 2: "user lights ", 3: "keyfob "}[sub] + p[2:].hex(" ")
    return None


def request(p, show_codes=False):
    """An automation-to-panel command, also without length and checksum."""
    if p[0] == 0x02:
        return "request list: %s" % LISTS.get(p[1] if len(p) > 1 else 0, "?")
    if p[0] == 0x20:
        return "request current status"
    if p[0] == 0x40 and len(p) > 3:
        return "press keys on partition %d: %s" % (p[1], keys(p[3:], show_codes))
    return None


def keys(codes, show_codes=False):
    return " ".join(KEYS.get(k, "%d" % k if k < 10 and show_codes else "digit" if k < 10 else "0x%02X" % k)
                    for k in codes)


def describe(data, reply, show_codes=False):
    """Plain description of a whole message (address..checksum), or None if not understood."""
    c, p = data[2], data[3:-1]
    cap = CAPABILITY.get(p[0], "capability 0x%02X" % p[0]) if p else ""
    if reply:
        if c == 0x80 and not p:
            return "accepted"
        if c == 0x81 and not p:
            return "nothing to send"
        if c == 0x8F and len(p) in (3, 4):
            return "here I am, serial " + p[:3].hex()
        if c == 0x82 and len(p) == 3 and p[:2] == b"\x11\x00":
            return "key pressed: " + keys(p[2:], show_codes)
        if c == 0x82 and len(p) == 3 and p[0] == 0x13 and p[1] < 0x10:
            return None  # voice module status, meaning unknown
        if c == 0x82 and len(p) == 3:
            return "still here, serial " + p.hex()
        if c == 0x82 and len(p) == 5 and p[0] == 0xFF:
            return "my capabilities: " + ", ".join(CAPABILITY.get(i, str(i)) for i in capabilities(p[1:]))
        if c == 0x82 and p == b"\x09\x01":
            return "automation status 01"
        if c == 0x82 and len(p) >= 4 and p[0] == 0x09 and p[1] == 0 and p[2] == len(p) - 3:
            return request(p[3:], show_codes)
        return None
    if c == 0x15 and len(p) == 1:
        return "anything to send? (%s)" % cap
    if c == 0x02 and p == b"\xff":
        return "what are your capabilities?"
    if c == 0x03 and not p:
        return "identify yourself"
    if c == 0x04 and not p:
        return "got it"
    if c == 0x04 and len(p) == 3:
        return "got it, serial " + p.hex()
    if c == 0x04 and len(p) == 1:
        return "got it (%s)" % cap
    if c == 0x26:
        return "who is there?"
    if c == 0x29 and len(p) == 4:
        return "serial %s is now unit %d" % (p[:3].hex(), p[3])
    if c == 0x30 and len(p) >= 3 and p[0] == 0x09 and p[1] == len(p) - 2:
        return automation(p[2:], show_codes)
    if c == 0x24 and len(p) >= 5 and p[3] == 0x4B and p[4] == 0x11:
        mask = p[1] << 8 | p[2]
        return "display on partition %s: %s" % (",".join(str(i + 1) for i in range(16) if mask >> i & 1), text(p[5:]))
    return None
