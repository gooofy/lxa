"""lxa's own look (src/look/default.look), and the search for artwork of AmigaOS 3.1
(tools/rdd/artwork.py) with two looks made up here."""

import hashlib
import os
import random
import re
import string
import struct
import sys
import tempfile
import unittest
import zlib
from itertools import combinations

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path[:0] = [os.path.join(ROOT, "tools"), os.path.join(ROOT, "tests", "look")]

import make_other                          # noqa: E402
from rdd import artwork, bundle, captures, pylxa     # noqa: E402

OWN = os.path.join(ROOT, "src", "look", "default.look")
OTHER = os.path.join(ROOT, "tests", "look", "other.look")

HEAD = "LXA-LOOK 1\nsource test\n\nfont 8 8x8 baseline 6 style 0 flags 65 boldsmear 1 pri 10\n"
R = ["..####..", ".##..##.", ".##.....", "..####..", ".....##.", ".##..##.", "..####..", "........"]
Q = [".######.", ".##..##.", "##......", ".#####..", ".....###", ".##..##.", ".#####..", "........"]
POINTER = ["1100000000000000", "1211000000000000", "0122110000000000", "0122221100000000", "0012222200000000", "0012211000000000",
           "0001212100000000", "0001200210000000"]


def look(glyph, pointer):
    return HEAD + "glyph 65\n%s\n\npointer DEFAULT 8 offset -1,0\n%s\nend\n" % ("\n".join(glyph), "\n".join(pointer))


def number(row, digits="#"):
    return int("".join("1" if c in digits else "0" for c in row), 2)


def bold(rows):
    """as Text() draws it with tf_BoldSmear 1: every pixel again one to the right"""
    return ["".join("#" if "#" in two else "." for two in zip(r + ".", "." + r)) for r in rows]


def enclosed(rows):
    """how many clear pixels have no way out to the sides, up or down"""
    width = len(rows[0]) + 2
    rows = ["." * width] + ["." + r + "." for r in rows] + ["." * width]
    outside, todo = set(), [(0, 0)]
    while todo:
        y, x = todo.pop()
        if 0 <= y < len(rows) and 0 <= x < width and rows[y][x] == "." and (y, x) not in outside:
            outside.add((y, x))
            todo += [(y + 1, x), (y - 1, x), (y, x + 1), (y, x - 1)]
    return sum(r.count(".") for r in rows) - len(outside)


class OwnLookTest(unittest.TestCase):
    def test_both_looks_are_whole(self):
        """They have all that SaveLook saves on 3.1: all states, rows and menu sizes."""
        for path in (OWN, OTHER):
            pylxa.check_look(path, whole=True)
            keys = artwork.parse(path)
            self.assertEqual(len([k for k in keys if k[0] == "menu"]), 48, path)

    def test_what_is_missing_is_noticed(self):
        with open(OWN) as f:
            text = f.read()
        for what in ("menu MENUCHECK", "rows ZOOM", "shape CYCLE", "image SIZE hi", "pointer BUSY"):
            at = text.index("\n" + what) + 1
            end = re.compile(r"^(menu|rows|shape|image|pointer|end)", re.M).search(text, at + 1).start()
            with tempfile.NamedTemporaryFile("w", suffix=".look") as f:
                f.write(text[:at] + text[end:])
                f.flush()
                with self.assertRaises(pylxa.LookError, msg=what):
                    pylxa.check_look(f.name, whole=True)

    def test_topaz_8_is_in_the_order_of_its_characters(self):
        place = {k[2]: int(line.split()[3]) for k, (line, _) in artwork.parse(OWN).items() if k[:2] == ("glyph", 8)}
        order = [str(c) for c in list(range(32, 128)) + list(range(161, 256))] + ["default"]
        self.assertEqual([place.pop(c) for c in order], list(range(0, 8 * 192, 8)))
        self.assertEqual(place.pop("160"), 0)
        self.assertEqual(place, {str(c): 8 * 191 for c in range(128, 160)}, "128 to 159 have the default glyph")

    def test_topaz_8_in_bold(self):
        """Letters and digits stay different, and a digit with a space inside keeps two pixels of it: a zero
        with one looks like a block.  Only the 4 closes, whose space is one pixel in normal text."""
        look = artwork.parse(OWN)
        glyphs = {c: look["glyph", 8, str(ord(c))][1] for c in string.ascii_letters + string.digits}
        alike = [a + b for a, b in combinations(glyphs, 2) if glyphs[a] != glyphs[b] and bold(glyphs[a]) == bold(glyphs[b])]
        self.assertEqual(alike, [])
        closed = [c for c in string.digits if enclosed(glyphs[c]) and enclosed(bold(glyphs[c])) < 2]
        self.assertEqual(closed, ["4"])

    def test_other_look_is_made_from_the_own_one(self):
        with open(OWN) as own, open(OTHER) as other:
            self.assertEqual(make_other.other(own.read()), other.read(), "run tests/look/make_other.py")

    def test_everything_is_different_in_the_other_look(self):
        same = artwork.equal(artwork.parse(OWN), artwork.parse(OTHER))
        self.assertEqual(sorted(same), [("glyph", size, c) for size in (8, 9) for c in ("160", "32")])


class FinderTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix="rdd-artwork-")
        cls.addClassCleanup(cls.tmp.cleanup)
        paths = []
        for name, glyph, pointer in (("theirs", R, POINTER), ("ours", Q, [r[::-1] for r in POINTER])):
            paths.append(os.path.join(cls.tmp.name, name + ".look"))
            with open(paths[-1], "w") as f:
                f.write(look(glyph, pointer))
        cls.finder = artwork.Finder(*paths)

    def found(self, data, name="x.txt"):
        path = os.path.join(self.tmp.name, name)
        with open(path, "wb") as f:
            f.write(data if isinstance(data, bytes) else data.encode("ascii"))
        return sorted(self.finder.in_file(path))

    def test_rows_of_characters(self):
        for on, off, sep in (("#", ".", ""), ("1", "0", ""), ("3", "0", ""), ("o", ".", ""), ("#", ".", " ")):
            rows = [sep.join(on if c == "#" else off for c in r) for r in R]
            self.assertEqual(self.found("glyph\n" + "\n".join("  " + r + sep + off * 4 for r in rows) + "\nend\n"), ["glyph 8 65"])

    def test_numbers(self):
        rows = [number(r) for r in R]
        for text in (", ".join("0x%02x" % v for v in rows), ",\n".join("0x%02x" % v for v in rows), "".join("%02x" % v for v in rows),
                     "\n".join("%02x ff" % v for v in rows), " ".join(map(str, rows)), "$" + " $".join("%04X" % (v << 8) for v in rows)):
            self.assertEqual(self.found("static x[] = {\n %s\n};\n" % text), ["glyph 8 65"], text)

    def test_the_words_of_a_pointer(self):
        words = [number(r, on) for r in POINTER for on in ("13", "23")]
        self.assertEqual(self.found("UWORD p[] = {\n%s };" % "\n".join("0x%04x, 0x%04x," % p for p in zip(words[::2], words[1::2]))),
                         ["pointer DEFAULT"])

    def test_bytes(self):
        self.assertEqual(self.found(b"\0\0xyz" + bytes(number(r) for r in R) + b"abc", "x.bin"), ["glyph 8 65"])

    def test_the_packed_original(self):
        paths = [os.path.join(self.tmp.name, n + ".look") for n in ("theirs", "ours")]
        finder = artwork.Finder(*paths, packed=(bytes(range(100)), bytes(range(50))))
        self.assertEqual(finder.in_bytes(b"\0" * 20 + bytes(range(60, 80)) + b"\0" * 20), {"runs, strike or planes": 9})
        self.assertEqual(finder.in_bytes(b"\0" * 20 + bytes(range(10, 45)) + b"\0" * 20), {})

    def test_a_picture(self):
        for glyph, want in ((R, ["glyph 8 65"]), (Q, [])):
            pens = bytearray(40 * 20)
            for y, row in enumerate(glyph):
                for x, c in enumerate(row):
                    pens[(y + 5) * 40 + x + 13] = 2 if c == "#" else 0
            path = os.path.join(self.tmp.name, "x.png")
            bundle.write_palette_png(path, 40, 20, [[0, 0, 0], [9, 9, 9], [255, 255, 255]], bytes(pens))
            self.assertEqual(sorted(self.finder.in_file(path)), want)

    def test_what_is_not_the_original(self):
        for text in ("\n".join(Q), "\n".join(r[::-1] for r in POINTER), "\n".join(R[:5]), "|---|----|\n" * 9,
                     "\n".join("#" * n + "." * (9 - n) for n in range(1, 9))):
            self.assertEqual(self.found(text), [], text)

    def test_what_is_plain(self):
        """The shape decides, not how few different rows it has."""
        e, f, h = ["####", "#...", "###.", "#...", "####"], ["####", "#...", "###.", "#...", "#..."], ["#..#", "#..#", "####", "#..#", "#..#"]
        for shape in (e, f, h, R[:7]):
            self.assertFalse(artwork._plain(shape), shape)
        for shape in (["#..#"] * 5, ["####", "#..#", "#..#", "####"], ["#...", "#...", "####"], ["...#", "..#.", ".#..", "#..."],
                      ["#...", "##..", "###.", "####"], ["#...", "##..", "##..", "####"], ["####"]):
            self.assertTrue(artwork._plain(shape), shape)

    def test_a_picture_that_is_not_readable_is_reported(self):
        """In words of its own: nobody knows whether it has artwork of AmigaOS 3.1."""
        path = os.path.join(self.tmp.name, "x.png")
        with open(path, "wb") as f:
            f.write(b"no picture")
        found = artwork.search(self.finder, [path])
        self.assertEqual(artwork.sentence(found[path]), "the picture is no PNG, so it was not searched")
        self.assertEqual(artwork.sentence({"glyph 8 65": 2}), "has artwork of AmigaOS 3.1: glyph 8 65 (2)")

    def test_exceptions(self):
        """An exception is for one file at one place, for as long as it is needed."""
        with tempfile.TemporaryDirectory(prefix="rdd-artwork-") as tmp:
            def write(name, rows):
                path = os.path.join(tmp, name)
                with open(path, "wb") as f:
                    f.write(png([r.replace("#", "1").replace(".", "0") for r in rows], 3, 8))
                with open(path, "rb") as f:
                    return path, hashlib.sha256(f.read()).hexdigest()

            def problems(exceptions):
                paths = [os.path.join(tmp, n) for n in sorted(os.listdir(tmp))]
                left = artwork.without_exceptions(artwork.search(self.finder, paths), exceptions, tmp)
                return {os.path.basename(p): artwork.sentence(found) for p, found in left.items()}

            has = "has artwork of AmigaOS 3.1: glyph 8 65 (1)"
            _, sha256 = write("a.png", R)
            self.assertEqual(problems({}), {"a.png": has})
            self.assertEqual(problems({"a.png": sha256}), {})
            write("b.png", R)                       # the same picture under another name
            self.assertEqual(problems({"a.png": sha256}), {"b.png": has})
            write("b.png", Q)
            _, changed = write("a.png", R + R)      # another picture under this name
            self.assertRegex(problems({"a.png": sha256})["a.png"], "^in EXCEPTIONS as another file: .* enter %s; it has artwork" % changed)
            _, clean = write("a.png", Q)            # it needs none any more
            for value in (sha256, clean):
                self.assertEqual(problems({"a.png": value}), {"a.png": "in EXCEPTIONS, but nothing is found in it"})
            os.remove(os.path.join(tmp, "a.png"))
            self.assertEqual(problems({"a.png": sha256}), {"a.png": "in EXCEPTIONS, but there is no such file"})

    def test_the_exceptions_are_these(self):
        """Each was decided by a person; the pictures are the ones that were looked at."""
        self.assertEqual(list(artwork.EXCEPTIONS), ["doc/apps/ProTracker4.1.png", "doc/apps/SysInfo.png"])
        for name, sha256 in artwork.EXCEPTIONS.items():
            with open(os.path.join(ROOT, name), "rb") as f:
                self.assertEqual(hashlib.sha256(f.read()).hexdigest(), sha256, name)

    def test_a_line_over_one_letter(self):
        """One hit of a glyph that differs from lxa's in up to 3 pixels is none, two are."""
        with tempfile.TemporaryDirectory(prefix="rdd-artwork-") as tmp:
            near = [R[0], R[1], "###....."] + R[3:]
            paths = [os.path.join(tmp, n) for n in ("a.look", "b.look")]
            for path, glyph in zip(paths, (R, near)):
                with open(path, "w") as f:
                    f.write(look(glyph, POINTER))
            finder, path = artwork.Finder(*paths), os.path.join(tmp, "x.png")
            for times, want in ((1, {}), (2, {"glyph 8 65": 2})):
                with open(path, "wb") as f:
                    f.write(png([(("." + r) * times).replace("#", "1").replace(".", "0") for r in R], 3, 8))
                self.assertEqual(finder.in_file(path), want)

    def test_what_is_the_same_in_two_looks(self):
        a = {("glyph", 8, "65"): ("", R), ("glyph", 8, "66"): ("", R), ("image", "X", "med", "normal"): ("", ["SS", "BD"])}
        b = dict(a)
        b["glyph", 8, "66"] = ("", Q)
        self.assertEqual(artwork.equal(a, b), {("glyph", 8, "65"): 24, ("image", "X", "med", "normal"): 3})


