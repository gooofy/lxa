#!/usr/bin/env python3
"""Write src/look/default.look from the tables that lxa.rom had before it.

    git archive 29b8278f src/rom | tar -x -C <dir>
    tools/look_from_tables.py <dir>/src/rom > src/look/default.look

The tables were romfont_data.h, lxa_sysi_data.h, the glyphs of cycle gadget
and 26x13 checkbox in lxa_gadtools.c and the pointers in lxa_intuition.c.
Used once; it goes with the artwork that it read.
"""
import os
import re
import sys

NAMES = {0: "DEPTH", 1: "ZOOM", 2: "SIZE", 3: "CLOSE", 5: "SDEPTH", 10: "LEFT", 11: "UP", 12: "RIGHT",
         13: "DOWN", 14: "CHECK", 15: "MX", 16: "MENUCHECK", 17: "AMIGAKEY"}
SIZES = ("med", "low", "hi")
LOOKS = {0: "", 0x10: "-old", 0x20: "-two"}
STATES = ("normal", "selected", "inactive", "disabled")
ROLES = "-BSDFKLT"


def numbers(text):
    return [int(v, 0) for v in re.findall(r"-?\b(?:0x[0-9a-fA-F]+|\d+)", text)]


def table(source, name):
    """all numbers of the initializer of the array name"""
    body = re.search(r"\b%s\[\w*\][^=;]*=\s*\{(.*?)\};" % name, source, re.S).group(1)
    return numbers(re.sub(r"/\*.*?\*/", "", body, flags=re.S))


def records(values, size):
    assert len(values) % size == 0
    return [values[i:i + size] for i in range(0, len(values), size)]


def bits(value, width):
    return "".join("#" if value >> (width - 1 - i) & 1 else "." for i in range(width))


def fonts(source):
    for n in (8, 9):
        f = {k.lower(): int(v) for k, v in re.findall(r"#define TOPAZ%d_(\w+) (\d+)" % n, source)}
        loc, data, mod = table(source, "g_topaz%d_charloc" % n), table(source, "g_topaz%d_chardata" % n), f["modulo"]
        assert (f["lo"], f["hi"], len(loc)) == (32, 255, 225)
        yield ""
        yield "font %d %dx%d baseline %d style %d flags %d boldsmear %d pri %d" % (
            n, f["xsize"], f["ysize"], f["baseline"], f["style"], f["flags"], f["boldsmear"], f["pri"])
        strike = ["".join(bits(b, 8) for b in data[y * mod:(y + 1) * mod]) for y in range(f["ysize"])]
        for i, where in enumerate(loc):
            x, w = where >> 16, where & 0xffff
            yield "glyph %s loc %d %d" % (32 + i if i < 224 else "default", x, w)
            yield from (row[x:x + w] for row in strike)


def images(source):
    pixels, offsets = table(source, "g_sysi_pixels"), table(source, "g_sysi_offsets")

    def art(bitmap, w, h):
        out, p = "", offsets[bitmap]
        while len(out) < w * h:
            out += ROLES[pixels[p] & 7] * (pixels[p] >> 3)
            p += 1
        assert len(out) == w * h
        return [out[y * w:(y + 1) * w] for y in range(h)]

    for which, size, w, h, dx, dy, dw, dh, *states in records(table(source, "g_sysi_entries"), 12):
        yield ""
        for s, bitmap in enumerate(states):
            head = "image %s %s%s %s %dx%d at %d,%d box %dx%d" % (
                NAMES[which], SIZES[size & 3], LOOKS[size & ~3], STATES[s], w, h, dx, dy, dw, dh)
            first = states.index(bitmap)
            if first < s:
                yield "%s same %s" % (head, STATES[first])
            else:
                yield head
                yield from art(bitmap, dw, dh)
    for which, w, h, dx, dy, dw, dh, bitmap in records(table(source, "g_sysi_menu"), 8):
        yield ""
        yield "menu %s %dx%d at %d,%d box %dx%d" % (NAMES[which], w, h, dx, dy, dw, dh)
        yield from art(bitmap, dw, dh)
    yield ""
    body = re.search(r"g_sysi_hmap\[\] = \{(.*?)\n\};", source, re.S).group(1)
    for line in body.strip().splitlines():
        which, size, height, *rows = numbers(line)
        assert len(rows) == height
        yield "rows %s %s %d: %s" % (NAMES[which], SIZES[size], height, " ".join(map(str, rows)))


def shapes(source):
    # gt_draw_cycle_glyph() for its smallest height, 9: x and y of the corners
    body = re.search(r"static void gt_draw_cycle_glyph\(.*?\n\{(.*?)\n\}", source, re.S).group(1)
    art = [["."] * 11 for _ in range(9)]
    for corners in re.findall(r"RectFill\(rp, (.*?)\);", body):
        x0, y0, x1, y1 = (eval(c, {"x": 0, "y": 0, "gh": 9}) for c in corners.split(","))
        for y in range(y0, y1 + 1):
            art[y][x0:x1 + 1] = "#" * (x1 + 1 - x0)
    yield ""
    yield "shape CYCLE 11x9 repeat 6"
    yield from map("".join, art)
    # columns 0 to 23 of rows 1 to 11
    glyph = table(source, "glyph")
    yield ""
    yield "shape CHECK26X13 26x13"
    yield from (bits(row, 24) + ".." for row in [0] + glyph + [0])


def pointers(source):
    for name, array, x, y in (("DEFAULT", "_intuition_default_pointer", -1, 0), ("BUSY", "_intuition_busy_pointer", -6, 0)):
        words = table(source, array)
        words += [0] * (36 - len(words))
        assert len(words) == 36 and not any(words[:2] + words[-2:])
        yield ""
        yield "pointer %s 16 offset %d,%d" % (name, x, y)
        for low, high in records(words[2:-2], 2):
            yield "".join(str((low >> b & 1) + 2 * (high >> b & 1)) for b in range(15, -1, -1))


def main():
    def read(name):
        with open(os.path.join(sys.argv[1], name)) as f:
            return f.read()

    print("LXA-LOOK 1")
    print("source AmigaOS 3.1, read off a running machine")
    for part in (fonts(read("romfont_data.h")), images(read("lxa_sysi_data.h")), shapes(read("lxa_gadtools.c")),
                 pointers(read("lxa_intuition.c"))):
        for line in part:
            print(line)
    print("end")


if __name__ == "__main__":
    main()
