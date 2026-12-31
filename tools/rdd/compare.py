"""Comparator (Phase 214): lxa bundle vs reference bundle.

Order of evidence (AGENTS.md §1a, RDD principle 2):
  1. tree diff   - structure: screens, windows, gadgets, menus, fonts
  2. pixel diff  - pen indices, window-relative, with a heat map of regions
  3. saved files, palette / Text() / stdout diffs
Vision review (skill rdd-review) only triages what these report.

    from rdd.compare import compare_bundles
    result = compare_bundles("out/x/lxa/startup", "out/x/ref/startup")
"""

import json
import os
from collections import Counter

from rdd import appfiles, bundle, captures

# Fields never compared (environment noise, not behaviour).  Paths are
# "screen.*" / "window.*" / "gadget.*" / "menu.*" / "item.*" keys.
IGNORE = {
    "screen.title",          # Workbench screen title changes with the boot state
    "screen.default_title",
    "window.app",            # lxa has no foreign (Workbench) windows
}

SCREEN_FIELDS = ["width", "height", "depth", "display_id", "flags", "bar_height", "bar_vborder",
                 "bar_hborder", "menu_vborder", "menu_hborder", "wbor"]
WINDOW_FIELDS = ["left", "top", "width", "height", "min_width", "min_height", "max_width",
                 "max_height", "flags", "idcmp", "border", "detail_pen", "block_pen"]
GADGET_FIELDS = ["id", "type", "flags", "activation", "left", "top", "width", "height"]
MENU_FIELDS = ["left", "top", "width", "height", "flags"]
ITEM_FIELDS = ["left", "top", "width", "height", "flags", "mutualexclude", "command", "text"]

# set while an IntuiTick is on its way to the window: it depends on the moment
# of the snapshot and differs between two runs of the reference (PageStream 2)
WFLG_WINDOWTICKED = 0x04000000

CELL = 16   # heat-map cell size in pixels


def _load(path, name):
    p = os.path.join(path, name)
    if not os.path.exists(p):
        return None
    with open(p, encoding="utf-8") as f:
        if name.endswith(".jsonl"):
            return [json.loads(line) for line in f if line.strip()]
        if name.endswith(".json"):
            return json.load(f)
        return f.read()


def _font_key(f):
    return None if not f else "%s/%d" % (f.get("name"), f.get("ysize"))


class TreeDiff:
    def __init__(self):
        self.items = []

    def add(self, kind, where, field, lxa, ref):
        if "%s.%s" % (kind, field) in IGNORE:
            return
        self.items.append({"kind": kind, "where": where, "field": field, "lxa": lxa, "ref": ref})

    def fields(self, kind, where, a, b, names):
        for n in names:
            if a.get(n) != b.get(n):
                self.add(kind, where, n, a.get(n), b.get(n))


def _app_windows(screen):
    return [w for w in screen.get("windows", []) if w.get("app", True)]


def diff_items(d, where, a_items, b_items, depth=0):
    if len(a_items) != len(b_items):
        d.add("item", where, "count", len(a_items), len(b_items))
    for i, (ia, ib) in enumerate(zip(a_items, b_items)):
        w = "%s/%s" % (where, ib.get("text") or "#%d" % i)
        # a BYTE: lxa prints a key above 127 without a sign, the reference with one
        d.fields("item", w, *(dict(x, command=x["command"] & 0xff) if isinstance(x.get("command"), int) else x
                              for x in (ia, ib)), ITEM_FIELDS)
        if depth == 0:
            diff_items(d, w, ia.get("sub", []), ib.get("sub", []), 1)