def made_up_look(seed):
    """A look file with two fonts and images of random pixels, in the form of SaveLook"""
    rnd = random.Random(seed)
    out = ["LXA-LOOK 1", "source test", ""]
    for size, width in ((8, 8), (9, 10)):
        out.append("font %d %dx%d baseline 6 style 0 flags 65 boldsmear 1 pri 0" % (size, width, size))
        for i in range(40):
            rows = ["".join(rnd.choice("#.") for _ in range(width)) for _ in range(size)]
            if i % 4 == 0:                      # few different rows, like an E or an F
                rows = [rows[0], rows[1], rows[1], rows[0], rows[1], rows[1], rows[0], rows[1], rows[1]][:size]
            out += ["glyph %d loc %d %d" % (65 + i, i * width, width)] + rows
    for i, (w, h) in enumerate(((26, 11), (18, 10), (24, 11), (13, 11))):
        out.append("image MADE%d med normal %dx%d at 0,0 box %dx%d" % (i, w, h, w, h))
        out += ["".join(rnd.choice("BSDK") for _ in range(w)) for _ in range(h)]
    out.append("pointer DEFAULT 16 offset -1,0")
    out += ["".join(rnd.choice("0123") for _ in range(16)) for _ in range(16)]
    return "\n".join(out + ["end", ""])


