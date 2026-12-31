"""lxa's own look (src/look/default.look), and the search for artwork of AmigaOS 3.1
(tools/rdd/artwork.py) with two looks made up here."""

import os
import re
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path[:0] = [os.path.join(ROOT, "tools"), os.path.join(ROOT, "tests", "look")]

import make_other                          # noqa: E402
from rdd import artwork, bundle, pylxa     # noqa: E402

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
        self.assertEqual(finder.in_bytes(b"\0" * 20 + bytes(range(60, 80)) + b"\0" * 20), {"packed": 9})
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

    def test_what_is_the_same_in_two_looks(self):
        a = {("glyph", 8, "65"): ("", R), ("glyph", 8, "66"): ("", R), ("image", "X", "med", "normal"): ("", ["SS", "BD"])}
        b = dict(a)
        b["glyph", 8, "66"] = ("", Q)
        self.assertEqual(artwork.equal(a, b), {("glyph", 8, "65"): 24, ("image", "X", "med", "normal"): 3})


if __name__ == "__main__":
    unittest.main()
