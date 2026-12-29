#!/usr/bin/env python3
"""Write scale.mod, the module of the ProTracker scenarios.

    python3 make_module.py <file>

A module of four tracks in ProTracker's own format ("M.K."), with four
instruments that are computed here, so nobody else's music or sounds are
needed.  The tune is a scale with a bass and drums; its second pattern uses
the effects that change what Paula plays in the middle of a note: arpeggio,
slides, vibrato, volume slide, sample offset, cut and retrigger.
"""

import struct
import sys

NOTES = {n: p for n, p in zip(
    [name + octave for octave in "123" for name in ("C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-")],
    [856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453,
     428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226,
     214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113])}


def triangle(length, top):
    quarter = length // 4
    return [(i if i < quarter else 2 * quarter - i if i < 3 * quarter else i - 4 * quarter) * top // quarter
            for i in range(length)]


def noise(length, top):
    """decaying, from a shift register"""
    out, state = [], 0x5A5A
    for i in range(length):
        for _ in range(8):
            state = (state >> 1) ^ (0xB400 if state & 1 else 0)
        out.append(((state & 0xFF) - 128) * top * (length - i) // (128 * length))
    return out


def drum(length, top):
    """a square that gets slower and quieter; the first word stays silent"""
    out, phase, step = [0, 0], 0, 2000
    while len(out) < length:
        phase += step
        step = max(150, step - 2)
        out.append((top if phase & 0x8000 else -top) * (length - len(out)) // length)
    return out


# name, samples, volume, repeat start and length in bytes (2: no loop)
INSTRUMENTS = [
    ("lead: triangle", triangle(32, 100), 48, 0, 32),
    ("bass: square", [90] * 32 + [-90] * 32, 40, 0, 64),
    ("drum", drum(2400, 110), 64, 0, 2),
    ("hiss", noise(1600, 80), 32, 0, 2),
]


def cell(note=None, instrument=0, effect=0):
    period = NOTES[note] if note else 0
    return bytes([(instrument & 0xF0) | period >> 8, period & 0xFF, (instrument & 15) << 4 | effect >> 8, effect & 0xFF])


def pattern(cells):
    """{(row, track): cell} -> 1024 bytes"""
    return b"".join(cells.get((row, track), cell()) for row in range(64) for track in range(4))


def tune():
    scale = ["C-2", "D-2", "E-2", "F-2", "G-2", "A-2", "B-2", "C-3"]
    first, second = {}, {}
    for i in range(16):
        first[i * 4, 0] = cell(scale[i] if i < 8 else scale[15 - i], 1)
        first[i * 4, 1] = cell(("C-1", "G-1", "F-1", "G-1")[i // 2 % 4], 2) if i % 2 == 0 else cell()
        first[i * 4, 2] = cell("C-2", 3) if i % 2 == 0 else cell("C-3", 4)
    first[0, 3] = cell(effect=0xF06)
    for row, note, instrument, effect in (
            (0, "C-2", 1, 0x047), (4, None, 0, 0x037), (8, "E-2", 1, 0x102), (12, None, 0, 0x204),
            (16, "G-2", 1, 0x486), (20, None, 0, 0x400), (24, "C-3", 1, 0xA04), (28, "C-3", 1, 0xC20),
            (32, "C-2", 1, 0x000), (33, "C-3", 0, 0x308), (34, None, 0, 0x300), (40, "A-2", 1, 0xEC3)):
        second[row, 0] = cell(note, instrument, effect)
    for row in range(0, 48, 8):
        second[row, 1] = cell("C-1" if row % 16 else "G-1", 2, 0xC18 if row % 16 else 0)
        second[row, 2] = cell("C-2", 3, 0x904 if row == 16 else 0)
        second[row + 4, 3] = cell("C-3", 4, 0xE93 if row == 24 else 0)
    second[47, 3] = cell(effect=0xD00)
    return [pattern(first), pattern(second)]


def module():
    out = b"scale of lxa".ljust(20, b"\0")
    for i in range(31):
        name, samples, volume, start, repeat = INSTRUMENTS[i] if i < len(INSTRUMENTS) else ("", [], 0, 0, 2)
        out += name.encode().ljust(22, b"\0") + struct.pack(">HBBHH", len(samples) // 2, 0, volume, start // 2, repeat // 2)
    patterns = tune()
    out += bytes([len(patterns), 127]) + bytes(range(len(patterns))).ljust(128, b"\0") + b"M.K." + b"".join(patterns)
    return out + b"".join(struct.pack("%db" % len(s), *s) for _, s, _, _, _ in INSTRUMENTS)


if __name__ == "__main__":
    with open(sys.argv[1], "wb") as f:
        f.write(module())
