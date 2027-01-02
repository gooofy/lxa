"""Phase 215: golden promotion and the ratchet check."""
import contextlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from rdd import appfiles, backend_lxa, captures, compare, golden, scenario  # noqa: E402
from rdd.scenario import Scenario, ScenarioError  # noqa: E402
from test_compare import DEFAULT_LOOK, UNUSABLE, make_bundle  # noqa: E402

PENS_REF = bytes([0] * 512)


def pens(n_diff):
    p = bytearray(PENS_REF)
    for i in range(n_diff):
        p[i] = 1
    return bytes(p)


class Golden(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp()
        env = mock.patch.dict(os.environ, LXA_PRIVATE_GOLDENS=os.path.join(self.d, "private"))
        env.start()
        self.addCleanup(env.stop)
        self.private = os.path.join(self.d, "private")
        subprocess.run(["git", "init", "-q", self.private], check=True)
        self.scn = os.path.join(self.d, "s.yaml")
        with open(self.scn, "w") as f:
            f.write("name: s\napp:\n  sample: Tests/Dos/HelloWorld\nsteps:\n  - launch\n  - snapshot: startup\n")
        self.ref = make_bundle(self.d, "ref", PENS_REF)
        self.lxa = make_bundle(self.d, "lxa", pens(5), wbor_top=11)
        with open(os.path.join(self.d, "run", "s", "ref", "result.json"), "w") as f:
            json.dump({"ok": True, "snapshots": ["startup"]}, f)
        self.root = os.path.join(self.d, "golden")
        self.gdir = golden.promote(self.scn, os.path.join(self.d, "run"), 223, root=self.root)
        with open(os.path.join(self.gdir, "golden.json")) as f:
            self.g = json.load(f)

    def tearDown(self):
        shutil.rmtree(self.d)

    def eval_lxa(self, lpath):
        res, _ = compare.compare_bundles(lpath, os.path.join(self.gdir, "ref", "startup"),
                                         os.path.join(captures.pictures_dir(self.gdir), "startup"))
        return golden.evaluate(self.g, "startup", res)

    def test_promote_records_ratchet(self):
        e = self.g["snapshots"]["startup"]
        self.assertEqual(self.g["app"], "HelloWorld")
        self.assertEqual(e["pixel_budget"], 5)
        self.assertEqual(e["pixel_phase"], 223)
        self.assertEqual([(k["field"], k["lxa"], k["phase"]) for k in e["known_tree_diffs"]],
                         [("wbor", [4, 11, 4, 2], 223)])
        self.assertEqual(sorted(os.listdir(os.path.join(self.gdir, "ref", "startup"))),
                         ["meta.json", "palette.json", "stdout.txt", "tree.json"])
        self.assertEqual(os.listdir(os.path.join(self.private, "HelloWorld", "s", "ref", "startup")), ["screen.png"])

    def test_a_golden_whose_app_lacks_files_is_skipped(self):
        apps, meta = os.path.join(self.d, "apps"), os.path.join(self.d, "meta")
        for d in (os.path.join(apps, "a"), meta, os.path.join(self.d, "g")):
            os.makedirs(d)
        with open(os.path.join(meta, "a.json"), "w") as f:
            json.dump({"dir": "a", "executable": "a"}, f)
        gdir = os.path.join(self.d, "g")
        shutil.copy(os.path.join(self.gdir, "golden.json"), gdir)
        with open(os.path.join(gdir, "scenario.yaml"), "w") as f:
            f.write("name: s\napp: {manifest: a, needs: [Fonts/x]}\nsteps: [launch]\n")
        out = io.StringIO()
        with mock.patch.object(scenario, "APPS_META", meta), mock.patch.object(scenario, "APPS_DIR", apps), \
                contextlib.redirect_stdout(out):
            self.assertEqual(golden.check(gdir), 77)
        self.assertIn("Fonts/x", out.getvalue())

    def test_same_lxa_passes(self):
        self.assertEqual(self.eval_lxa(self.lxa), ([], []))

    def test_injected_regressions_fail(self):
        d2 = os.path.join(self.d, "r1")
        os.makedirs(d2)
        worse_px = make_bundle(d2, "lxa", pens(9), wbor_top=11)
        fails, _ = self.eval_lxa(worse_px)
        self.assertEqual(len(fails), 1)
        self.assertIn("9 pixels differ, budget 5", fails[0])
        d3 = os.path.join(self.d, "r2")
        os.makedirs(d3)
        moved = make_bundle(d3, "lxa", pens(5), wbor_top=11, gadget_top=21)
        fails, _ = self.eval_lxa(moved)
        self.assertTrue(any("new tree diff" in f and ".top" in f for f in fails), fails)
        d4 = os.path.join(self.d, "r3")
        os.makedirs(d4)
        other = make_bundle(d4, "lxa", pens(5), wbor_top=12)   # still wrong, differently
        fails, _ = self.eval_lxa(other)
        self.assertTrue(any("wbor" in f for f in fails), fails)

    def test_improvement_asks_to_tighten(self):
        d2 = os.path.join(self.d, "i")
        os.makedirs(d2)
        better = make_bundle(d2, "lxa", pens(0))
        fails, tighten = self.eval_lxa(better)
        self.assertEqual(fails, [])
        self.assertEqual(len(tighten), 2)

    def file_bundle(self, name, side, content):
        """A bundle as eval_lxa reads it, with one saved file."""
        d = os.path.join(self.d, name)
        app = os.path.join(d, "app")
        os.makedirs(app, exist_ok=True)
        out = make_bundle(d, side, PENS_REF)
        with open(os.path.join(app, "f"), "wb") as f:
            f.write(content)
        records = appfiles.collect(app, [appfiles.normalise("f")], out, True)
        with open(os.path.join(out, "meta.json")) as f:
            meta = json.load(f)
        meta["app_files"] = records
        with open(os.path.join(out, "meta.json"), "w") as f:
            json.dump(meta, f)
        return out

    def files_result(self, name, lxa, ref=b"good"):
        rpath = self.file_bundle(name + "-r", "ref", ref)
        return compare.compare_bundles(self.file_bundle(name + "-l", "lxa", lxa), rpath)[0]

    def test_file_ratchet_holds_the_exact_lxa_value(self):
        bad = self.files_result("bad", b"evil")
        worse = self.files_result("worse", b"ugly")      # same path and kind, other bytes
        good = self.files_result("good", b"good")
        g = {"snapshots": {"startup": {"known_file_diffs": []}}}
        fails, _ = golden.evaluate(g, "startup", bad)
        self.assertEqual(len(fails), 1)
        self.assertIn("new file diff f content", fails[0])
        g["snapshots"]["startup"]["known_file_diffs"] = [
            {"path": "f", "kind": "content", "lxa": bad["files"][0]["lxa"], "phase": 223}]
        self.assertEqual(golden.evaluate(g, "startup", bad), ([], []))
        fails, tighten = golden.evaluate(g, "startup", worse)
        self.assertEqual((len(fails), len(tighten)), (1, 1))
        fails, tighten = golden.evaluate(g, "startup", good)
        self.assertEqual(fails, [])
        self.assertEqual(tighten, ["startup: known file diff gone: f content (phase 223)"])

    def put_run(self, lxa, ref=b"good"):
        for side, content in (("ref", ref), ("lxa", lxa)):
            out = self.file_bundle("p-" + side, side, content)
            dst = os.path.join(self.d, "run", "s", side, "startup")
            shutil.rmtree(dst)
            shutil.copytree(out, dst)

    def promote(self, phase):
        for args in (["add", "-A"], ["commit", "-q", "--allow-empty", "-m", "x"]):      # as promote asks for
            subprocess.run(["git", "-C", self.private, "-c", "user.name=x", "-c", "user.email=x", *args], check=True)
        golden.promote(self.scn, os.path.join(self.d, "run"), phase, root=self.root)
        with open(os.path.join(self.gdir, "golden.json")) as f:
            return json.load(f)

    def test_promote_keeps_phases_and_lint_checks_them(self):
        self.put_run(b"evil")
        g = self.promote(223)
        entry = g["snapshots"]["startup"]
        self.assertEqual([(k["path"], k["kind"], k["lxa"]["size"], k["phase"]) for k in entry["known_file_diffs"]],
                         [("f", "content", 4, 223)])
        self.assertNotIn("files_known_diff", entry)
        self.assertTrue(os.path.exists(os.path.join(self.gdir, "ref", "startup", "files", "0.bin")))
        self.assertEqual(self.promote(224)["snapshots"]["startup"]["known_file_diffs"][0]["phase"], 223)
        self.put_run(b"ugly")
        g = self.promote(224)
        self.assertEqual(g["snapshots"]["startup"]["known_file_diffs"][0]["phase"], 224)
        rm = os.path.join(self.d, "roadmap.md")
        with open(rm, "w") as f:
            f.write("### Phase 223 — x\n")
        probs = golden.lint(self.root, rm)
        self.assertEqual([p for p in probs if "file diff" in p],
                         ["HelloWorld/s: file diff f owned by unscheduled phase 224"])

    def snapshot_of_golden(self):
        out = {}
        for root, _, files in os.walk(self.root):
            for name in files:
                with open(os.path.join(root, name), "rb") as f:
                    out[os.path.relpath(os.path.join(root, name), self.root)] = f.read()
        return out

    def test_failed_promote_leaves_the_golden_alone(self):
        before = self.snapshot_of_golden()
        self.put_run(b"evil", ref=b"a new reference")
        shutil.rmtree(os.path.join(self.d, "run", "s", "lxa", "startup"))
        with self.assertRaisesRegex(RuntimeError, "no lxa bundle"):
            self.promote(224)
        self.assertEqual(self.snapshot_of_golden(), before)
        self.assertEqual(os.listdir(os.path.dirname(self.gdir)), ["s"])

    def test_promote_refuses_orphaned_content(self):
        before = self.snapshot_of_golden()
        stray = os.path.join(self.d, "run", "s", "ref", "startup", "files")
        os.makedirs(stray)
        with open(os.path.join(stray, "0.bin"), "wb") as f:
            f.write(b"compiled")
        with self.assertRaisesRegex(RuntimeError, "not listed"):
            self.promote(224)
        self.assertEqual(self.snapshot_of_golden(), before)

    COLOURS = ((0, 0, 0), (255, 255, 255), (0, 0, 0), (102, 136, 187))

    def colours(self, *changes, by_colour=None, pixels=PENS_REF):
        """The comparison of an lxa bundle with those pens changed: {pen: colour}."""
        pal = list(self.COLOURS)
        for pen, colour in changes:
            pal[pen] = colour
        d = tempfile.mkdtemp(dir=self.d)
        return compare.compare_bundles(make_bundle(d, "lxa", pixels, palette=tuple(pal), by_colour=by_colour),
                                       make_bundle(d, "ref", pixels, palette=self.COLOURS, by_colour=by_colour))[0]

    def test_a_wrong_colour_fails_whether_the_picture_shows_it_or_not(self):
        g = {"snapshots": {"startup": {}}}
        self.assertEqual(golden.evaluate(g, "startup", self.colours()), ([], []))
        for pen in (0, 3):          # the picture has pen 0 only
            self.assertEqual(golden.evaluate(g, "startup", self.colours((pen, (9, 9, 9)))),
                             (["startup: new colour of pen %d lxa=[9, 9, 9] ref=%r" % (pen, list(self.COLOURS[pen]))], []))

    def test_pens_nobody_sees_do_not_count_where_they_depend_on_time(self):
        g = {"snapshots": {"startup": {}}}
        self.assertEqual(golden.evaluate(g, "startup", self.colours((3, (9, 9, 9))), racing_pens=True), ([], []))
        fails, _ = golden.evaluate(g, "startup", self.colours((0, (9, 9, 9))), racing_pens=True)
        self.assertEqual(len(fails), 1)

    def test_by_colour_counts_the_pixels_not_the_palette(self):
        g = {"snapshots": {"startup": {}}}
        self.assertEqual(golden.evaluate(g, "startup", self.colours((3, (9, 9, 9)), by_colour="why")), ([], []))
        self.assertEqual(golden.evaluate(g, "startup", self.colours((0, (9, 9, 9)), by_colour="why")),
                         (["startup: 512 pixels differ, budget 0"], []))

    def test_a_palette_on_one_side_only_fails(self):
        g = {"snapshots": {"startup": {}}}
        lxa, ref = make_bundle(self.d, "lxa", PENS_REF), make_bundle(self.d, "ref", PENS_REF)
        os.remove(os.path.join(lxa, "palette.json"))
        self.assertEqual(golden.evaluate(g, "startup", compare.compare_bundles(lxa, ref)[0]),
                         (["startup: new number of colours lxa=0 ref=4"], []))
        for side in (lxa, ref):     # a snapshot without a picture
            for name in ("palette.json", "screen.png"):
                if os.path.exists(os.path.join(side, name)):
                    os.remove(os.path.join(side, name))
        self.assertEqual(golden.evaluate(g, "startup", compare.compare_bundles(lxa, ref)[0]), ([], []))

    def test_a_picture_on_one_side_only_cannot_be_compared(self):
        for lacks in ("lxa", "ref"):
            sides = {b: make_bundle(self.d, b, PENS_REF) for b in ("lxa", "ref")}
            os.remove(os.path.join(sides[lacks], "screen.png"))
            with self.assertRaisesRegex(appfiles.CompareError, "has a picture"):
                compare.compare_bundles(sides["lxa"], sides["ref"])

    def test_lint_notices_another_scenario_that_is_compared_by_colour(self):
        path = os.path.join(self.d, "s.yaml")
        for name, option, n in (("new", ', by_colour: "why"', 1), ("workflow-protracker41", ', by_colour: "why"', 0),
                                ("new", "", 0)):
            with open(path, "w") as f:
                f.write("name: %s\napp: {sample: SimpleGad}\nsteps:\n  - launch\n  - snapshot: {name: a%s}\n" % (name, option))
            self.assertEqual(len(golden._by_colour_problems([path])), n, (name, option))

    def test_lint_wants_the_wall_clock_for_gallery_pictures_only(self):
        """what runs on the host's clock is never the same twice"""
        path = os.path.join(self.d, "s.yaml")
        for option, n in (('wall_clock: "why"\n', 1), ("", 0)):
            with open(path, "w") as f:
                f.write(option + "app: {sample: SimpleGad}\nsteps:\n  - launch\n  - frames: 9\n")
            self.assertEqual(len(golden._wall_clock_problems([path])), n, option)
        self.assertEqual(golden._wall_clock_problems([os.path.join(ROOT, "tests/scenarios/gallery/SysInfo.yaml")]), [])

    def test_wall_clock_says_why_and_takes_frames(self):
        path = os.path.join(self.d, "s.yaml")
        for clock, step, good in (('"why"', "frames: 9", True), ("true", "frames: 9", False), ('" "', "frames: 9", False),
                                  ('"why"', "wait_idle: {timeout: 9}", False), ('"why"', 'menu: "a/b"', False),
                                  ('"why"', 'type: {text: a, burst: "why"}', False), ('"why"', "type: a", True)):
            with open(path, "w") as f:
                f.write("wall_clock: %s\napp: {sample: SimpleGad}\nsteps:\n  - launch\n  - %s\n" % (clock, step))
            if good:
                self.assertEqual(Scenario(path).wall_clock, "why")
            else:
                with self.assertRaises(ScenarioError, msg=(clock, step)):
                    Scenario(path)

    def test_only_a_scenario_on_the_wall_clock_waits_by_frames(self):
        # a run with LXA_REALTIME_CLOCK, for debugging, waits until the program has drawn
        from rdd.pylxa import Lxa
        for env, asked in (("1", False), ("0", True), ("0", False)):
            with mock.patch.dict(os.environ, LXA_REALTIME_CLOCK=env), Lxa(wall_clock=asked) as lxa:
                self.assertEqual((bool(lxa.lib.lxa_is_deterministic()), lxa.wall_clock), (env == "0" and not asked, asked))

    def test_known_colours_are_a_ratchet(self):
        wrong, other = self.colours((3, (9, 9, 9))), self.colours((3, (8, 8, 8)))
        g = {"snapshots": {"startup": {"known_palette_diffs": [dict(wrong["palette"][0], phase=223)]}}}
        self.assertEqual(golden.evaluate(g, "startup", wrong), ([], []))
        fails, tighten = golden.evaluate(g, "startup", other)
        self.assertEqual((len(fails), len(tighten)), (1, 1))
        self.assertEqual(golden.evaluate(g, "startup", self.colours()),
                         ([], ["startup: known colour difference gone: pen 3 (phase 223)"]))

    def test_promote_records_colours_and_lint_checks_their_phases(self):
        def run(colour):
            make_bundle(self.d, "lxa", PENS_REF, palette=self.COLOURS[:3] + (colour,))
            return self.promote(224)["snapshots"]["startup"]["known_palette_diffs"]
        self.assertEqual(self.g["snapshots"]["startup"]["known_palette_diffs"], [])
        self.assertEqual(run((9, 9, 9)), [{"pen": 3, "lxa": [9, 9, 9], "ref": [102, 136, 187], "phase": 224}])
        golden_json = os.path.join(self.gdir, "golden.json")
        with open(golden_json) as f:
            g = json.load(f)
        g["snapshots"]["startup"]["known_palette_diffs"][0]["phase"] = 223
        with open(golden_json, "w") as f:
            json.dump(g, f)
        self.assertEqual(run((9, 9, 9))[0]["phase"], 223)       # keeps its owner
        self.assertEqual(run((8, 8, 8))[0]["phase"], 224)
        rm = os.path.join(self.d, "roadmap.md")
        with open(rm, "w") as f:
            f.write("### Phase 223 — x\n")
        self.assertEqual([p for p in golden.lint(self.root, rm) if "colour" in p],
                         ["HelloWorld/s: colour of pen 3 owned by unscheduled phase 224"])

    def test_promote_and_check_leave_out_pens_numbered_at_random(self):
        with open(self.scn, "a") as f:
            f.write('  - snapshot: {name: later, by_colour: "the order"}\n')
        make_bundle(self.d, "lxa", PENS_REF, palette=self.COLOURS[:3] + ((9, 9, 9),))
        self.assertEqual(self.promote(224)["snapshots"]["startup"]["known_palette_diffs"], [])

    def test_lint(self):
        rm = os.path.join(self.d, "roadmap.md")
        with open(rm, "w") as f:
            f.write("### Phase 223 — x\n")
        os.mkdir(os.path.join(self.private, "look"))
        shutil.copy(DEFAULT_LOOK, os.path.join(self.private, "look", "original.look"))
        subprocess.run(["git", "-C", self.private, "add", "-A"], check=True)
        self.assertEqual(golden.lint(self.root, rm), [])
        self.g["disabled"] = {"phase": 999, "reason": "x"}
        with open(os.path.join(self.gdir, "golden.json"), "w") as f:
            json.dump(self.g, f)
        self.assertEqual(len(golden.lint(self.root, rm)), 1)


class TwoGroups(unittest.TestCase):
    """Pictures are compared with the look of AmigaOS 3.1 only; without them, or
    without that look, everything else is compared in lxa's own look."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.d = tmp.name
        self.private = os.path.join(self.d, "private")
        subprocess.run(["git", "init", "-q", self.private], check=True)
        env = mock.patch.dict(os.environ, LXA_PRIVATE_GOLDENS=self.private)
        env.start()
        self.addCleanup(env.stop)
        self.look = os.path.join(self.private, "look", "original.look")
        os.mkdir(os.path.dirname(self.look))
        shutil.copy(DEFAULT_LOOK, self.look)        # any that lxa can use
        self.scn = os.path.join(self.d, "s.yaml")
        self.scenario()
        self.bundle("ref", PENS_REF)
        with open(os.path.join(self.d, "run", "s", "ref", "result.json"), "w") as f:
            json.dump({"ok": True, "snapshots": ["startup"]}, f)

    def scenario(self, more="", sample="Tests/Dos/HelloWorld"):
        wait = "  - wait_window: {}\n" if sample == "SimpleGad" else ""
        with open(self.scn, "w") as f:
            f.write("name: s\napp:\n  sample: %s\nsteps:\n  - launch\n%s  - snapshot: startup\n%s" % (sample, wait, more))

    def bundle(self, side, pixels, stdout="x", **kw):
        out = make_bundle(self.d, side, pixels, **kw)
        with open(os.path.join(out, "stdout.txt"), "w") as f:
            f.write(stdout)

    def promote(self):
        self.gdir = golden.promote(self.scn, os.path.join(self.d, "run"), 223, root=os.path.join(self.d, "golden"))

    def check(self, pixels, more=(), **kw):
        """golden.check() with an lxa that leaves this bundle -> (exit code, look it was started with, output)"""
        looks = []

        def lxa(cmd, **_):
            looks.append(cmd[cmd.index("--look") + 1])
            self.bundle("lxa", pixels, look=looks[0], **kw)
            shutil.copytree(os.path.join(self.d, "run", "s", "lxa", "startup"), os.path.join(cmd[4], "startup"))
            for snap in more:
                shutil.copytree(os.path.join(self.d, "run", "s", "lxa", snap), os.path.join(cmd[4], snap))
            with open(os.path.join(cmd[4], "result.json"), "w") as f:
                json.dump({"ok": True, "steps": []}, f)
            return mock.Mock(stdout="")
        with mock.patch.object(golden.subprocess, "run", lxa), contextlib.redirect_stdout(io.StringIO()) as out:
            rc = golden.check(self.gdir)
        return rc, "".join(looks), out.getvalue()

    def test_with_everything_the_pictures_are_compared(self):
        self.bundle("lxa", PENS_REF)
        self.promote()
        self.assertEqual(self.check(PENS_REF), (0, "original", "PASS HelloWorld/s\n"))
        rc, _, out = self.check(pens(1))
        self.assertEqual(rc, 1)
        self.assertIn("1 pixels differ, budget 0", out)

    def test_without_pictures_or_look_the_rest_is_compared(self):
        self.bundle("lxa", PENS_REF)
        self.promote()
        no_look, hidden = "no look/original.look", os.path.join(self.d, "hidden")
        for moved, why in ((self.look, no_look), (captures.pictures_dir(self.gdir), "no reference pictures")):
            os.rename(moved, hidden)
            rc, look, out = self.check(pens(100))
            self.assertEqual((rc, look), (0, "own"), out)
            self.assertRegex(out, "^PASS HelloWorld/s without its pictures: %s" % why)
            for wrong, what in ((dict(gadget_top=21), "new tree diff"), (dict(stdout="y"), "stdout differs"),
                                (dict(palette=((0, 0, 0),) * 4), "new colour of pen 1")):
                rc, _, out = self.check(PENS_REF, **wrong)
                self.assertEqual(rc, 1)
                self.assertIn(what, out)
            os.rename(hidden, moved)

    def test_other_pictures_fail(self):
        self.bundle("lxa", PENS_REF)
        self.promote()
        shot = os.path.join(captures.pictures_dir(self.gdir), "startup", "screen.png")
        with open(shot, "ab") as f:
            f.write(b"x")
        rc, look, out = self.check(PENS_REF)
        self.assertEqual((rc, look), (1, ""))
        self.assertRegex(out, "the reference pictures in .* are not those golden.json was made with")

    def test_no_color_is_compared_by_colour_without_pictures(self):
        """Which of them a pixel has nobody can say then, and the line says so."""
        self.scenario('  - snapshot: {name: later, by_colour: "the speed"}\n')
        for side in ("ref", "lxa"):
            self.bundle(side, PENS_REF)
            shutil.copytree(os.path.join(self.d, "run", "s", side, "startup"), os.path.join(self.d, "run", "s", side, "later"))
            meta = os.path.join(self.d, "run", "s", side, "later", "meta.json")
            with open(meta) as f:
                m = dict(json.load(f), by_colour="the speed")
            with open(meta, "w") as f:
                json.dump(m, f)
        with open(os.path.join(self.d, "run", "s", "ref", "result.json"), "w") as f:
            json.dump({"ok": True, "snapshots": ["startup", "later"]}, f)
        self.promote()
        self.assertNotIn("color", self.check(PENS_REF, more=["later"])[2])
        os.remove(self.look)
        rc, _, out = self.check(PENS_REF, more=["later"])
        self.assertEqual(rc, 0, out)
        self.assertIn("PASS HelloWorld/s without its pictures and all colors: no look/original.look", out)

    def test_output_that_shows_the_look(self):
        self.scenario('prints_look: {lines: "(?<=^glyph )[01]+", why: "x"}\n')
        self.bundle("ref", PENS_REF, stdout="glyph 01 at 3\nsize 8\n")
        self.bundle("lxa", PENS_REF, stdout="glyph 01 at 3\nsize 8\n")
        self.promote()
        self.assertEqual(self.check(PENS_REF, stdout="glyph 11 at 3\nsize 8\n")[0], 1, "with the look of 3.1 it counts")
        os.remove(self.look)
        rc, _, out = self.check(PENS_REF, stdout="glyph 11 at 3\nsize 8\n")
        self.assertEqual(rc, 0)
        self.assertIn("without its pictures and the output that shows the look", out)
        for wrong in ("glyph 11 at 3\nsize 9\n", "glyph 11 at 4\nsize 8\n", "size 8\n", "glyph 11 at 3\nglyph 11 at 3\nsize 8\n"):
            self.assertEqual(self.check(PENS_REF, stdout=wrong)[0], 1, wrong)
        for bad in ('"x"', '{lines: "("}', '{lines: "(", why: x}', '{lines: "", why: x}', '{lines: "x*", why: x}'):
            self.scenario("prints_look: %s\n" % bad)
            with self.assertRaisesRegex(scenario.ScenarioError, "prints_look"):
                scenario.Scenario(self.scn)

    def test_promote_takes_no_pixels_of_another_look(self):
        self.bundle("lxa", PENS_REF, look="own")
        with self.assertRaisesRegex(golden.PromoteRefused, "original look"):
            self.promote()
        self.assertFalse(os.path.exists(os.path.join(self.d, "golden", "HelloWorld", "s")))

    def run_lxa(self, look=None):
        """lxa itself runs the scenario -> (result, meta.json of its bundle)"""
        out = os.path.join(self.d, "run", "s", "lxa")
        shutil.rmtree(out, ignore_errors=True)
        result = backend_lxa.run(scenario.Scenario(self.scn), out, look=look)
        try:
            with open(os.path.join(out, "startup", "meta.json")) as f:
                return result, json.load(f)
        except FileNotFoundError:
            return result, None

    def test_a_bundle_says_which_look_lxa_had(self):
        self.scenario(sample="SimpleGad")
        for look, want in ((None, "original"), ("original", "original"), ("own", "own")):
            result, meta = self.run_lxa(look)
            self.assertTrue(result["ok"], result)
            self.assertEqual(meta["look"], want)

    def test_an_original_look_that_lxa_cannot_use(self):
        """It is no reason to skip anything or to compare with lxa's own look: the run
        fails with lxa's reason, and so do the golden and promote."""
        self.bundle("lxa", PENS_REF)
        self.promote()
        gdir = self.gdir
        for args in (("add", "-A", "-f"), ("-c", "user.name=x", "-c", "user.email=x", "commit", "-q", "-m", "x")):
            subprocess.run(["git", "-C", self.private, *args], check=True)
        for text, reason in UNUSABLE:
            with self.subTest(text):
                with open(self.look, "w") as f:
                    f.write(text)
                told = "the look %s cannot be used: %s" % (self.look, reason)
                with contextlib.redirect_stdout(io.StringIO()) as out:
                    self.assertEqual(golden.check(gdir), 1)
                self.assertIn("FAIL HelloWorld/s: lxa run failed: %s\n" % told, out.getvalue())
                self.assertNotIn("PASS", out.getvalue())
                result, meta = self.run_lxa()
                self.assertEqual((result["ok"], result["error"], meta), (False, told, None))
                with self.assertRaisesRegex(RuntimeError, re.escape(told)):
                    self.promote()
                self.assertEqual(os.listdir(os.path.dirname(gdir)), ["s"])


class Repository(unittest.TestCase):
    def test_repo_goldens_lint_clean(self):
        self.assertEqual(golden.lint(), [])
        self.assertGreaterEqual(len(golden.all_goldens()), 4)


if __name__ == "__main__":
    unittest.main()
