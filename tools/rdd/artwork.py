"""Tells whether files have the fonts, images and pointers of AmigaOS 3.1 (Phase 294).

    python3 -m rdd.artwork [--build DIR]        the CTest own_look_check

lxa has artwork of its own (src/look/default.look).  The original is with the private captures
(captures.original_look()); without it there is nothing to compare with (exit code 77).
The check: no glyph, image or pointer of lxa's own look is the original's but for those in
EQUAL, and `Finder` finds none of the others in the files of this repository, which are the
source archive, or in an installation.  It looks for them

- in text: rows of characters, one a pixel, with and without spaces between them; numbers in
  hexadecimal or decimal, each a row of a shape or of several side by side;
- in any other file: the same bytes as in the packed original (mklook), and glyphs with their
  rows one below the other;
- in pictures (PNG with a palette): pixels of one pen.

It does not find what is compressed, nor pixels written as runs or checksums.  Shapes of fewer
than MIN_PIXELS pixels are left out, because they turn up anywhere, and so are lines, boxes and
triangles.
"""

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
import tempfile

from rdd import bundle, captures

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
    """Whether it is only lines, boxes or a triangle, which anything may have"""
    if len(set(mask)) < 4:
        return True
    runs = [re.fullmatch(r"(\.*)(#+)\.*", r) for r in mask]
    if not all(runs):
        return False
    sides = [(m.start(2), m.end(2)) for m in runs]
    steps = {(b[0] - a[0], b[1] - a[1]) for a, b in zip(sides, sides[1:])}
    return len(steps) == 1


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
    return [m for m in masks if not _plain(m)]


def shapes(look):
    """{rows as a tuple: name} of a parsed look"""
    out = {}
    for key, (_, rows) in look.items():
        if rows:
            for mask in _masks(key, rows):
                if pixels(mask) >= MIN_PIXELS and any("." in r for r in mask):
                    out.setdefault(tuple(mask), " ".join(map(str, key)))
    return out


def _windows(data):
    return (data[i:i + WINDOW] for i in range(len(data) - WINDOW + 1))


def _find(width, bits, whole, mask):
    """How often mask is in a picture of `width`: `bits` has bit y * width + x for each set pixel"""
    found = None
    clear = whole ^ bits
    # the set pixels first: most shapes are out soon
    for want, field in (("#", bits), (".", clear)):
        for y, row in enumerate(mask):
            for x, c in enumerate(row):
                if c == want:
                    here = field >> (y * width + x)
                    found = here if found is None else found & here
            if not found:
                return 0
    return bin(found).count("1")


WINDOW = 12         # so many bytes of the packed original are not there by chance


