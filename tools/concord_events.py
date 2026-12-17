"""Event codes in `22 02` messages: general type -> (name, {specific type: name}).

From JasonCarter80/concord232 (Apache-2.0), names tidied. Documentation only except 15.21, which we recorded.
After a change run tools/make_tables.py, which writes the board's copy.
"""

ALARM = {
    0: "unspecified",
    1: "fire",
    2: "fire panic",
    3: "police",
    4: "police panic",
    5: "medical",
    6: "medical panic",
    7: "auxiliary",
    8: "auxiliary panic",
    9: "tamper",
    10: "no activity",
    11: "suspicion",
    12: "not used",
    13: "low temperature",
    14: "high temperature",
    15: "touchpad tamper",
    16: "duress",
    17: "exit fault",
    18: "explosive gas",
    19: "carbon monoxide",
    20: "environmental",
    21: "latchkey",
    22: "equipment tamper",
    23: "holdup",
    24: "sprinkler",
    25: "heat",
    26: "siren tamper",
    27: "smoke",
    28: "repeater tamper",
    29: "fire pump activated",
    30: "fire pump failure",
    31: "fire gate valve",
    32: "low CO2 pressure",
    33: "low liquid pressure",
    34: "low liquid level",
    35: "entry/exit",
    36: "perimeter",
    37: "interior",
    38: "near (two trip)",
    39: "water alarm",
}

TROUBLE = {
    0: "unspecified",
    1: "hardwire",
    2: "ground fault",
    3: "device",
    4: "supervisory",
    5: "low battery",
    6: "tamper",
    7: "SAM",
    8: "partial obscurity",
    9: "jam",
    10: "zone AC fail",
    11: "not used",
    12: "NAC trouble",
    13: "analog zone trouble",
    14: "fire supervisory",
    15: "pump fail",
    16: "fire gate valve closed",
    17: "CO2 pressure trouble",
    18: "liquid pressure trouble",
    19: "liquid level trouble",
}

BYPASS = {
    0: "direct bypass",
    1: "indirect bypass",
    2: "swinger bypass",
    3: "inhibit",
}

OPENING = {
    0: "normal open",
    1: "early open",
    2: "late open",
    3: "fail to open",
    4: "open exception",
    5: "open extension",
    6: "open using keyfob/keyswitch",
    7: "scheduled open",
    8: "remote open",
}

CLOSING = {
    0: "normal close",
    1: "early close",
    2: "late close",
    3: "fail to close",
    4: "close exception",
    5: "close extension",
    6: "close using keyfob/keyswitch",
    7: "scheduled close",
    8: "remote close",
    9: "recent close",
}

SETTINGS = {
    0: "user access code added",
    1: "user access code deleted",
    2: "user access code changed",
    3: "user access code expired",
    4: "user code authority changed",
    5: "authority levels changed",
    6: "schedule changed",
    7: "arming or O/C schedule changed",
    8: "zone added",
    9: "zone deleted",
}

PARTITION = {
    0: "schedule on",
    1: "schedule off",
    2: "latchkey on",
    3: "latchkey off",
    4: "smoke detectors reset",
    5: "valid user access code entered",
    6: "arming level changed",
    7: "alarm reported",
    8: "agent release",
    9: "agent release restoral",
    10: "partition remote access",
    11: "keystroke violation in partition",
    12: "manual force arm",
    13: "auto force arm",
    14: "auto force arm failed",
    15: "arming protest begun",
    16: "arming protest ended",
}

TEST = {
    0: "manual phone test",
    1: "auto phone test",
    2: "auto phone test with existing trouble",
    3: "phone test OK",
    4: "phone test failed",
    5: "user sensor test started",
    6: "user sensor test ended",
    7: "user sensor test completed",
    8: "user sensor test incomplete",
    9: "user sensor test trip",
    10: "installer sensor test started",
    11: "installer sensor test ended",
    12: "installer sensor test completed",
    13: "installer sensor test incomplete",
    14: "installer sensor test trip",
    15: "fire drill started",
}