def png(rows, kind, bits, sx=1, sy=1, filters=(0,)):
    """A PNG of rows of 0 and 1; `kind` and `bits` are those of the format"""
    colors = {0: (b"\0", b"\xff"), 2: (b"\x10\x20\x30", b"\xf0\x20\x30"), 3: (b"\0", b"\1"), 4: (b"\0\xff", b"\xc0\xff"),
              6: (b"\0\0\0\xff", b"\xff\0\0\xff")}[kind]
    rows = ["".join(c * sx for c in r) for r in rows for _ in range(sy)]
    raw, above = b"", None
    for y, row in enumerate(rows):
        if bits < 8:
            digits = "".join(format((int(c) * ((1 << bits) - 1) if kind == 0 else int(c)), "0%db" % bits) for c in row)
            digits += "0" * (-len(digits) % 8)
            line, n = bytes(int(digits[i:i + 8], 2) for i in range(0, len(digits), 8)), 1
        else:
            line, n = b"".join(colors[int(c)] for c in row), len(colors[0])
        f, above = filters[y % len(filters)], above or bytes(len(line))
        a, c = bytes(n) + line[:-n], bytes(n) + above[:-n]

        def paeth(i):
            p = a[i] + above[i] - c[i]
            return min((abs(p - a[i]), 0, a[i]), (abs(p - above[i]), 1, above[i]), (abs(p - c[i]), 2, c[i]))[2]
        guess = {0: lambda i: 0, 1: lambda i: a[i], 2: lambda i: above[i], 3: lambda i: (a[i] + above[i]) // 2, 4: paeth}[f]
        raw += bytes([f]) + bytes((v - guess(i)) & 255 for i, v in enumerate(line))
        above = line

    def part(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))
    palette = part(b"PLTE", b"\x10\x20\x30\xff\xff\xff") if kind == 3 else b""
    return (b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", len(rows[0]), len(rows), bits, kind, 0, 0, 0)) + palette
            + part(b"IDAT", zlib.compress(raw)) + part(b"IEND", b""))


