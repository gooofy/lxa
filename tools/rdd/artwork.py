"""Tells whether files have the fonts, images and pointers of AmigaOS 3.1 (Phase 294).

    python3 -m rdd.artwork [--build DIR]        the CTest own_look_check

lxa has artwork of its own (src/look/default.look).  The original is with the private captures
(captures.original_look()); without it there is nothing to compare with (exit code 77).
The check: no glyph, image or pointer of lxa's own look is the original's but for those in
EQUAL, and `Finder` finds none of the others in the files of this repository, which are the
source archive, or in an installation, but for the files in EXCEPTIONS.  It looks for them

- in text: rows of characters, one a pixel, with and without spaces between them; numbers in
  hexadecimal or decimal, each a row of a shape or of several side by side, or the strike of a font;
- in the numbers of a text and in any other file: a font's strike, whose rows are far from each
  other, and images as runs of pixels, as lxa packs them (src/rom/lxa_look.h), the same bytes as in
  the packed original (mklook), glyphs with their rows one below the other, and the planes of a
  pointer, each with its rows after each other, as the Pointer editor of the preferences saves them;
- in pictures (PNG of any kind): pixels of one color, also doubled in both directions or only
  downward.  A picture that cannot be read is a problem, too.

It does not find

- what is compressed, what is only similar, and one or a few rows of a shape: that a probe's output
  shows nothing of 3.1's look is up to `rdd suite-ref --lint`;
- shapes of fewer than MIN_PIXELS pixels, which turn up anywhere, and what _plain() and _masks()
  call plain; test_artwork.py names what of 3.1's that is;
- in a picture of the Workbench with its usual pens, the close gadget of an active window (CLOSE normal
  and disabled, in the new look selected, too: boxes in each other) and the selected MX button (a
  ring with a dot).  Each color of them is plain; the search knows only the shape that two colors
  have together, which shows where both have the same pen;
- a pointer in a file that is not text whose planes alternate word by word, as in the data for a
  sprite and for SetPointer().  In the numbers of a text it finds that.
"""

import argparse
import concurrent.futures
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile
import zlib

from rdd import captures

ROOT = captures.ROOT

MIN_PIXELS = 13
ROLES = "-BSDFKLT"


def parse(path):
    """{(kind, name...): (first line, rows)} of a look file, with "same" states resolved;
    a line without a picture has no rows"""
    out, font = {}, None
    with open(path, encoding="ascii") as f:
        lines = f.read().split("\n")
    i = 0
    while i < len(lines):
        line, i = lines[i], i + 1
        words = line.split()
        if not words or line.startswith("#") or words[0] in ("LXA-LOOK", "source", "end"):
            continue
        kind, height, rows = words[0], 0, None
        if kind == "font":
            font = int(words[1])
            key = (kind, font)
        elif kind == "glyph":
            key, height = (kind, font, words[1]), font
        elif kind == "image":
            key = (kind, words[1], words[2], words[3])
            if "same" in words:
                rows = out[key[:3] + (words[-1],)][1]
            else:
                height = int(words[words.index("box") + 1].split("x")[1])
        elif kind == "menu":
            key, height = (kind, words[1], words[2]), int(words[words.index("box") + 1].split("x")[1])
        elif kind == "rows":
            key = (kind, words[1], words[2], int(words[3].rstrip(":")))
        elif kind == "shape":
            key, height = (kind, words[1]), int(words[2].split("x")[1])
        elif kind == "pointer":
            key, height = (kind, words[1]), int(words[2])
        else:
            raise ValueError("%s: line %d: %s" % (path, i, line))
        if height:
            rows, i = lines[i:i + height], i + height
        out[key] = (line, rows or [])
    return out


def pixels(rows):
    """how many pixels of a glyph or shape are set"""
    return sum(row.count("#") for row in rows)


