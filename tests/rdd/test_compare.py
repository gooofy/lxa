"""Phase 214: comparator, report and findings validator."""
import json
import os
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import appfiles, bundle, compare, findings, report  # noqa: E402


def tree(backend, wbor_top=2, gadget_top=20, title="Win"):
    return {"schema": "lxa-tree/1", "backend": backend, "screens": [{
        "title": "Workbench Screen", "default_title": "Workbench Screen", "left": 0, "top": 0,
        "width": 32, "height": 16, "depth": 2, "display_id": 0x8000, "flags": 1, "bar_height": 10,
        "bar_vborder": 1, "bar_hborder": 5, "menu_vborder": 2, "menu_hborder": 4,
        "wbor": [4, wbor_top, 4, 2], "font": {"name": "topaz.font", "ysize": 8, "xsize": 8, "baseline": 6},
        "windows": [{"title": title, "screen_title": None, "app": True, "left": 0, "top": 0, "width": 30,
                     "height": 14, "min_width": 0, "min_height": 0, "max_width": 30, "max_height": 14,
                     "flags": 0, "idcmp": 0, "border": [4, 11, 4, 2], "detail_pen": 0, "block_pen": 1,
                     "font": None, "menus": [],
                     "gadgets": [{"id": 1, "type": 1, "flags": 0, "activation": 1, "left": 4,
                                  "top": gadget_top, "width": 10, "height": 4,
                                  "text": [{"text": "OK", "left": 0, "top": 0, "fpen": 1, "bpen": 0,
                                            "drawmode": 1}]}]}]}]}


DEFAULT_LOOK = os.path.join(ROOT, "src", "look", "default.look")


def without(part, end):
    """default.look without what begins with the line `part`, up to `end`, and without the hash"""
    with open(DEFAULT_LOOK) as f:
        text = f.read()
    at = text.index("\n" + part) + 1
    text = text[:at] + text[text.index(end, at + 1):]
    return text[:text.rindex("\nend")] + "\nend\n"


# files that are no usable original look, and lxa's reasons
UNUSABLE = (("", "line 1: this is no look file: it does not begin with LXA-LOOK 1"),
            ("\x7fELF", "line 1: this is no look file: it has a byte that is not ASCII text"),
            ("LXA-LOOK 1\nend\n", "font 8 is missing"),
            (without("menu MENUCHECK 26x12", "menu"), "menu MENUCHECK 26x12 is missing"),
            (without("rows", "shape"), "rows DEPTH med 8 is missing"))


def make_bundle(d, backend, pens, hidden=None, ignore_tick=None, by_colour=None,
                palette=((0, 0, 0), (255, 255, 255), (0, 0, 0), (102, 136, 187)), flags=0, look="original", **kw):
    tp = os.path.join(d, "t-%s.json" % backend)
    t = tree(backend, **kw)
    t["screens"][0]["windows"][0]["flags"] = flags
    json.dump(t, open(tp, "w"))
    snap = b"LXASNAP1 32 16 2 4\n" + bytes(sum(palette, ())) + pens
    out = os.path.join(d, "run", "s", backend, "startup")
    bundle.write_bundle(out, backend, "s", "startup", snap, tp, stdout="x", hidden=hidden,
                        ignore_tick=ignore_tick, by_colour=by_colour, extra_meta={"look": look} if backend == "lxa" else None)
    return out


