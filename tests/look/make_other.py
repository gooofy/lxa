#!/usr/bin/env python3
"""Makes other.look, a second look for tests, from lxa's own:  python3 tests/look/make_other.py

A test that passes with both does not depend on what lxa looks like (LXA_TEST_LOOK).
The rule: everything has its size and place in src/look/default.look, and

- of a glyph the middle one of the rows that have pixels is the other way round between its
  first and its last column (on both, too, when nothing lies between them).  So letters end
  where they did, and the characters that are empty (space, 160) stay so.
- of an image, menu image or shape every second pixel of the middle row is another one, but for
  two at each side: shadow (or shine, where it was shadow); in a shape on instead of off or off
  instead of on.  So what a gadget has in common with the window's border stays right.
- a pointer is mirrored within its width, and its pens 1 and 3 are exchanged.
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OWN = os.path.join(ROOT, "src", "look", "default.look")
OTHER = os.path.join(ROOT, "tests", "look", "other.look")
FLIP = {"#": ".", ".": "#"}


def glyph(rows):
    ink = [i for i, r in enumerate(rows) if "#" in r]
    if not ink:
        return rows
    first, last = min(r.index("#") for r in rows if "#" in r), max(r.rfind("#") for r in rows)
    if last - first > 1:
        first, last = first + 1, last - 1
    mid = (ink[0] + ink[-1]) // 2
    row = "".join(FLIP[c] if first <= x <= last else c for x, c in enumerate(rows[mid]))
    return rows[:mid] + [row] + rows[mid + 1:]


def image(rows):
    mid = len(rows) // 2
    row = list(rows[mid])
    for x in range(2, len(row) - 2, 2):
        row[x] = FLIP.get(row[x]) or ("S" if row[x] == "D" else "D")
    return rows[:mid] + ["".join(row)] + rows[mid + 1:]


def pointer(rows):
    width = max(len(r.rstrip("0")) for r in rows)
    return [r[:width][::-1].translate(str.maketrans("13", "31")) + r[width:] for r in rows]


def other(text):
    lines, out, height, change = text.split("\n"), [], 0, None
    i = 0
    while i < len(lines):
        line, i = lines[i], i + 1
        words = line.split()
        n = 0
        if line.startswith("# lxa's own artwork"):
            line = "# Made by make_other.py, which says how, from\n" + line
        elif line.startswith("source "):
            line = "source a look for tests"
        elif line.startswith("font "):
            height = int(words[1])
        elif line.startswith("glyph "):
            n, change = height, glyph
        elif line.startswith("pointer "):
            n, change = int(words[2]), pointer
        elif re.match("(image|menu|shape) ", line) and "same" not in words:
            size = words[2] if words[0] == "shape" else words[words.index("box") + 1]
            n, change = int(size.split("x")[1]), image
        out.append(line)
        if n:
            out += change(lines[i:i + n])
            i += n
    return "\n".join(out)


if __name__ == "__main__":
    with open(OWN) as f:
        made = other(f.read())
    with open(OTHER, "w") as f:
        f.write(made)