def _trim(mask):
    """without empty rows and columns around it"""
    rows = [i for i, r in enumerate(mask) if "#" in r]
    if not rows:
        return []
    mask = mask[rows[0]:rows[-1] + 1]
    a, b = min(r.index("#") for r in mask if "#" in r), max(r.rfind("#") for r in mask)
    return [r[a:b + 1] for r in mask]


def _plain(mask):
    """Whether it is what anything may have: one or more parallel lines, a frame, an area with no more
    than 8 corners (an L, a line with a foot, a box in a box), a slanted line, a triangle or stairs"""
    if not mask or len(set(mask)) == 1 or _corners(mask) <= 8:
        return True
    sides = [(m.start(1), m.end(1)) for m in (re.fullmatch(r"\.*(#+)\.*", r) for r in mask) if m]
    if len(sides) < len(mask):
        return False
    left, right = zip(*sides)
    if len({(b[0] - a[0], b[1] - a[1]) for a, b in zip(sides, sides[1:])}) == 1:
        return True
    return any(len(set(straight)) == 1 and list(other) in (sorted(other), sorted(other, reverse=True))
               for straight, other in ((left, right), (right, left)))


def _corners(mask):
    """How many corners the areas of a shape have: a box 4, an L 6, a box with a box in it 8"""
    empty = ["." * (len(mask[0]) + 2)]
    rows, n = empty + ["." + r + "." for r in mask] + empty, 0
    for above, below in zip(rows, rows[1:]):
        for four in zip(above, above[1:], below, below[1:]):
            n += {1: 1, 2: 2 * (four[0] == four[3]), 3: 1}.get(four.count("#"), 0)
    return n


def _masks(key, rows):
    """The shapes to look for in one picture: rows of # and ."""
    if key[0] in ("glyph", "shape"):
        return [rows] if not _plain(_trim(rows) or rows) else []
    if key[0] == "pointer":
        rows = [r for r in rows if r.strip("0")]
        width = max(len(r.rstrip("0")) for r in rows)
        rows, pens = [r[:width] for r in rows], ("1", "2", "3", "13", "23")         # the last ones are its planes
    else:       # of an image what is inside of its frame
        rows = [r[2:-2] for r in rows[1:-1]] if key[0] == "image" else rows
        pens = list(ROLES[1:]) + [a + b for a in ROLES[1:] for b in ROLES[1:] if a < b]
    masks = [_trim(["".join("#" if c in pen else "." for c in r) for r in rows]) for pen in pens]
    # nor a box or a ring with its corners cut off: programs draw radio buttons like that (PageStream)
    return [m for m in masks if not _plain(m) and not (m == m[::-1] and m == [r[::-1] for r in m])]


def shapes(look):
    """{rows as a tuple: name} of a parsed look"""
    out = {}
    for key, (_, rows) in look.items():
        if rows:
            for mask in _masks(key, rows):
                if pixels(mask) >= MIN_PIXELS and any("." in r for r in mask):
                    out.setdefault(tuple(mask), " ".join(map(str, key)))
    return out


WINDOW = 12         # so many bytes of the original are not there by chance