class Compare(unittest.TestCase):
    def test_pictures_elsewhere_and_no_pictures(self):
        """a golden's pictures are not beside the rest of its bundles"""
        with tempfile.TemporaryDirectory() as d:
            a = make_bundle(d, "lxa", bytes([1]) + bytes(511), palette=((0, 0, 0),) * 3 + ((9, 9, 9),))
            b, apart = make_bundle(d, "ref", bytes(512)), os.path.join(d, "pictures")
            os.mkdir(apart)
            os.rename(os.path.join(b, "screen.png"), os.path.join(apart, "screen.png"))
            res, _ = compare.compare_bundles(a, b, apart)
            self.assertEqual((res["pixels"]["diff_pixels"], len(res["palette"])), (1, 2))
            res, mask = compare.compare_bundles(a, b, False)
            self.assertNotIn("pixels", res)
            self.assertIsNone(mask)
            self.assertEqual(len(res["palette"]), 2, "the colours are compared all the same")
            self.assertEqual(len(compare.counted_palette(res)), 2)
            self.assertEqual(compare.counted_palette(res, racing_pens=True), [], "nobody knows which pens show")
            with self.assertRaisesRegex(appfiles.CompareError, "has a picture"):
                compare.compare_bundles(a, b)

    def test_a_picture_with_another_look_is_never_compared(self):
        with tempfile.TemporaryDirectory() as d:
            a, b = make_bundle(d, "lxa", bytes(512), look="own"), make_bundle(d, "ref", bytes(512))
            with self.assertRaisesRegex(appfiles.CompareError, "own look"):
                compare.compare_bundles(a, b)
            self.assertEqual(compare.compare_bundles(a, b, False)[0]["tree"], [])

    def test_identical(self):
        with tempfile.TemporaryDirectory() as d:
            pens = bytes(32 * 16)
            a, b = make_bundle(d, "lxa", pens), make_bundle(d, "ref", pens)
            res, _ = compare.compare_bundles(a, b)
            self.assertEqual(res["verdict"], "identical")

    def test_tree_and_pixel_diffs(self):
        with tempfile.TemporaryDirectory() as d:
            pa = bytearray(32 * 16)
            pa[5 * 32 + 5] = 1
            pa[15 * 32 + 31] = 2
            a = make_bundle(d, "lxa", bytes(pa), wbor_top=11, gadget_top=29)
            b = make_bundle(d, "ref", bytes(32 * 16))
            res, mask = compare.compare_bundles(a, b)
            fields = {(t["kind"], t["field"]) for t in res["tree"]}
            self.assertIn(("screen", "wbor"), fields)
            self.assertIn(("gadget", "top"), fields)
            self.assertEqual(res["pixels"]["diff_pixels"], 2)
            regions = res["pixels"]["regions"]
            self.assertEqual(len(regions), 1, "adjacent 16 px cells merge into one region")
            self.assertEqual((regions[0]["w"], regions[0]["h"]), (32, 16))
            self.assertEqual(sum(mask), 2)
            self.assertEqual(res["verdict"], "tree")

    def test_a_pending_intuitick_counts_unless_the_snapshot_says_why_not(self):
        """The flag is compared; a snapshot with ignore_tick leaves it, and only it, out."""
        with tempfile.TemporaryDirectory() as d:
            run = os.path.join(d, "run")

            def compared(lxa_why, ref_why, more=0):
                for name, why, flags in (("lxa", lxa_why, 0x1000),
                                         ("ref", ref_why, 0x1000 | compare.WFLG_WINDOWTICKED | more)):
                    make_bundle(d, name, bytes(32 * 16), flags=flags, ignore_tick=why)
                return report.build(run)[0]

            def result(row):
                with open(os.path.join(run, row["compare"])) as f:
                    return json.load(f)

            self.assertEqual([t["field"] for t in result(compared(None, None))["tree"]], ["flags"])
            row = compared("a <tick>", "a <tick>")
            self.assertEqual((row["tree_diffs"], result(row)["ignore_tick"]), (0, "a <tick>"))
            with open(os.path.join(run, "report.html")) as f:
                self.assertIn("WINDOWTICKED (a &lt;tick&gt;)", f.read())
            self.assertEqual([(t["field"], t["lxa"], t["ref"]) for t in result(compared("a", "a", 2))["tree"]],
                             [("flags", 0x1000, 0x1002)])
            self.assertIn("ignore_tick", result(compared("a", None))["error"])
            self.assertIn("ignore_tick", result(compared(None, "a"))["error"])

    def test_a_command_key_is_a_byte_with_or_without_a_sign(self):
        def menus(key):
            t = tree("lxa")
            t["screens"][0]["windows"][0]["menus"] = [{"title": "M", "items": [{"text": "I", "command": key}]}]
            return t
        self.assertEqual(compare.diff_trees(menus(163), menus(-93)), [])
        self.assertEqual(len(compare.diff_trees(menus(163), menus(-92))), 1)

    def test_a_snapshot_may_compare_colours_instead_of_pens(self):
        """The same picture made of other pens is equal; one other colour is not."""
        black, white, red, blue = (0, 0, 0), (255, 255, 255), (255, 0, 0), (0, 0, 255)
        with tempfile.TemporaryDirectory() as d:
            def compared(why, ref_why, ref_pen):
                a = make_bundle(d, "lxa", bytes([1, 2] + [0] * 510), by_colour=why, palette=(black, white, red, blue))
                b = make_bundle(d, "ref", bytes([1, ref_pen] + [0] * 510), by_colour=ref_why,
                                palette=(black, white, blue, red))
                return compare.compare_bundles(a, b)[0]

            res = compared("order", "order", 3)
            self.assertEqual((res["verdict"], res["pixels"]["diff_pixels"], res["palette"]), ("identical", 0, []))
            self.assertEqual(compared("order", "order", 2)["pixels"]["diff_pixels"], 1)
            res = compared(None, None, 3)
            self.assertEqual((res["verdict"], res["pixels"]["diff_pixels"], len(res["palette"])), ("pixels", 1, 2))
            self.assertEqual([p["shown"] for p in res["palette"]], [True, True])
            self.assertEqual([p["shown"] for p in compared(None, None, 2)["palette"]], [True, False])
            for one in (("order", None), (None, "order")):
                with self.assertRaisesRegex(appfiles.CompareError, "by_colour"):
                    compared(*one, 3)
            compared("<order>", "<order>", 3)
            report.build(os.path.join(d, "run"))
            with open(os.path.join(d, "run", "report.html")) as f:
                self.assertIn("compared by colour, not by pen (&lt;order&gt;)", f.read())

    def test_a_colour_that_the_picture_shows_is_not_identical(self):
        with tempfile.TemporaryDirectory() as d:
            for pen, verdict in ((1, "colours"), (2, "identical")):
                pal = [(0, 0, 0), (1, 1, 1), (2, 2, 2), (3, 3, 3)]
                ref = make_bundle(d, "ref", bytes([1] * 512), palette=tuple(pal))
                pal[pen] = (9, 9, 9)
                lxa = make_bundle(d, "lxa", bytes([1] * 512), palette=tuple(pal))
                self.assertEqual(compare.compare_bundles(lxa, ref)[0]["verdict"], verdict)

    def test_palettes_of_another_length_are_one_difference(self):
        two, four = [[0, 0, 0], [1, 1, 1]], [[0, 0, 0], [2, 2, 2], [3, 3, 3], [4, 4, 4]]
        count = {"pen": None, "lxa": 2, "ref": 4}
        self.assertEqual(compare.diff_palette(two, four), [{"pen": 1, "lxa": [1, 1, 1], "ref": [2, 2, 2]}, count])
        self.assertEqual(compare.diff_palette(None, four), [dict(count, lxa=0)])
        self.assertEqual(compare.diff_palette(None, None), [])
        with tempfile.TemporaryDirectory() as d:
            a, b = make_bundle(d, "lxa", bytes(512)), make_bundle(d, "ref", bytes(512))
            with open(os.path.join(a, "palette.json"), "w") as f:
                json.dump(two, f)
            res = compare.compare_bundles(a, b)[0]
            self.assertEqual([(p["pen"], p["shown"]) for p in res["palette"]], [(1, False), (None, True)])
            report.build(os.path.join(d, "run"))        # shows it

    def test_hidden_areas_are_reported_and_must_be_the_same(self):
        clock = {"xy": [2, 0], "size": [8, 4], "why": "the <clock>"}
        with tempfile.TemporaryDirectory() as d:
            pens = bytes(32 * 16)
            a = make_bundle(d, "lxa", pens, hidden=[clock])
            b = make_bundle(d, "ref", pens, hidden=[dict(clock, why="same area, other words")])
            self.assertEqual(bundle.validate_bundle(a), [])
            run = os.path.join(d, "run")
            row = report.build(run)[0]
            self.assertEqual((row["verdict"], row["hidden_pixels"]), ("identical", 32))
            with open(os.path.join(run, "report.html")) as f:
                self.assertIn("not compared: 8x4 pixels at 2,0 (same area, other words)", f.read())
            # 8x4 at 2,0 and at 6,2 share 4x2 pixels
            make_bundle(d, "ref", pens, hidden=[clock, dict(clock, xy=[6, 2])])
            make_bundle(d, "lxa", pens, hidden=[clock, dict(clock, xy=[6, 2])])
            self.assertEqual(report.build(run)[0]["hidden_pixels"], 56)
            make_bundle(d, "lxa", pens, hidden=[clock])
            for other in (None, [dict(clock, size=[8, 5])], [clock, dict(clock, xy=[3, 0])]):
                make_bundle(d, "ref", pens, hidden=other)
                with self.assertRaisesRegex(appfiles.CompareError, "hide"):
                    compare.compare_bundles(a, b)
                self.assertEqual(report.build(run)[0]["verdict"], "error")

    def test_the_references_desktop_icons_are_counted_apart(self):
        """lxa has no Workbench program: icons that 3.1 shows beside the
        application's windows are no fault of the application."""
        def result(at, lxa_pen=0, desktop=True, window=None):
            with tempfile.TemporaryDirectory() as d:
                pa, pb = bytearray(32 * 16), bytearray(32 * 16)
                pa[at], pb[at] = lxa_pen, 2
                out = []
                for backend, pens in (("lxa", pa), ("ref", pb)):
                    path = make_bundle(d, backend, bytes(pens))
                    with open(os.path.join(path, "tree.json")) as f:
                        t = json.load(f)
                    windows = t["screens"][0]["windows"]
                    windows[0].update(width=10, height=4)
                    if backend == "ref" and desktop:
                        windows.append(dict(windows[0], app=False, title="", top=3, width=32, height=13))
                    with open(os.path.join(path, "tree.json"), "w") as f:
                        json.dump(t, f)
                    out.append(path)
                    if window is not None:
                        with open(os.path.join(path, "meta.json")) as f:
                            meta = dict(json.load(f), window=window)
                        with open(os.path.join(path, "meta.json"), "w") as f:
                            json.dump(meta, f)
                px = compare.compare_bundles(*out)[0]["pixels"]
            self.assertEqual(px["diff_pixels"], 1)
            return px["desktop_pixels"]
        icon = 13 * 32 + 20
        self.assertEqual(result(icon), 1)
        self.assertEqual(result(icon, lxa_pen=1), 0)        # lxa draws something there
        self.assertEqual(result(icon, desktop=False), 0)    # nothing of the Workbench's there
        self.assertEqual(result(3 * 32 + 5), 0)             # in the application's window
        self.assertEqual(result(1 * 32 + 20), 0)            # in the screen's title bar
        self.assertEqual(result(icon, window=0), 0)         # a snapshot of one window

    def test_a_picture_of_one_colour_is_named(self):
        with tempfile.TemporaryDirectory() as d:
            for pens, blank in ((bytes(32 * 16), True), (bytes(32 * 8) + b"\2" * 32 * 8, True),    # pens 0 and 2: black
                                (bytes(32 * 15) + b"\1" * 32, False)):
                a, b = make_bundle(d, "lxa", bytes(32 * 16)), make_bundle(d, "ref", pens)
                self.assertIs(compare.compare_bundles(a, b)[0]["pixels"]["blank"], blank)

    def test_report_renders(self):
        with tempfile.TemporaryDirectory() as d:
            make_bundle(d, "lxa", bytes([1]) + bytes(32 * 16 - 1))
            make_bundle(d, "ref", bytes(32 * 16))
            rows = report.build(os.path.join(d, "run"))
            self.assertEqual(len(rows), 1)
            self.assertEqual(rows[0]["diff_pixels"], 1)
            self.assertTrue(os.path.exists(os.path.join(d, "run", "report.html")))
            if rows[0]["composite"]:
                self.assertTrue(os.path.exists(os.path.join(d, "run", rows[0]["composite"])))


class Findings(unittest.TestCase):
    def test_checked_in_findings_validate(self):
        import glob
        import yaml
        for p in glob.glob(os.path.join(ROOT, "doc", "findings", "*.yaml")):
            self.assertEqual(findings.validate(yaml.safe_load(open(p))), [], p)

    def test_finding_without_action_rejected(self):
        doc = {"scenario": "x", "findings": [{"id": "a", "category": "layout", "description": "d",
                                               "evidence": ["e"], "action": {}}]}
        self.assertTrue(findings.validate(doc))


if __name__ == "__main__":
    unittest.main()
