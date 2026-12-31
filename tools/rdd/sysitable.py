"""Generate lxa_sysi_data.h from the sysiclass gallery reference (Phase 223): the
tables that tools/look_from_tables.py turns into a look file.

    python3 -m rdd.sysitable <normal-bundle> <bg-bundle> [--scaled <ref.out>] [-o lxa_sysi_data.h]

<normal-bundle>/<bg-bundle> are the reference snapshot bundles of
tests/scenarios/gallery-sysimages.yaml and gallery-sysimages-bg.yaml (the
golden copies live in tests/golden/SysI/, their screen.png in
captures.pictures_dir(): put both into one directory).  The gallery draws every
SYSIA_Which x SYSIA_Size image of real AmigaOS 3.1 in the states
IDS_NORMAL, IDS_SELECTED, IDS_INACTIVENORMAL and IDS_DISABLED, once on pen 0
and once on pen 3; the generator turns each image into a table of pen roles:

    '-' not drawn     'B' BACKGROUNDPEN   'S' SHINEPEN     'D' SHADOWPEN
    'F' FILLPEN       'K' BARDETAILPEN    'L' BARBLOCKPEN     'T' TEXTPEN

Phase 252 adds the output of the probe intuition/sysiscaled (default
tests/probes/intuition/sysiscaled.ref.out): every image on an old-look
screen (stored with size | 0x10, drawn on pen 3 so untouched pixels show)
and MENUCHECK/AMIGAKEY for every Workbench 3.1 font, whose size follows
the screen font (table g_sysi_menu, keyed by width x height).  The probe
intuition/sysiheight (--heights) draws the window and screen gadget images
at IA_Height 8..20: every row of a stretched image is a row of the image at
its own height, so table g_sysi_hmap stores, per image and height, which
rows of the bitmap make up the stretched image.  The probe
intuition/monopens (--two) gives the images of a DrawInfo with one plane,
which are different ones (stored with size | 0x20).

This is black-box observation of rendered output (RDD clean-room rule): the
reference is run, its pixels are read back, nothing else.
"""

import argparse
import os
import re
import sys

from rdd.bundle import read_palette_png

WHICH = [0, 1, 2, 3, 5, 10, 11, 12, 13, 14, 15, 16, 17]
MENU_IMAGES = (16, 17)          # drawn in the menu (bar) pens
STATES = ("N", "S", "I", "D")
CELLW, CELLH = 44, 17
BL, BT = 4, 11                  # window border of the gallery window


def load(bundle):
    w, h, pens = read_palette_png(os.path.join(bundle, "screen.png"))
    sizes = {}
    with open(os.path.join(bundle, "stdout.txt")) as f:
        for ln in f:
            m = re.match(r"which (\d+) size (\d+): (\d+)x(\d+)", ln)
            if m:
                sizes[(int(m.group(1)), int(m.group(2)))] = (int(m.group(3)), int(m.group(4)))
    return (lambda x, y: pens[y * w + x]), sizes


def role(which, pen):
    if which in MENU_IMAGES:
        return {1: "K", 2: "L", 0: "B", 3: "F"}[pen]
    return {0: "B", 1: "D", 2: "S", 3: "F"}[pen]


def cell(px, bg, which, wi, si, st, W, H):
    """the image cell plus a one-pixel margin (images may draw outside
    their Width/Height, e.g. the depth gadget's separator at x = -1)"""
    out = []
    for y in range(-1, H + 1):
        for x in range(-1, W + 1):
            X = BL + 4 + wi * CELLW + x
            Y = BT + 2 + (((si * 4 + st) * CELLH) if si < 2 else (8 * CELLH + st * 23)) + y
            p, q = px(X, Y), bg(X, Y)
            out.append("-" if (p == 0 and q == 3) else role(which, p))
    return "".join(out)