SYSTEM = {
    0: "bus receiver failure",
    1: "bus antenna tamper",
    2: "main low battery",
    3: "snapcard low battery",
    4: "module low battery",
    5: "main AC failure",
    6: "snapcard AC failure",
    7: "module AC failure",
    8: "auxiliary power failure",
    9: "bus shutdown",
    10: "bus low power mode",
    11: "phone line 1 failure",
    12: "phone line 2 failure",
    13: "remote phone tamper",
    14: "watchdog reset",
    15: "RAM failure",
    16: "flash failure",
    17: "printer error",
    18: "history buffer (almost) full",
    19: "history buffer overflow",
    20: "report buffer overflow",
    21: "bus device failure",
    22: "failure to communicate",
    23: "long range radio trouble",
    24: "module tamper trouble",
    25: "un-enrolled module trouble",
    26: "audio output trouble",
    27: "analog module trouble",
    28: "cell module trouble",
    29: "buddy 1 failure",
    30: "buddy 2 failure",
    31: "buddy 3 failure",
    32: "buddy 4 failure",
    33: "snapcard trouble",
    34: "analog loop short",
    35: "analog loop break",
    36: "analog address 0",
    37: "un-enrolled analog head",
    38: "duplicate analog head",
    39: "analog module initializing",  # 38 and 39 as in concord4-rs; concord232 skips 38
    40: "microphone switch trouble",
    41: "microphone trouble",
    42: "microphone wiring trouble",
    43: "JTECH premise paging trouble",
    44: "voice siren tamper trouble",
    45: "microburst transmit failure",
    46: "microburst transmit disable",
    47: "microburst module failure",
    48: "microburst not in service",
    49: "automation supervisory trouble",
    50: "microburst module initializing",
    51: "printer paper out trouble",
}

CONFIG = {
    0: "program mode entry",
    1: "program mode exit without change",
    2: "program mode exit with change",
    3: "downloader session start",
    4: "downloader session end without change",
    5: "downloader session end with change",
    6: "downloader error",
    7: "downloader connection denied",
    8: "date/time changed",
    9: "module added",
    10: "module deleted",
    11: "speech tokens changed",
    12: "code changed",
    13: "panel first service (cold reset)",
    14: "panel back in service (warm reset)",
    15: "installer code changed",
}

EVENT = {
    0: "callback requested",
    1: "output activity",
    2: "buddy reception",
    3: "buddy transmission request",
    4: "history buffer cleared",
    5: "output on",
    6: "output off",
}

EVENTS = {
    1: ("Alarm", ALARM), 2: ("Alarm cancelled", ALARM), 3: ("Alarm restored", ALARM),
    4: ("Fire trouble", TROUBLE), 5: ("Fire trouble cleared", TROUBLE),
    6: ("Trouble", TROUBLE), 7: ("Trouble cleared", TROUBLE),
    8: ("Bypass", BYPASS), 9: ("Bypass removed", BYPASS),
    10: ("Opening", OPENING), 11: ("Closing", CLOSING), 12: ("Settings change", SETTINGS),
    13: ("Partition event", PARTITION), 14: ("Test", TEST),
    15: ("System trouble", SYSTEM), 16: ("System trouble cleared", SYSTEM),
    17: ("System settings", CONFIG), 18: ("System event", EVENT),
}
SOURCES = {0: "bus device", 1: "local phone", 2: "zone", 3: "system", 4: "remote phone"}
# Alarms meant to be secret from whoever is standing at a screen. The board never reports them to Home Assistant.
SILENT = (16, 23)  # duress, holdup


def name(general, specific):
    if general not in EVENTS:
        return "event type %d.%d" % (general, specific)
    title, detail = EVENTS[general]
    return "%s: %s" % (title, detail.get(specific, "type %d.%d" % (general, specific)))