def diff_trees(lt, rt, ignore_tick=False):
    d = TreeDiff()
    mask = ~WFLG_WINDOWTICKED if ignore_tick else ~0
    ls, rs = lt.get("screens", []), rt.get("screens", [])
    # A screen without application windows that exists on one side only is
    # environment (lxa opens Workbench lazily; the reference always has it).
    lt_titles = {s.get("title") for s in ls}
    rs = [s for s in rs if _app_windows(s) or s.get("title") in lt_titles or len(ls) >= len(rs)]
    if len(ls) != len(rs):
        d.add("screen", "/", "count", len(ls), len(rs))
    # match screens by title when possible, else by position
    for si, rsc in enumerate(rs):
        lsc = next((s for s in ls if s.get("title") == rsc.get("title")), ls[si] if si < len(ls) else None)
        where = "screen[%s]" % (rsc.get("title") or si)
        if lsc is None:
            d.add("screen", where, "missing", None, rsc.get("title"))
            continue
        d.fields("screen", where, lsc, rsc, SCREEN_FIELDS)
        if _font_key(lsc.get("font")) != _font_key(rsc.get("font")):
            d.add("screen", where, "font", _font_key(lsc.get("font")), _font_key(rsc.get("font")))
        lw, rw = _app_windows(lsc), _app_windows(rsc)
        if len(lw) != len(rw):
            d.add("window", where, "count", len(lw), len(rw))
        for wi, rwin in enumerate(rw):
            # the reference agent prints a NULL title as "" (lxaprobe out_jstr):
            # an untitled window is matched positionally, NULL equals ""
            rtitle = rwin.get("title") or None
            lwin = (next((w for w in lw if w.get("title") == rtitle), None) if rtitle else None) \
                or (lw[wi] if wi < len(lw) else None)
            wwhere = "%s/window[%s]" % (where, rwin.get("title") or wi)
            if lwin is None:
                d.add("window", wwhere, "missing", None, rwin.get("title"))
                continue
            if (lwin.get("title") or None) != rtitle:
                d.add("window", wwhere, "title", lwin.get("title"), rwin.get("title"))
            d.fields("window", wwhere, *(dict(w, flags=w.get("flags", 0) & mask) for w in (lwin, rwin)),
                     WINDOW_FIELDS)
            if _font_key(lwin.get("font")) != _font_key(rwin.get("font")):
                d.add("window", wwhere, "font", _font_key(lwin.get("font")), _font_key(rwin.get("font")))
            lg, rg = lwin.get("gadgets", []), rwin.get("gadgets", [])
            if len(lg) != len(rg):
                d.add("gadget", wwhere, "count", len(lg), len(rg))
            # application gadgets: zero-size gadgets (GadTools' context
            # gadget) are only counted; the rest are paired by GadgetID when
            # the IDs are unique on both sides, else by order
            lapp = [g for g in lg if not g["type"] & 0x8000 and (g["width"] or g["height"])]
            rapp = [g for g in rg if not g["type"] & 0x8000 and (g["width"] or g["height"])]
            lids, rids = [g["id"] for g in lapp], [g["id"] for g in rapp]
            if len(set(lids)) == len(lids) and len(set(rids)) == len(rids):
                lbyid = {g["id"]: g for g in lapp}
                pairs = [(lbyid.get(g["id"]), g) for g in rapp]
                for g in lapp:
                    if g["id"] not in set(rids):
                        d.add("gadget", "%s/gadget[id=%d]" % (wwhere, g["id"]), "extra", g["id"], None)
            else:
                pairs = list(zip(lapp, rapp))
            for gi, (ga, gb) in enumerate(pairs):
                if ga is None:
                    d.add("gadget", "%s/gadget[id=%d]" % (wwhere, gb["id"]), "missing", None, gb["id"])
                    continue
                gw = "%s/gadget[%d id=%d]" % (wwhere, gi, gb["id"])
                d.fields("gadget", gw, ga, gb, GADGET_FIELDS)
                ta = [t.get("text") for t in ga.get("text", [])]
                tb = [t.get("text") for t in gb.get("text", [])]
                if ta != tb:
                    d.add("gadget", gw, "text", ta, tb)
            lsys = {g["type"]: g for g in lg if g["type"] & 0x8000}
            for g in rg:
                if not g["type"] & 0x8000:
                    continue
                ga = lsys.get(g["type"])
                gw = "%s/sysgadget[0x%04x]" % (wwhere, g["type"])
                if ga is None:
                    d.add("gadget", gw, "missing", None, g["type"])
                else:
                    d.fields("gadget", gw, ga, g, ["left", "top", "width", "height", "flags"])
            lm, rm = lwin.get("menus", []), rwin.get("menus", [])
            if len(lm) != len(rm):
                d.add("menu", wwhere, "count", len(lm), len(rm))
            for ma, mb in zip(lm, rm):
                mw = "%s/menu[%s]" % (wwhere, mb.get("title"))
                if ma.get("title") != mb.get("title"):
                    d.add("menu", mw, "title", ma.get("title"), mb.get("title"))
                d.fields("menu", mw, ma, mb, MENU_FIELDS)
                diff_items(d, mw, ma.get("items", []), mb.get("items", []))
    return d.items