OLD_PENS_ROLE = {0: "B", 1: "S"}          # old look: BACKGROUND 0, SHINE/SHADOW/FILL 1
OLD_MENU_ROLE = {0: "K", 1: "L"}          # old look: BARDETAIL 0, BARBLOCK 1
WHICH_NAMES = {"DEPTH": 0, "ZOOM": 1, "SIZE": 2, "CLOSE": 3, "SDEPTH": 5, "LEFT": 10, "UP": 11,
               "RIGHT": 12, "DOWN": 13, "CHECK": 14, "MX": 15, "MENUCHECK": 16, "AMIGAKEY": 17}
SIZE_NAMES = {"med": 0, "low": 1, "hi": 2}
STATE_NAMES = {"normal": 0, "selected": 1, "inactive": 2, "disabled": 3}
OLDLOOK = 0x10
TWOCOL = 0x20
PROBE_ROLE = {"-": "-", "C": "T", "D": "S", "E": "D", "F": "F", "H": "B"}     # intuition/monopens: DrawInfo pens


def parse_scaled(path):
    """-> (old-look images {(which, size): (box, [4 states of rows])},
           menu images {(which, w, h): rows})"""
    old, menu = {}, {}
    sec, cur = None, None
    with open(path) as f:
        for ln in f:
            ln = ln.rstrip("\n")
            if ln.startswith("-- "):
                sec = "old" if ln.startswith("-- old look") else "font"
                cur = None
                continue
            m = re.match(r"(\w+)/(\w+) (\w+) box=(-?\d+),(-?\d+),(\d+)x(\d+)", ln)
            if m:
                w, si, st = WHICH_NAMES[m.group(1)], SIZE_NAMES[m.group(2)], STATE_NAMES[m.group(3)]
                box = tuple(int(m.group(k)) for k in range(4, 8))
                cur = []
                if sec == "old":
                    old.setdefault((w, si), (box, [None] * 4))[1][st] = cur
                else:
                    menu[(w, box[2], box[3])] = cur
                continue
            if ln.startswith("   ") and cur is not None:
                cur.append(ln[3:])
    return old, menu


def parse_two(path):
    """-> {(which, size): (box, [4 states of rows with a one-pixel margin])} of the
    probe intuition/monopens, up to its comparisons ("== ...")"""
    two, cur = {}, None
    with open(path) as f:
        for ln in f:
            if ln.startswith("=="):
                break
            m = re.match(r"(\w+)/(\w+) (\w+) box=(-?\d+),(-?\d+),(\d+)x(\d+)", ln)
            if m:
                box = tuple(int(m.group(k)) for k in range(4, 8))
                cur = []
                key = (WHICH_NAMES[m.group(1)], SIZE_NAMES[m.group(2)])
                two.setdefault(key, (box, [None] * 4))[1][STATE_NAMES[m.group(3)]] = cur
            else:
                cur.append("".join(PROBE_ROLE[c] for c in ln.strip()))
    return two


def told_apart(plain, two):
    """plain with the TEXTPEN pixels that two, the same image of a DrawInfo with
    one plane, has: the gallery's text and shadow have the same colour"""
    if [c.replace("T", "D") for c in two] != plain:
        return plain
    return two


def parse_heights(path):
    """-> {(which, size, h): [rows]} of the probe intuition/sysiheight"""
    arts, cur = {}, None
    with open(path) as f:
        for ln in f:
            m = re.match(r"(\w+)/(\w+) h=(\d+) box=", ln)
            if m:
                cur = arts.setdefault((WHICH_NAMES[m.group(1)], SIZE_NAMES[m.group(2)],
                                       int(m.group(3))), [])
                continue
            if ln.startswith("   ") and cur is not None:
                cur.append(ln.strip()[1:-1])
    return {k: v[1:-1] for k, v in arts.items()}


def height_maps(path):
    """-> [(which, size, h, [row of the bitmap at the table height])]"""
    arts = parse_heights(path)
    out = []
    for (w, si, h), rows in sorted(arts.items()):
        base = arts.get((w, si, 11))
        if w == 2 or base is None or len(base) == h:
            continue
        res, k = [], 0
        for r in rows:
            while k < len(base) and base[k] != r:
                k += 1
            if k == len(base):
                raise SystemExit("sysiheight: %d/%d h=%d is not made of base rows" % (w, si, h))
            res.append(k)
        out.append((w, si, h, res))
    return out


