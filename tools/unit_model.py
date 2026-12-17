"""Offline model of a SuperBus unit: given a panel message, what should the unit answer?

For checking our understanding against recordings. It has no connection to any hardware.
"""


def message(unit, command, data=b""):
    body = bytes([unit, len(data) + 4, command]) + bytes(data)
    return body + bytes([(sum(body) + 1) & 0xFF])


def capability_bitmap(codes):
    out = bytearray(4)
    for c in codes:
        out[c // 8] |= 0x80 >> c % 8
    return bytes(out)


def key_press(unit, key):
    return message(unit, 0x82, bytes([0x11, 0x00, key]))


def automation_request(unit, payload):
    return message(unit, 0x82, bytes([0x09, 0x00, len(payload)]) + bytes(payload))


class Unit:
    def __init__(self, serial, capabilities, unit=None):
        self.serial, self.capabilities, self.unit = bytes(serial), tuple(capabilities), unit
        self.received = []  # commands accepted for our capabilities

    def answer(self, data):
        """Reply bytes, or None to stay silent. The FF 25 and FF 26 calls are optional to answer, so
        they aren't handled here."""
        address, command, body = data[0], data[2], data[3:-1]
        if command == 0x29 and address == 0xFF and body[:3] == self.serial:
            self.unit = body[3]
            return message(self.unit, 0x80)
        if self.unit is None or address != self.unit:
            return None
        if command == 0x02 and body == b"\xff":
            return message(self.unit, 0x82, b"\xff" + capability_bitmap(self.capabilities))
        if command == 0x03 and not body:
            return message(self.unit, 0x82, self.serial)
        if command == 0x15 and body == b"\x09" and 0x09 in self.capabilities:
            return message(self.unit, 0x82, b"\x09\x01")
        if command == 0x15 and body == b"\xff":
            return message(self.unit, 0x81)
        if command in (0x30, 0x41, 0x54, 0x5B, 0x5D) and body[0] in self.capabilities:
            self.received.append(data)
            return message(self.unit, 0x80)
        return None