class Finder:
    """`original` and `own` are look files; `packed` are the two as mklook writes them, or None."""

    def __init__(self, original, own, packed=None):
        theirs, ours = shapes(parse(original)), shapes(parse(own))
        known = {tuple(_trim(mask)) for mask in ours}           # an "f" of 8 pixels has the shape of one of 10
        self.shapes = {mask: name for mask, name in theirs.items() if tuple(_trim(mask)) not in known}
        with open(own, encoding="ascii") as f:                  # nor what is in a larger one of lxa's
            for mask in list(self.shapes):
                self.shapes[mask] = (self.shapes[mask], mask)
            shared = set(self.in_text(f.read()))
        self.shapes = {mask: name for mask, (name, _) in self.shapes.items() if (name, mask) not in shared}
        self.columns = {}               # rows of a shape 8 pixels wide as bytes: name
        for mask, name in self.shapes.items():
            if len(mask[0]) == 8:
                self.columns.setdefault(bytes(int(r.replace("#", "1").replace(".", "0"), 2) for r in mask), name)
        self.windows = set()
        if packed:
            self.windows = {w for w in _windows(packed[0]) if len(set(w)) > WINDOW // 2} - set(_windows(packed[1]))

    # -- pictures of characters or pens -------------------------------------------------
    def in_grid(self, width, cells, least=MIN_PIXELS):
        """{name: number} of the shapes in rows of `width` cells (a string)"""
        found = {}
        whole = (1 << len(cells)) - 1
        for c in sorted(set(cells) - {" "}):
            if cells.count(c) < least:
                continue
            bits = int("".join("1" if d == c else "0" for d in reversed(cells)), 2)
            for mask, name in self.shapes.items():
                if len(mask[0]) <= width and len(mask) * width <= len(cells):
                    n = _find(width, bits, whole, mask)
                    if n:
                        found[name] = found.get(name, 0) + n
        return found

    def in_picture(self, path):
        width, height, pens = bundle.read_palette_png(path)
        return self.in_grid(width, pens.decode("latin-1"))

    def in_bytes(self, data):
        found = {name: data.count(rows) for rows, name in self.columns.items() if rows in data}
        n = sum(w in self.windows for w in _windows(data)) if self.windows else 0
        return dict(found, packed=n) if n else found

    # -- text ----------------------------------------------------------------------------
    def in_text(self, text):
        found = {}

        def add(more):
            for name, n in more.items():
                found[name] = found.get(name, 0) + n

        for block in _blocks(text):
            width = max(map(len, block)) + 1
            add(self.in_grid(width, "".join(r.ljust(width) for r in block)))
        for rows in _number_rows(text):
            width = max(map(len, rows)) + 1
            add(self.in_grid(width, "".join(r.ljust(width) for r in rows).replace("0", " ")))
        return found


    # -- files ---------------------------------------------------------------------------
    def in_file(self, path):
        if path.endswith(captures.PICTURE):
            return self.in_picture(path)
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


NUMBER = re.compile(r"(?<![\w.#])(?:0x|\$)?([0-9a-fA-F]+)(?![\w.])")
DECIMAL = re.compile(r"(?<![\w.#])(\d{1,3})(?![\w.])")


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
# looks.  lxa's were drawn without the originals.
MIN_GLYPH, MIN_IMAGE = 12, 40
STEMS = "stems two pixels wide, a cell of 8 by 8 with an empty row and column: nothing else is left for this letter"
STEMS_9 = "stems two pixels wide and one row of space: nothing else is left for this character"
EQUAL = {("glyph", 8, str(ord(c))): STEMS for c in "$()*+028?BDGHILMOTUVW[]abdhknopquvz{}\xae\xb1\xbf\xc0\xc1\xc4\xcc\xcd\xcf"
                                                      "\xd0\xd2\xd3\xd9\xda\xdc\xe0\xe1\xe4\xf4\xfb\xfe"}
EQUAL.update({("glyph", 9, str(ord(c))): STEMS_9 for c in "#*+=TXv"})
EQUAL.update({("image", "CHECK", size + look, state): "an empty box of the same size with a raised frame, as frameiclass draws it"
              for size in ("med", "low", "hi") for look in ("", "-old", "-two") for state in ("normal", "inactive", "disabled")})

# Pictures of the original look that are taken anew before the release (Phase 294)
TO_DO = ("doc/desktop.png", "doc/apps/")


def equal(original, own):
    """What is the same in two parsed looks: {key: number of pixels}"""
    out = {}
    for key, (_, rows) in own.items():
        theirs = original.get(key)
        if theirs and rows and theirs[1] == rows:
            out[key] = sum(len(re.sub("[-.0B]", "", r)) for r in rows)
    return out


def repository_files(root=ROOT):
    """The files that git has or would get; of an unpacked source archive all but build directories"""
    try:
        out = subprocess.run(["git", "-C", root, "ls-files", "-z", "--cached", "--others", "--exclude-standard"],
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=True).stdout
        names = sorted(set(filter(None, os.fsdecode(out).split("\0"))))
    except (OSError, subprocess.CalledProcessError):
        names = [os.path.relpath(p, root) for p in files_below(root)]
        names = [n for n in names if not n.startswith("build")]
    return [n for n in names if os.path.isfile(os.path.join(root, n)) and not os.path.islink(os.path.join(root, n))]


def files_below(top):
    return sorted(os.path.join(d, n) for d, _, names in os.walk(top) for n in names if not os.path.islink(os.path.join(d, n)))


def search(finder, paths):
    """{path: what it has}"""
    with concurrent.futures.ProcessPoolExecutor(4) as pool:
        return {p: found for p, found in zip(paths, pool.map(finder.in_file, paths, chunksize=32)) if found}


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
    for key in sorted(set(EQUAL) - set(same), key=str):
        print("FAIL %s: in EQUAL, but not the same" % " ".join(map(str, key)))
        bad += 1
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
        # tests/pictures: each has a test that lxa's own look looks like that
        names = [n for n in repository_files() if not n.startswith(TO_DO) and not re.match(r"tests/pictures/.*\.png$", n)]
        installed = files_below(inst)
        for path, found in search(finder, [os.path.join(ROOT, n) for n in names] + installed).items():
            print("FAIL %s: has artwork of AmigaOS 3.1: %s" % (path[len(inst if path in installed else ROOT) + 1:],
                                                              ", ".join("%s (%d)" % kv for kv in list(found.items())[:8])))
            bad += 1
    print("%d of %d pictures of the two looks are the same (%d of them named in EQUAL); %d files of the repository and %d of an "
          "installation searched; %d problems" % (len(same), len(parse(own)), len(EQUAL), len(names), len(installed), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