def _windows(data):
    """the parts of WINDOW bytes, but for those with few different ones"""
    parts = (data[i:i + WINDOW] for i in range(len(data) - WINDOW + 1))
    return {w for w in parts if len(set(w)) > WINDOW // 2}


def runs(rows):
    """An image as lxa packs it (src/rom/lxa_look.h): (length << 3) | role, from one row to the next"""
    out = []
    for m in re.finditer(r"(.)\1{0,30}", "".join(rows)):
        out.append(len(m.group()) << 3 | ROLES.index(m.group(1)))
    return bytes(out)


def strikes(look):
    """The bytes of each font of a parsed look, as they are in memory: first the first row of all glyphs"""
    fonts = {}
    for key, (line, rows) in look.items():
        if key[0] == "glyph":
            glyphs = fonts.setdefault(key[1], [])           # without "loc" they are one after the other
            words, last = line.split(), glyphs[-1] if glyphs else (0, [""])
            glyphs.append((int(words[3]) if len(words) > 3 else last[0] + len(last[1][0]), rows))
    out = []
    for size, glyphs in fonts.items():
        modulo = (max(x + len(rows[0]) for x, rows in glyphs) + 15) // 16 * 2
        for y in range(size):
            bits = 0
            for x, rows in glyphs:
                bits |= number(rows[y]) << (modulo * 8 - x - len(rows[y]))
            out.append(bits.to_bytes(modulo, "big"))
    return out


def planes(look):
    """The two planes of each pointer of a parsed look: pens 1 and 3 have a bit in the first, 2 and 3 in the second"""
    return [b"".join(number(re.sub("[%s]" % pens, "#", r).translate(str.maketrans("0123", "....")))
                     .to_bytes(len(r) // 8, "big") for r in rows)
            for key, (_, rows) in look.items() if key[0] == "pointer" for pens in ("13", "23")]


def number(row):
    return int(row.replace("#", "1").replace(".", "0"), 2)


def _tree(shapes):
    """A decision tree of [(mask, name), ...] of one size: (x, y, those with this pixel set, those without),
    and in the end (name, [(x, y, is it set), ...]) with all pixels.  What shapes have in common is asked once."""
    if len(shapes) == 1:
        mask, name = shapes[0]
        on, off = ([(x, y, c) for y, r in enumerate(mask) for x, d in enumerate(r) if (d == "#") == c] for c in (True, False))
        n = min(len(on), len(off))          # a set and a clear one in turn, so that an area of one color is out at once
        return name, [cell for pair in zip(on, off) for cell in pair] + on[n:] + off[n:]
    width, half = len(shapes[0][0][0]), len(shapes) / 2
    x, y = min(((x, y) for y in range(len(shapes[0][0])) for x in range(width)),
               key=lambda at: abs(sum(mask[at[1]][at[0]] == "#" for mask, _ in shapes) - half))
    parts = [[s for s in shapes if (s[0][y][x] == "#") == c] for c in (True, False)]
    return (x, y) + tuple(_tree(part) for part in parts)


def _find(tree, places, on, off, across, down, found):
    """Adds how often each shape of a tree is there: `places` has a bit for each place where one may begin,
    `on` and `off` where a pixel is set or clear, the next one is `across` bits on and the next row `down`"""
    if len(tree) == 2:
        for x, y, c in tree[1]:
            places &= (on if c else off) >> (y * down + x * across)
            if not places:
                return
        found[tree[0]] = found.get(tree[0], 0) + bin(places).count("1")
        return
    x, y, with_it, without = tree
    for bits, part in ((on, with_it), (off, without)):
        rest = places & bits >> (y * down + x * across)
        if rest:
            _find(part, rest, on, off, across, down, found)


class Unreadable(Exception):
    """a picture that cannot be decoded"""


def read_png(path):
    """(width, height, a number for each pixel's color as bytes): all PNGs but interlaced ones.  The
    254 most frequent colors have a number of their own; 0 is for all others."""
    try:
        with open(path, "rb") as f:
            data = f.read()
        if data[:8] != b"\x89PNG\r\n\x1a\n":
            raise Unreadable("is no PNG")
        pos, packed = 8, b""
        while pos < len(data):
            n, tag = struct.unpack(">I4s", data[pos:pos + 8])
            if tag == b"IHDR":
                width, height, bits, kind, _, _, interlaced = struct.unpack(">IIBBBBB", data[pos + 8:pos + 21])
            elif tag == b"IDAT":
                packed += data[pos + 8:pos + 8 + n]
            pos += 12 + n
        if interlaced:
            raise Unreadable("is interlaced")
        size = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[kind] * bits          # bits of a pixel
        stride, raw = (width * size + 7) // 8, zlib.decompress(packed)
        if bits not in (1, 2, 4, 8, 16) or len(raw) != height * (stride + 1) or not width * height:
            raise Unreadable("has another size than it says")
        lines, above = [], bytes(stride)
        for y in range(height):
            at = y * (stride + 1)
            above = _unfilter(raw[at], raw[at + 1:at + 1 + stride], above, max(1, size // 8))
            lines.append(above)
    except (OSError, KeyError, UnboundLocalError, struct.error, zlib.error, ValueError, IndexError) as e:
        raise Unreadable("cannot be read: %r" % e) from e
    if size < 8:
        digits = {1: 1, 2: 2, 4: 4}[size]
        table = [bytes(b >> (8 - digits * (i + 1)) & (1 << digits) - 1 for i in range(8 // digits)) for b in range(256)]
        colors = [c for line in lines for c in b"".join(table[b] for b in line)[:width]]
    elif size == 8:
        colors = b"".join(lines)
    else:
        n = size // 8
        colors = [line[i:i + n] for line in lines for i in range(0, stride, n)]
    count = {}
    for c in colors:
        count[c] = count.get(c, 0) + 1
    number = {c: i for i, c in enumerate(sorted(count, key=count.get, reverse=True)[:254], 1)}
    return width, height, bytes(number.get(c, 0) for c in colors)


def _unfilter(kind, line, above, n):
    if kind == 0:
        return line
    if kind == 2:
        return bytes((a + b) & 255 for a, b in zip(line, above))
    if kind not in (1, 3, 4):
        raise Unreadable("has a line with filter %d" % kind)
    out = bytearray(line)
    for i in range(len(out)):
        a, b, c = (out[i - n], above[i], above[i - n]) if i >= n else (0, above[i], 0)
        if kind == 4:
            pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
            a = a if pa <= pb and pa <= pc else b if pb <= pc else c
        out[i] = (out[i] + (a if kind != 3 else (a + b) // 2)) & 255
    return bytes(out)


class Finder:
    """`original` and `own` are look files; `packed` are the two as mklook writes them, or None."""

    def __init__(self, original, own, packed=None):
        self.columns = {}               # rows of a shape 8 pixels wide as bytes: name
        self.windows = set()            # what only the original has, see _windows()
        self.trees, self.heights = [], []
        looks = parse(original), parse(own)
        theirs, ours = map(shapes, looks)
        self.similar = {" ".join(map(str, key)) for key, n in differences(*looks).items() if n <= SIMILAR}
        known = {tuple(_trim(mask)) for mask in ours}           # an "f" of 8 pixels has the shape of one of 10
        self.shapes = {mask: name for mask, name in theirs.items() if tuple(_trim(mask)) not in known}
        with open(own, encoding="ascii") as f:                  # nor what is in a larger one of lxa's
            self.trees = self._trees({mask: mask for mask in self.shapes})
            shared = set(self.in_text(f.read()))
        for (kind, *_), (_, rows) in looks[1].items():          # an X has a ^ below its middle, if nothing follows
            if kind == "glyph":
                shared |= set(self.in_text("\n".join(rows + ["." * len(rows[0])] * len(rows))))
        self.shapes = {mask: name for mask, name in self.shapes.items() if mask not in shared}
        for mask, name in self.shapes.items():
            if len(mask[0]) == 8:
                self.columns.setdefault(bytes(map(number, mask)), name)
        self.heights = sorted({len(mask) for mask, name in self.shapes.items() if name.startswith("glyph")})
        self.trees = self._trees(self.shapes)
        known = set()
        for look, windows, data in ((looks[0], self.windows, packed and packed[0]), (looks[1], known, packed and packed[1])):
            for part in strikes(look) + [runs(rows) for key, (_, rows) in look.items() if rows and key[0] == "image"] + planes(look) + [data or b""]:
                windows |= _windows(part)
        self.windows -= known

    @staticmethod
    def _trees(shapes):
        """[(size, least, tree), ...]: in each shape of this size at least so many pixels have one to their right, which
        single pixels of smoothed letters have not"""
        sizes = {}
        for mask, name in shapes.items():
            sizes.setdefault((len(mask[0]), len(mask)), []).append((mask, name))
        return [(size, min(sum(a == b == "#" for r in mask for a, b in zip(r, r[1:])) for mask, _ in several), _tree(several))
                for size, several in sizes.items()]

    # -- pictures of characters or pens -------------------------------------------------
    def in_grid(self, width, cells, scales=((1, 1),), first=None):
        """{name: number} of the shapes in rows of `width` cells (bytes), or only of those that begin in the
        first `first` rows and columns; a space is never a pixel"""
        found = {}
        whole, backward = (1 << len(cells)) - 1, cells[::-1]
        places = whole if first is None else int(("0" * (width - first) + "1" * first) * min(first, len(cells) // width), 2)
        for c in sorted(set(cells) - {32}):
            if cells.count(c) < MIN_PIXELS:
                continue
            bits = int(backward.translate(b"0" * c + b"1" + b"0" * (255 - c)), 2)
            for sx, sy in scales:
                on, off = bits, whole ^ bits
                if sx > 1:
                    on, off = on & on >> 1, off & off >> 1
                if sy > 1:
                    on, off = on & on >> width, off & off >> width
                pairs = bin(on & on >> sx).count("1")
                for (w, h), least, tree in self.trees:
                    if pairs >= least and w * sx <= width and h * sy * width <= len(cells):
                        _find(tree, places, on, off, sx, sy * width, found)
        return found

    def in_picture(self, path):
        width, height, colors = read_png(path)
        # in tiles, which overlap by the largest shape at twice its size: most have only a few of the colors
        found, wide, high = {}, *(2 * max((size[i] for size, _, _ in self.trees), default=0) for i in (0, 1))
        colors = colors.replace(b" ", b"\xff")                  # 32 is no pixel, see in_grid(); no color has 255
        rows = [colors[i:i + width] for i in range(0, width * height, width)]
        for y in range(0, height, TILE):
            for x in range(0, width, TILE):
                tile = b"".join(r[x:x + TILE + wide].ljust(TILE + wide) for r in rows[y:y + TILE + high])
                for name, n in self.in_grid(TILE + wide, tile, ((1, 1), (2, 2), (1, 2)), TILE).items():
                    found[name] = found.get(name, 0) + n
        # a line over one of lxa's letters makes the original's of a similar one: once is no find
        return {} if sum(found.values()) == 1 and set(found) <= self.similar else found

    def in_bytes(self, data):
        found = {name: data.count(rows) for rows, name in self.columns.items() if rows in data}
        n = len(_windows(data) & self.windows)
        return dict(found, **{"runs, strike or planes": n}) if n else found

    # -- text ----------------------------------------------------------------------------
    def in_text(self, text):
        found = {}

        def add(more):
            for name, n in more.items():
                found[name] = found.get(name, 0) + n

        for block in _blocks(text):
            width = max(map(len, block)) + 1
            add(self.in_grid(width, "".join(r.ljust(width) for r in block).encode("latin-1")))
        for rows in _number_rows(text):
            width = max(map(len, rows)) + 1
            add(self.in_grid(width, "".join(r.ljust(width) for r in rows).replace("0", " ").encode("ascii")))
        for data in _arrays(text):
            add(self.in_bytes(data))
            for height in self.heights:             # a strike: so many rows of all its glyphs
                if len(data) % height < 4 and len(data) >= 4 * height:        # filled up to a long word
                    modulo = len(data) // height
                    cells = bin(int.from_bytes(b"\1" + data[:modulo * height], "big"))[3:].replace("0", " ")
                    add(self.in_grid(modulo * 8, cells.encode("ascii")))
        return found

    # -- files ---------------------------------------------------------------------------
    def in_file(self, path):
        """{name: number}, or why a picture was not searched"""
        if path.lower().endswith(captures.PICTURE):
            try:
                return self.in_picture(path)
            except Unreadable as e:
                return "the picture %s, so it was not searched" % e
        with open(path, "rb") as f:
            data = f.read()
        return self.in_bytes(data) if b"\0" in data else self.in_text(data.decode("latin-1"))


ROW = re.compile(r"(?<!\S)(?:[^\s]{7,}|[^\s](?: [^\s]){6,})(?!\S)")


def _is_row(line):
    return any(len(set(m.group())) <= 7 for m in ROW.finditer(line))


def _blocks(text, least=5):
    """the parts of a text that may be pictures: `least` lines after each other with a word of few different characters"""
    block = []
    for line in text.split("\n") + [""]:
        if _is_row(line):
            block.append(line)
            continue
        if len(block) >= least:
            yield block
            if any(re.search(r"\S \S \S \S", r) for r in block):
                yield [re.sub(r"(?<=\S) (?=\S)", "", r) for r in block]
        block = []


COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*|(?<=\s)(?:dc\.[bwl]|\.(?:byte|word|long|short))(?=\s)", re.S)
ARRAY = re.compile(r"(?<![\w.$])(?:0x|\$)?[0-9a-fA-F]+[uUlL]*(?:[\s,]+(?:0x|\$)?[0-9a-fA-F]+[uUlL]*(?![\w.]))+")
NUMBER = re.compile(r"(?<![\w.#])(?:0x|\$)?([0-9a-fA-F]+)(?![\w.])")
DECIMAL = re.compile(r"(?<![\w.#])(\d{1,3})(?![\w.])")


def _arrays(text):
    """The bytes of each array of numbers in a text, high byte first: what is between braces, or in successive lines"""
    text = COMMENT.sub(" ", text)
    for m in ARRAY.finditer(text):
        numbers = re.findall(r"(0x|\$)?([0-9a-fA-F]+)[uUlL]*", m.group())
        if len(numbers) < 2 * WINDOW // 4:
            continue
        hexadecimal = numbers[0][0] or any(re.search("[a-fA-F]", n) for _, n in numbers)
        digits = max(len(n) for _, n in numbers)
        try:
            if hexadecimal:
                size = max(1, (digits + 1) // 2)
                yield b"".join(int(n, 16).to_bytes(size, "big") for _, n in numbers)
            else:
                yield bytes(int(n) for _, n in numbers)
        except (ValueError, OverflowError):
            continue


def _bits(digits):
    return bin(int("1" + digits, 16))[3:]


def _number_rows(text, least=5):
    """Pictures as numbers: lists of rows of 0 and 1"""
    lines, whole = [], {}
    for line in text.split("\n") + [""]:
        numbers = [n for n in NUMBER.findall(line) if len(n) % 2 == 0]
        # one below the other: all numbers of a line are one row of pixels
        if numbers:
            lines.append("".join(map(_bits, numbers)))
        else:
            if len(lines) >= least:
                yield lines
            lines = []
        # beside each other: each is a row; so are the bytes of a long one
        for n in numbers:
            whole.setdefault(len(n), []).append(_bits(n))
        if len(numbers) == 1 and len(numbers[0]) >= 2 * least:
            yield [_bits(numbers[0][i:i + 2]) for i in range(0, len(numbers[0]), 2)]
    whole[0] = [bin(256 + int(n))[3:] for n in DECIMAL.findall(text) if int(n) < 256]
    for rows in whole.values():
        for step in (1, 2):             # an image with two planes, or a pointer, has them in turn
            for first in range(step):
                if len(rows[first::step]) >= least:
                    yield rows[first::step]


# -- the check -----------------------------------------------------------------------------

# Glyphs of more than MIN_GLYPH and images of more than MIN_IMAGE pixels that are the same in both
# looks.  lxa's glyphs were entered by hand, as rows of pixels in a script, with stems two pixels wide;
# nothing was read from the original font.  Some came out like the original's all the same: these, the
# smaller ones that the check counts, and more that differ in one to SIMILAR pixels.  The glyphs were
# chosen one by one on 2026-12-31 with these numbers known.  One of more than MIN_GLYPH pixels that is
# not named here must not become the same.
MIN_GLYPH, MIN_IMAGE = 12, 40
SIMILAR = 3         # so many different pixels make a glyph a similar one
TILE = 128          # so large are the parts of a picture that are searched at once
PROCESSES = 8       # as the CTest says
EQUAL = {("glyph", 8, str(ord(c))) for c in "*+8BDHILOTUabdhknopquvz\xae\xc0\xc1\xc4\xcc\xcd\xcf"
                                            "\xd0\xd2\xd3\xd9\xda\xdc\xe0\xe1\xe4\xf4\xfb\xfe"}
EQUAL |= {("glyph", 9, str(ord(c))) for c in "#*+=TX"}
# an empty box of the same size with a raised frame, as frameiclass draws it
EQUAL |= {("image", "CHECK", size + look, state)
          for size in ("med", "low", "hi") for look in ("", "-old", "-two") for state in ("normal", "inactive", "disabled")}

# Pictures of the original look that are still to be taken anew: none (Phase 294)
TO_DO = ()

# Files of the repository that may have what the search finds: {path: sha256}.  Each is entered by hand,
# after a look at it, with its reason; another file at the path, or the same one elsewhere, is a problem.
# - ProTracker4.1.png: the letters found are the program's.  It has them in its own data and draws them
#   itself, whatever lxa's look is; they are not lxa's artwork.  That its picture is shown was decided
#   on 2026-12-31.  Its mouse pointer, of which the same is true, is out of the picture.
# - SysInfo.png: the letters of its labels are the program's, which draws them without Text(), whatever
#   lxa's look is.  Decided on 2027-01-02.
EXCEPTIONS = {"doc/apps/ProTracker4.1.png": "25591afb4f191407cfccc777ec42f04ccdfbfcd1b7c7a31f6a4129ea1d8bd425",
              "doc/apps/SysInfo.png": "0e4be3fa9e23dca18c56c387069f950158c68d91408cce0720d436090ce5d1b5"}


def differences(original, own):
    """{key of a glyph: how many of its pixels differ} in two parsed looks"""
    out = {}
    for key, (_, rows) in own.items():
        theirs = original.get(key, (None, None))[1]
        if key[0] == "glyph" and theirs and [len(r) for r in theirs] == [len(r) for r in rows]:
            out[key] = sum(a != b for a, b in zip("".join(rows), "".join(theirs)))
    return out


def glyph_numbers(original, own):
    """{font: (how many of its glyphs are the original's, of how many, how many more are similar)}.  An empty
    glyph and those that have the picture of the default glyph are not counted."""
    out, different = {}, differences(original, own)
    for font in sorted({key[1] for key in different}):
        default = own["glyph", font, "default"][1]
        glyphs = [n for key, n in different.items() if key[1] == font and pixels(own[key][1]) and own[key][1] != default]
        out[font] = glyphs.count(0), len(glyphs), sum(0 < n <= SIMILAR for n in glyphs)
    return out


def glyph_counts(original, own):
    """These numbers, a line for each font"""
    return ["topaz %d: %d of %d glyphs are the same as those of AmigaOS 3.1, %d more differ in 1 to %d pixels" % ((font,) + n + (SIMILAR,))
            for font, n in glyph_numbers(original, own).items()]


def equal(original, own):
    """What is the same in two parsed looks: {key: number of pixels}"""
    out = {}
    for key, (_, rows) in own.items():
        theirs = original.get(key)
        if theirs and rows and theirs[1] == rows:
            out[key] = sum(len(re.sub("[-.0B]", "", r)) for r in rows)
    return out


def repository_files(root=ROOT):
    """The files that git has or would get; of an unpacked source archive all but build
    directories and the pictures that the tests leave behind"""
    try:
        out = subprocess.run(["git", "-C", root, "ls-files", "-z", "--cached", "--others", "--exclude-standard"],
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=True).stdout
        names = sorted(set(filter(None, os.fsdecode(out).split("\0"))))
    except (OSError, subprocess.CalledProcessError):
        names = [os.path.relpath(p, root) for p in files_below(root)]
        names = [n for n in names if not n.startswith(("build", "screenshots/lxa-tests/"))]
    return [n for n in names if os.path.isfile(os.path.join(root, n)) and not os.path.islink(os.path.join(root, n))]


def files_below(top):
    return sorted(os.path.join(d, n) for d, _, names in os.walk(top) for n in names if not os.path.islink(os.path.join(d, n)))


def search(finder, paths):
    """{path: what it has, or why it was not searched}, see sentence()"""
    with concurrent.futures.ProcessPoolExecutor(PROCESSES) as pool:
        return {p: found for p, found in zip(paths, pool.map(finder.in_file, paths, chunksize=8)) if found}


def without_exceptions(found, exceptions, root=ROOT):
    """What search() found but for the exceptions, and a sentence about each of these that does not hold"""
    left = dict(found)
    for name, sha256 in sorted(exceptions.items()):
        path = os.path.join(root, name)
        if not os.path.isfile(path):
            left[path] = "in EXCEPTIONS, but there is no such file"
            continue
        with open(path, "rb") as f:
            now = hashlib.sha256(f.read()).hexdigest()
        if path not in found:
            left[path] = "in EXCEPTIONS, but nothing is found in it"
        elif now != sha256:
            left[path] = "in EXCEPTIONS as another file: look at it, then enter %s; it %s" % (now, sentence(found[path]))
        else:
            del left[path]
    return left


def sentence(found):
    """What in_file() says about a file, in words"""
    if isinstance(found, str):
        return found
    return "has artwork of AmigaOS 3.1: %s" % ", ".join("%s (%d)" % kv for kv in list(found.items())[:8])


def main(argv=None):
    ap = argparse.ArgumentParser(prog="rdd.artwork")
    ap.add_argument("--build", default=os.path.join(ROOT, "build"))
    a = ap.parse_args(argv)
    problem = captures.no_original_look()
    if problem:
        print("SKIP: %s" % problem)
        return 77
    own, original = os.path.join(ROOT, "src", "look", "default.look"), captures.original_look()
    bad = 0
    same = equal(parse(original), parse(own))
    for key, n in sorted(same.items(), key=str):
        if n > (MIN_GLYPH if key[0] == "glyph" else MIN_IMAGE) and key not in EQUAL:
            print("FAIL %s: is that of AmigaOS 3.1 (%d pixels)" % (" ".join(map(str, key)), n))
            bad += 1
    for key in sorted(EQUAL - set(same), key=str):
        print("FAIL %s: in EQUAL, but not the same" % " ".join(map(str, key)))
        bad += 1
    print("\n".join(glyph_counts(parse(original), parse(own))))
    with tempfile.TemporaryDirectory(prefix="rdd-artwork-") as tmp:
        packed = []
        for n, path in enumerate((original, own)):
            out = os.path.join(tmp, "%d.bin" % n)          # LXA_LOOK_SIZE bytes
            subprocess.run([os.path.join(a.build, "target", "rom", "mklook"), path, out, "22528"], check=True)
            with open(out, "rb") as f:
                packed.append(f.read())
        finder = Finder(original, own, packed)
        if not finder.in_bytes(b"\0" + packed[0]) or not finder.in_file(original):
            raise RuntimeError("the search does not find the original itself")
        inst = os.path.join(tmp, "installation")
        # not --prefix: a part of the installation goes to the configured one all the same
        subprocess.run(["cmake", "--install", a.build], check=True, stdout=subprocess.DEVNULL, env=dict(os.environ, DESTDIR=inst))
        names = [n for n in repository_files() if not n.startswith(TO_DO)]
        installed = files_below(inst)
        found_in = search(finder, [os.path.join(ROOT, n) for n in names] + installed)
        for path, found in without_exceptions(found_in, EXCEPTIONS).items():
            print("FAIL %s: %s" % (path[len(inst if path in installed else ROOT) + 1:], sentence(found)))
            bad += 1
    print("%d of %d pictures of the two looks are the same (%d of them named in EQUAL); %d files of the repository and %d of an "
          "installation searched; %d problems" % (len(same), len(parse(own)), len(EQUAL), len(names), len(installed), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
