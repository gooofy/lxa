#!/usr/bin/env python3
"""Write garden.iff, the picture that the AmigaWriter scenarios put into a
letter: a flower, drawn here and nobody's artwork.

    python3 tests/scenarios/workflows/data/make_garden.py tests/scenarios/workflows/data/garden.iff
"""
import math
import struct
import sys

W, H, PLANES = 144, 144, 3
PALETTE = [(170, 170, 170), (0, 0, 0), (255, 255, 255), (102, 136, 187),
           (238, 68, 68), (85, 221, 85), (0, 68, 221), (238, 158, 0)]
GREY, BLACK, WHITE, SKY, RED, GREEN, BLUE, YELLOW = range(8)


def pen(x, y):
    if x in (0, W - 1) or y in (0, H - 1):
        return BLACK
    dx, dy = x - 72, y - 54
    r, a = math.hypot(dx, dy), math.atan2(dy, dx)
    petal = 26 + 16 * math.cos(6 * a)
    if r < 11:
        return YELLOW
    if r < petal:
        return WHITE if r > petal - 2 or r < 13 else RED
    ground = 122 + 5 * math.sin(x / 17)
    if abs(dx + 5 * math.sin(y / 14)) < 2.5 and y > 60:
        return BLACK if y > ground else GREEN
    for side in (-1, 1):                    # two leaves
        lx, ly = side * dx - 21, y - 104 + side * 4
        if (lx / 19) ** 2 + ((ly + lx / 3) / 6) ** 2 < 1:
            return GREEN
    if y > ground:
        return GREEN if (x + y) % 2 else BLACK
    return SKY if (x + y) % 2 or y > 80 else BLUE


def chunk(name, data):
    return name + struct.pack(">I", len(data)) + data + b"\0" * (len(data) & 1)


def main():
    body = bytearray()
    for y in range(H):
        row = [pen(x, y) for x in range(W)]
        for p in range(PLANES):
            for x in range(0, W, 16):
                word = 0
                for c in row[x:x + 16]:
                    word = word << 1 | c >> p & 1
                body += struct.pack(">H", word)
    bmhd = struct.pack(">HHhhBBBBHBBhh", W, H, 0, 0, PLANES, 0, 0, 0, 0, 1, 1, W, H)
    form = b"ILBM" + chunk(b"BMHD", bmhd) + chunk(b"CMAP", bytes(sum(PALETTE, ()))) + chunk(b"BODY", bytes(body))
    with open(sys.argv[1], "wb") as f:
        f.write(chunk(b"FORM", form))


if __name__ == "__main__":
    main()