def diff_pixels(lpath, rpath, palettes=None):
    """Pen-index diff of two bundles' screen.png (same geometry required); with
    their two palettes the colours of the pens are compared instead."""
    lw, lh, lp = bundle.read_palette_png(os.path.join(lpath, "screen.png"))
    rw, rh, rp = bundle.read_palette_png(os.path.join(rpath, "screen.png"))
    if palettes:
        numbers = {}                            # the same number for the same colour
        lp, rp = ([numbers.setdefault(tuple(pal[pen]), len(numbers)) for pen in pens]
                  for pal, pens in zip(palettes, (lp, rp)))
    res = {"lxa_size": [lw, lh], "ref_size": [rw, rh]}
    if (lw, lh) != (rw, rh):
        res["size_mismatch"] = True
        w, h = min(lw, rw), min(lh, rh)
    else:
        w, h = lw, lh
    diff = bytearray(w * h)
    count = 0
    cells = Counter()
    for y in range(h):
        lo, ro = y * lw, y * rw
        for x in range(w):
            if lp[lo + x] != rp[ro + x]:
                diff[y * w + x] = 1
                count += 1
                cells[(x // CELL, y // CELL)] += 1
    res.update({"width": w, "height": h, "diff_pixels": count,
                "diff_ratio": round(count / float(w * h), 5) if w * h else 0.0,
                "cells": [{"x": cx * CELL, "y": cy * CELL, "w": CELL, "h": CELL, "pixels": n}
                          for (cx, cy), n in sorted(cells.items())]})
    res["regions"] = _regions(cells)
    return res, diff


def desktop_pixels(rt, width, height, lpens, diff):
    """How many differing pixels are the reference's desktop: its Workbench
    program shows disk icons in a window behind the application's, lxa has
    none (Phase 264) and leaves the screen empty there."""
    front = (rt.get("screens") or [{}])[0]
    windows = front.get("windows", [])

    def inside(w, x, y):
        return w["left"] <= x < w["left"] + w["width"] and w["top"] <= y < w["top"] + w["height"]
    desktop = [w for w in windows if not w.get("app", True)]
    apps = _app_windows(front)
    bar = front.get("bar_height", 0) + 1
    return sum(1 for y in range(bar, height) for x in range(width)
               if diff[y * width + x] and lpens[y * width + x] == 0
               and any(inside(w, x, y) for w in desktop) and not any(inside(w, x, y) for w in apps))


def _regions(cells):
    """Group adjacent differing heat-map cells into rectangles."""
    todo = set(cells)
    regions = []
    while todo:
        start = todo.pop()
        stack, comp = [start], [start]
        while stack:
            cx, cy = stack.pop()
            for n in ((cx + 1, cy), (cx - 1, cy), (cx, cy + 1), (cx, cy - 1)):
                if n in todo:
                    todo.remove(n)
                    stack.append(n)
                    comp.append(n)
        xs = [c[0] for c in comp]
        ys = [c[1] for c in comp]
        regions.append({"x": min(xs) * CELL, "y": min(ys) * CELL,
                        "w": (max(xs) - min(xs) + 1) * CELL, "h": (max(ys) - min(ys) + 1) * CELL,
                        "pixels": sum(cells[c] for c in comp)})
    return sorted(regions, key=lambda r: -r["pixels"])


def diff_palette(lpal, rpal):
    """The pens with another colour; another number of colours is one more
    difference, of pen None."""
    lpal, rpal = lpal or [], rpal or []
    out = [{"pen": i, "lxa": lc, "ref": rc} for i, (lc, rc) in enumerate(zip(lpal, rpal)) if lc != rc]
    if len(lpal) != len(rpal):
        out.append({"pen": None, "lxa": len(lpal), "ref": len(rpal)})
    return out


def counted_palette(res, racing_pens=False):
    """The palette differences of a compare result that count.

    Those of all the screen's pens do, also of pens that no pixel has: the
    picture is one moment and often one window of the screen, and a program
    uses the pen elsewhere or later.  The exception is a program whose pens
    depend on how fast the CPU is (`racing_pens`: its scenario has a snapshot
    compared `by_colour`): what a pen holds that nobody sees says nothing there.
    ProTracker 4.1 gives a pen to each colour that its process for the card gets
    to see, also to those of a pointer that is green for a moment: never on the
    reference (10 runs), always on lxa at 25 MHz; at 200 MHz seven of the eight
    snapshots have the reference's palette, `reloaded` still differs in 2 pens.
    golden.BY_COLOUR lists the scenarios that may have the exception.
    Hidden areas have pen 0 in both pictures."""
    return [p for p in res.get("palette", []) if not racing_pens or p.get("shown", True)]


def visible_colours(res):
    """The palette differences that the picture shows."""
    return [p for p in res.get("palette", []) if p.get("shown", True)]


def diff_text(ltext, rtext):
    """The reference hook only sees Text() calls made through the library
    vector (application code); lxa's also sees ROM-internal calls (e.g.
    gadget labels).  `missing_in_lxa` is therefore the meaningful direction."""
    lc = Counter(r["text"] for r in ltext or [])
    rc = Counter(r["text"] for r in rtext or [])
    return {"missing_in_lxa": sorted((rc - lc).elements()),
            "extra_in_lxa": sorted((lc - rc).elements())}


def hidden_areas(hide):
    """The geometry of a bundle's `hide` list, without the reasons."""
    return sorted((a["xy"], a["size"]) for a in hide)


def area_pixels(areas):
    """How many pixels the areas cover; where two overlap they count once."""
    return len({(x, y) for a in areas for x in range(a["xy"][0], a["xy"][0] + a["size"][0])
                for y in range(a["xy"][1], a["xy"][1] + a["size"][1])})


def compare_bundles(lpath, rpath, pictures=None):
    """`pictures`: the directory with the reference's screen.png, if not `rpath`;
    False: the pictures are not compared, there is no `pixels` then."""
    ppath = rpath if pictures is None else pictures
    metas = [_load(p, "meta.json") or {} for p in (lpath, rpath)]
    hidden = [m.get("hide") or [] for m in metas]
    if hidden_areas(hidden[0]) != hidden_areas(hidden[1]):
        raise appfiles.CompareError("%s and %s were taken with different `hide` areas; "
                                    "re-promote the golden (or repeat the reference run)" % (lpath, rpath))
    tick = metas[1].get("ignore_tick")
    if bool(tick) != bool(metas[0].get("ignore_tick")):
        raise appfiles.CompareError("only one of %s and %s was taken with `ignore_tick`; "
                                    "re-promote the golden (or repeat the reference run)" % (lpath, rpath))
    colours = metas[1].get("by_colour")
    if bool(colours) != bool(metas[0].get("by_colour")):
        raise appfiles.CompareError("only one of %s and %s was taken with `by_colour`; "
                                    "re-promote the golden (or repeat the reference run)" % (lpath, rpath))
    res = {"lxa": lpath, "ref": rpath, "hide": hidden[1], "ignore_tick": tick, "by_colour": colours}
    lt, rt = _load(lpath, "tree.json"), _load(rpath, "tree.json")
    res["tree"] = diff_trees(lt or {}, rt or {}, bool(tick))
    pixel_diff = None
    lpal, rpal = _load(lpath, "palette.json"), _load(rpath, "palette.json")
    shot = [bool(ppath) and os.path.exists(os.path.join(p, "screen.png")) for p in (lpath, ppath)]
    if shot[0] != shot[1]:
        raise appfiles.CompareError("only one of %s and %s has a picture (screen.png)" % (lpath, ppath))
    if not ppath:
        # nobody can say which pens the reference's picture shows
        res["palette"] = [] if colours else [dict(p, shown=None) for p in diff_palette(lpal, rpal)]
    elif shot[0]:
        if metas[0].get("look") == "own":
            raise appfiles.CompareError("%s was taken with lxa's own look, so its pixels cannot be those of %s: %s"
                                        % (lpath, ppath, captures.no_original_look() or "repeat the run on lxa"))
        res["pixels"], pixel_diff = diff_pixels(lpath, ppath, (lpal, rpal) if colours else None)
        res["palette"] = [] if colours else diff_palette(lpal, rpal)
        px = res["pixels"]
        px["desktop_pixels"] = 0
        lpens = bundle.read_palette_png(os.path.join(lpath, "screen.png"))[2]
        if px["diff_pixels"] and metas[1].get("window") is None and not px.get("size_mismatch"):
            px["desktop_pixels"] = desktop_pixels(rt or {}, px["width"], px["height"], lpens, pixel_diff)
        rpens = bundle.read_palette_png(os.path.join(ppath, "screen.png"))[2]
        shown = set(lpens) | set(rpens)
        for p in res["palette"]:
            p["shown"] = p["pen"] is None or p["pen"] in shown      # does a pixel have it, on either side?
        px["blank"] = len({tuple(rpal[p]) for p in set(rpens)}) < 2     # the reference shows one colour
    res["text"] = diff_text(_load(lpath, "text.jsonl"), _load(rpath, "text.jsonl"))
    lo, ro = _load(lpath, "stdout.txt"), _load(rpath, "stdout.txt")
    res["stdout_equal"] = (lo or "") == (ro or "")
    if not res["stdout_equal"]:
        res["stdout"] = {"lxa": lo, "ref": ro}
    res["files"] = appfiles.compare(lpath, rpath)
    res["files_equal"] = not res["files"]
    px = res.get("pixels", {})
    res["verdict"] = ("tree" if res["tree"] else "files" if res["files"]
                      else "pixels" if px.get("diff_pixels")
                      else "colours" if visible_colours(res)
                      else "identical" if res["stdout_equal"] else "output")
    return res, pixel_diff