def crop_entry(st, W, H, box_dx=0, box_dy=0):
    """st: per state the role string of the (W+2)x(H+2) cell; -> entry fields"""
    CW = W + 2
    xs = [i % CW for s_ in st for i, c in enumerate(s_) if c != "-"]
    ys = [i // CW for s_ in st for i, c in enumerate(s_) if c != "-"]
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    crop = ["".join(s_[y * CW + x0:y * CW + x1 + 1] for y in range(y0, y1 + 1)) for s_ in st]
    return x0 - 1 + box_dx, y0 - 1 + box_dy, x1 - x0 + 1, y1 - y0 + 1, crop


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("normal")
    ap.add_argument("bg")
    ap.add_argument("--scaled", default=os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(
        os.path.abspath(__file__)))), "tests", "probes", "intuition", "sysiscaled.ref.out"))
    ap.add_argument("--heights", default=os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(
        os.path.abspath(__file__)))), "tests", "probes", "intuition", "sysiheight.ref.out"))
    ap.add_argument("--two", default=os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(
        os.path.abspath(__file__)))), "tests", "probes", "intuition", "monopens.ref.out"))
    ap.add_argument("-o", default=None)
    a = ap.parse_args()
    two = parse_two(a.two)
    px, sizes = load(a.normal)
    bg, _ = load(a.bg)
    pool, entries = {}, []

    def ref(s):
        if s not in pool:
            pool[s] = len(pool)
        return pool[s]

    for si in range(3):
        for wi, w in enumerate(WHICH):
            W, H = sizes[(w, si)]
            st = [cell(px, bg, w, wi, si, k, W, H) for k in range(4)]
            if (w, si) in two and two[(w, si)][0][2:] == (W, H):
                st = told_apart(st, ["".join(r) for r in two[(w, si)][1]])
            CW = W + 2
            xs = [i % CW for s_ in st for i, c in enumerate(s_) if c != "-"]
            ys = [i // CW for s_ in st for i, c in enumerate(s_) if c != "-"]
            x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
            crop = ["".join(s_[y * CW + x0:y * CW + x1 + 1] for y in range(y0, y1 + 1)) for s_ in st]
            entries.append((w, si, W, H, x0 - 1, y0 - 1, x1 - x0 + 1, y1 - y0 + 1,
                            [ref(s_) for s_ in crop]))

    old, menu = parse_scaled(a.scaled)
    for (w, si), (box, rows) in sorted(old.items(), key=lambda kv: (kv[0][1], WHICH.index(kv[0][0]))):
        L, T, W, H = box
        rmap = OLD_MENU_ROLE if w in MENU_IMAGES else OLD_PENS_ROLE
        st = ["".join("-" if c == "3" else rmap[int(c)] for c in "".join(r)) for r in rows]
        dx, dy, dw, dh, crop = crop_entry(st, W, H, L, T)
        entries.append((w, si | OLDLOOK, W, H, dx, dy, dw, dh, [ref(s_) for s_ in crop]))
    for (w, si), (box, rows) in sorted(two.items(), key=lambda kv: (kv[0][1], WHICH.index(kv[0][0]))):
        L, T, W, H = box
        dx, dy, dw, dh, crop = crop_entry(["".join(r) for r in rows], W, H, L, T)
        entries.append((w, si | TWOCOL, W, H, dx, dy, dw, dh, [ref(s_) for s_ in crop]))
    menus = []
    for (w, W, H), rows in sorted(menu.items()):
        st = ["".join("-" if c == "0" else role(w, int(c)) for c in "".join(rows))]
        dx, dy, dw, dh, crop = crop_entry(st, W, H)
        menus.append((w, W, H, dx, dy, dw, dh, ref(crop[0])))

    lines = ["/* Generated by tools/rdd/sysitable.py from the AmigaOS 3.1 reference",
             " * renderings of tests/scenarios/gallery-sysimages*.yaml (Phase 223) and",
             " * the probes intuition/sysiscaled, intuition/sysiheight (Phase 252) and",
             " * intuition/monopens (Phase 287).",
             " * Do not edit; re-generate from the golden reference bundles. */",
             "", "#ifndef LXA_SYSI_DATA_H", "#define LXA_SYSI_DATA_H", ""]
    # pool: run-length packed bytes: (count << 3) | role, count 1..31
    codes = "-BSDFKLT"
    lines.append("static const UBYTE g_sysi_pixels[] = {")
    offsets = []
    total = 0
    for s, _ in sorted(pool.items(), key=lambda kv: kv[1]):
        offsets.append(total)
        b = []
        i = 0
        while i < len(s):
            j = i
            while j < len(s) and s[j] == s[i] and j - i < 31:
                j += 1
            b.append(((j - i) << 3) | codes.index(s[i]))
            i = j
        total += len(b)
        lines.append("    " + ", ".join(str(v) for v in b) + ",")
    lines.append("};")
    lines.append("")
    lines.append("static const UWORD g_sysi_offsets[] = { %s };" % ", ".join(str(o) for o in offsets))
    lines.append("")
    lines.append("/* width/height: the image size (IA_Width/IA_Height); the bitmap is dw x dh")
    lines.append(" * pixels drawn at (dx, dy) relative to the image position */")
    lines.append("struct LXASysIEntry { UBYTE which, size, width, height; BYTE dx, dy; UBYTE dw, dh; UWORD state[4]; };")
    lines.append("")
    lines.append("/* states: IDS_NORMAL, IDS_SELECTED, IDS_INACTIVENORMAL, IDS_DISABLED */")
    lines.append("static const struct LXASysIEntry g_sysi_entries[] = {")
    for w, si, W, H, dx, dy, dw, dh, st in entries:
        lines.append("    { %d, %d, %d, %d, %d, %d, %d, %d, { %s } }," % (w, si, W, H, dx, dy, dw, dh,
                                                                      ", ".join(str(x) for x in st)))
    lines.append("};")
    lines.append("")
    lines.append("/* MENUCHECK/AMIGAKEY scaled to the screen font (Phase 252): which, width,")
    lines.append(" * height, then the bitmap as above (one state: they look the same in all) */")
    lines.append("struct LXASysIMenu { UBYTE which, width, height; BYTE dx, dy; UBYTE dw, dh; UWORD bitmap; };")
    lines.append("")
    lines.append("static const struct LXASysIMenu g_sysi_menu[] = {")
    for m in menus:
        lines.append("    { %d, %d, %d, %d, %d, %d, %d, %d }," % m)
    lines.append("};")
    lines.append("")
    hmaps = height_maps(a.heights)
    hmax = max(len(r) for _, _, _, r in hmaps)
    lines.append("/* window/screen gadget images stretched to IA_Height (Phase 252): row y")
    lines.append(" * of the stretched image is row rows[y] of the image's bitmap */")
    lines.append("#define LXA_SYSI_HMAX %d" % hmax)
    lines.append("struct LXASysIHMap { UBYTE which, size, height; UBYTE rows[LXA_SYSI_HMAX]; };")
    lines.append("")
    lines.append("static const struct LXASysIHMap g_sysi_hmap[] = {")
    for w, si, h, r in hmaps:
        lines.append("    { %d, %d, %d, { %s } }," % (w, si, h, ", ".join(str(x) for x in r)))
    lines.append("};")
    lines.append("")
    lines.append("#define LXA_SYSI_OLDLOOK 0x%02x  /* size flag: the old-look images */" % OLDLOOK)
    lines.append("#define LXA_SYSI_TWOCOL 0x%02x   /* size flag: the images of a screen of two colours */" % TWOCOL)
    lines.append("#define LXA_SYSI_ROLE_NONE 0  /* roles: %s */" % codes)
    lines.append("")
    lines.append("#endif")
    text = "\n".join(lines) + "\n"
    if a.o:
        with open(a.o, "w") as f:
            f.write(text)
        print("%s: %d images, %d distinct bitmaps, %d bytes" % (a.o, len(entries), len(pool), total))
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