class Forms:
    """The forms in which the artwork of a look was, or could be, in the repository.  self.theirs and self.ours
    are look files; each form has all that is to be found, and the same form of the other look has nothing."""

    def looks(self):
        """(finder, the look to find, the other one), once for the class"""
        cls = type(self)
        if "finder" not in cls.__dict__:
            cls.finder = artwork.Finder(self.theirs, self.ours)
            cls.parsed = artwork.parse(self.theirs), artwork.parse(self.ours)
        return cls.finder, cls.parsed[0], cls.parsed[1]

    def glyphs(self, look, size):
        """[(place, width, rows), ...]"""
        out, x = [], 0
        for key, (line, rows) in look.items():
            if key[:2] == ("glyph", size):
                x = int(line.split()[3]) if len(line.split()) > 3 else x
                out.append((x, len(rows[0]), rows))
                x += len(rows[0])
        return out

    def searched(self, kind, size=None):
        """the names of what is searched, without those of the same shape"""
        want = {name for name in self.looks()[0].shapes.values() if name.split()[0] == kind}
        return {n for n in want if size is None or n.split()[1] == str(size)}

    def look_in(self, name, data):
        with tempfile.TemporaryDirectory(prefix="rdd-artwork-") as tmp:
            path = os.path.join(tmp, name)
            with open(path, "wb") as f:
                f.write(data if isinstance(data, bytes) else data.encode("ascii"))
            return self.finder.in_file(path)

    def check(self, name, make, want, both=True):
        finder, theirs, ours = self.looks()
        self.assertTrue(want)
        found = self.look_in(name, make(theirs))
        self.assertEqual(sorted(want - set(found)), [], "%s: not found" % name)
        if both:
            self.assertEqual(self.look_in(name, make(ours)), {}, "%s: found in lxa's" % name)

    def strike(self, look, size):
        """(modulo, bytes) of a font as it is in memory"""
        glyphs = self.glyphs(look, size)
        modulo = (max(loc + w for loc, w, _ in glyphs) + 15) // 16 * 2
        rows = [["0"] * (modulo * 8) for _ in range(size)]
        for loc, w, glyph in glyphs:
            for y, row in enumerate(glyph):
                rows[y][loc:loc + w] = row.replace("#", "1").replace(".", "0")
        return modulo, int("".join(map("".join, rows)), 2).to_bytes(modulo * size, "big")

    def test_the_strike_of_a_font_in_a_header(self):
        for size in (8, 9):
            for digits, form in ((1, "0x%02x"), (1, "%d"), (2, "0x%04x"), (4, "0x%08lx"), (2, "$%04x")):
                def header(look):
                    data = self.strike(look, size)[1]
                    data += bytes(-len(data) % digits)
                    n = [form % int.from_bytes(data[i:i + digits], "big") for i in range(0, len(data), digits)]
                    lines = [", ".join(n[i:i + 16]) for i in range(0, len(n), 16)]
                    if form[0] == "$":
                        return "strike:\n" + "".join("    dc.w %s\n" % r.replace(" ", "") for r in lines) + "    even\n"
                    return "#define MODULO 1\n/* %d rows */\nstatic const UBYTE g_data[] = {\n    %s\n};\n" % (size, ",\n    ".join(lines))
                with self.subTest(size=size, form=form):
                    self.check("strike.h", header, self.searched("glyph", size))

    def test_the_strike_of_a_font_in_a_program(self):
        for size in (8, 9):
            self.check("strike.bin", lambda look: b"\0abc" + self.strike(look, size)[1] + b"\0xyz", {"runs, strike or planes"})

    def test_the_planes_of_a_pointer_in_a_file(self):
        """As the Pointer editor of the preferences saves them: all rows of one plane, then those of the other.
        Each plane is found alone, too."""
        for pens in (("13", "23"), ("13",), ("23",)):
            def planes(look):
                data = b"FORM\0\0"
                for key, (_, rows) in look.items():
                    if key[0] == "pointer":
                        data += b"".join(number(r, on).to_bytes(len(r) // 8, "big") for on in pens for r in rows) + b"\0PNTR"
                return data
            self.check("pointer.prefs", planes, {"runs, strike or planes"})

    def test_images_as_runs(self):
        def table(look, form, end):
            lines = []
            for key, (_, rows) in look.items():
                if key[0] == "image" and rows:
                    data = artwork.runs(rows)
                    lines.append("    " + "".join(form % v for v in data) + end)
            return "static const UBYTE g_pixels[] = {\n%s\n};\n" % "\n".join(lines)
        for form, end in (("%d, ", ""), ("0x%02x,", ""), ("%d, ", "/* an image */")):
            self.check("runs.h", lambda look: table(look, form, end), {"runs, strike or planes"})

    def test_the_output_of_a_probe(self):
        """Pixels of a rastport, two glyphs of two colors beside each other, as many probes print them"""
        for size in (8, 9):
            for sep in ("", " "):
                def output(look):
                    out = []
                    for i, (_, _, rows) in enumerate(self.glyphs(look, size)):
                        out.append("-- letter %d" % i)
                        for r in rows:
                            r = r.replace("#", "3").replace(".", "2") + "0" * 7 + r.replace("#", "1").replace(".", "0") + "0" * 5
                            out.append("  " + sep.join(r))
                    return "\n".join(out) + "\n"
                self.check("probe.ref.out", output, self.searched("glyph", size))

    def picture(self, look):
        """rows of 0 and 1 with all glyphs"""
        rows = ["0" * 330]
        for size in (8, 9):
            glyphs = [g[2] for g in self.glyphs(look, size)]
            for i in range(0, len(glyphs), 30):
                for y in range(size):
                    rows.append("".join(g[y] + "." for g in glyphs[i:i + 30]).replace("#", "1").replace(".", "0").ljust(330, "0"))
                rows.append("0" * 330)
        return rows

    def test_pictures(self):
        formats = [(3, 8), (3, 4), (3, 2), (3, 1), (0, 8), (0, 1), (0, 2), (2, 8), (6, 8), (4, 8)]
        for n, (kind, bits) in enumerate(formats):
            for sx, sy in ((1, 1), (2, 2), (1, 2)):
                with self.subTest(kind=kind, bits=bits, sx=sx, sy=sy):
                    filters = (0,) if bits < 8 else (0, 1, 2, 3, 4)
                    self.check("x.png", lambda look: png(self.picture(look), kind, bits, sx, sy, filters), self.searched("glyph"), n == 0)

    def test_all_that_differs_is_searched(self):
        """But for what is plain (lines, frames, an L, triangles, a ring), named here, and what one of lxa's glyphs has in it, too"""
        finder, theirs, ours = self.looks()
        masks = {tuple(artwork._trim(m)) for m in finder.shapes}

        def in_own(shape):
            """with empty rows below: an X has a ^ in it, and an empty line below it"""
            w, h = len(shape[0]), len(shape)
            for key, (_, rows) in ours.items():
                rows = rows + ["." * len(rows[0])] * len(rows) if key[0] == "glyph" else []
                if any([r[x:x + w] for r in rows[y:y + h]] == shape for y in range(len(rows) - h + 1) for x in range(len(rows[0]) - w + 1)):
                    return True
            return False
        left = {8: "", 9: "", "image": set()}
        for key, (_, rows) in theirs.items():
            if not rows or ours.get(key, (0, 0))[1] == rows or key[0] not in ("glyph", "image"):
                continue
            shape = artwork._trim(rows)
            if key[0] == "image":
                if not any(tuple(m) in masks for m in artwork._masks(key, rows)):
                    left["image"].add(key[1])
            elif artwork.pixels(rows) > artwork.MIN_GLYPH and tuple(shape) not in masks:
                if artwork._plain(shape):
                    left[key[1]] += chr(int(key[2])) if key[2].isdigit() else ""
                else:
                    self.assertTrue(in_own(shape), "%s is not searched" % (key,))
        self.assertEqual(left, self.plain)


class MadeUpFormsTest(Forms, unittest.TestCase):
    plain = {8: "", 9: "", "image": set()}

    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory(prefix="rdd-artwork-")
        cls.addClassCleanup(tmp.cleanup)
        cls.theirs, cls.ours = (os.path.join(tmp.name, n) for n in ("theirs.look", "ours.look"))
        for path, seed in ((cls.theirs, 1), (cls.ours, 2)):
            with open(path, "w") as f:
                f.write(made_up_look(seed))


@unittest.skipIf(captures.no_original_look(), captures.no_original_look())
class OriginalFormsTest(Forms, unittest.TestCase):
    """The same with the look of AmigaOS 3.1; what is made from it stays in a temporary directory."""
    no_glyph = "".join(map(chr, range(128, 160)))           # they have the default glyph, a frame
    plain = {8: "/[\\]l|" + no_glyph, 9: "/L[\\]l|" + no_glyph, "image": {"DEPTH", "MX"}}
    ours = OWN

    @classmethod
    def setUpClass(cls):
        cls.theirs = captures.original_look()


@unittest.skipIf(captures.no_original_look(), captures.no_original_look())
class DocumentTest(unittest.TestCase):
    def test_the_numbers_of_equal_glyphs(self):
        """doc/third-party-code.md has those that the check prints."""
        numbers = artwork.glyph_numbers(artwork.parse(captures.original_look()), artwork.parse(OWN))
        (same8, of8, near8), (same9, of9, near9) = numbers[8], numbers[9]
        self.assertEqual(of8, of9)
        with open(os.path.join(ROOT, "doc", "third-party-code.md")) as f:
            text = " ".join(f.read().split())
        self.assertIn("of %d glyphs each, %d of topaz 8 and %d of topaz 9 are the same, and %d and %d more differ in one to three pixels"
                      % (of8, same8, same9, near8, near9), text)


class UnreadableTest(unittest.TestCase):
    def test_a_picture_that_cannot_be_decoded_is_no_empty_one(self):
        good = png(["0110", "1001"], 3, 8)
        interlaced = good[:28] + b"\1" + good[29:]
        for data in (b"GIF89a", b"", good[:40], good.replace(b"IDAT", b"IDAX"), interlaced):
            with tempfile.NamedTemporaryFile(suffix=".png") as f:
                f.write(data)
                f.flush()
                with self.assertRaises(artwork.Unreadable):
                    artwork.read_png(f.name)


if __name__ == "__main__":
    unittest.main()
