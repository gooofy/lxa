"""The pictures of lxa's own look (rdd/pictures.py, tests/pictures): a stand-in
for lxa leaves snapshots, so nothing is started here."""

import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(HERE)), "tools"))

from rdd import bundle, pictures, pylxa  # noqa: E402

PALETTE = [[170, 170, 170], [0, 0, 0], [255, 255, 255], [102, 136, 187]]
SCENARIO = "name: %s\napp:\n  sample: %s\n%ssteps:\n  - launch\n  - snapshot: page\n"


class PicturesTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.d = tmp.name
        self.root = os.path.join(self.d, "pictures")
        self.failed = os.path.join(self.d, "build", "pictures-failed")
        self.scenario = self.write("one")
        for name, value in (("PICTURES", self.root), ("scenarios", lambda: {"one": self.scenario})):
            p = mock.patch.object(pictures, name, value)
            p.start()
            self.addCleanup(p.stop)
        self.shows = {"page": self.picture()}
        self.result = {"ok": True, "look": pictures.LOOK}

    def write(self, name, sample="SimpleGad", more="", where="scenarios"):
        path = os.path.join(self.d, where, name + ".yaml")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(SCENARIO % (name, sample, more))
        return path

    @staticmethod
    def picture(changed=(), palette=PALETTE, size=(8, 4)):
        pens = bytearray(size[0] * size[1])
        for at in changed:
            pens[at] = 1
        return size[0], size[1], palette, bytes(pens)

    def run_rdd(self, update=False, names=()):
        """-> (exit code, output)"""
        def lxa(cmd, env, **_):
            self.env, out = env, cmd[cmd.index("rdd.backend_lxa") + 2]
            for snap, shown in self.shows.items():
                os.makedirs(os.path.join(out, snap))
                bundle.write_palette_png(os.path.join(out, snap, "screen.png"), *shown)
            with open(os.path.join(out, "result.json"), "w") as f:
                json.dump(self.result, f)
            return mock.Mock(stdout="what lxa said")
        with mock.patch.object(pictures.subprocess, "run", lxa), contextlib.redirect_stdout(io.StringIO()) as out:
            rc = pictures.run(list(names), update, os.path.join(self.d, "build"), 1)
        return rc, out.getvalue()

    def kept(self):
        return sorted(os.listdir(os.path.join(self.failed, "one"))) if os.path.isdir(os.path.join(self.failed, "one")) else []

    def test_the_same_picture_passes(self):
        self.assertEqual(self.run_rdd(update=True)[0], 0)
        self.assertEqual(os.listdir(os.path.join(self.root, "one")), ["page.png"])
        self.assertEqual(self.run_rdd(), (0, "PASS one\n"))
        self.assertEqual(self.env["LXA_TEST_LOOK"], pictures.LOOK)
        self.assertEqual(self.kept(), [])

    def test_one_pixel_is_a_difference(self):
        self.run_rdd(update=True)
        self.shows["page"] = self.picture([9, 18])
        rc, out = self.run_rdd()
        self.assertEqual(rc, 1)
        self.assertIn("FAIL one/page: 2 pixels differ, in 1,1 to 2,2", out)
        self.assertEqual(self.kept(), ["page-diff.png", "page.png"])
        for name in self.kept():
            self.assertIn(os.path.join(self.failed, "one", name), out)
        self.assertEqual(bundle.read_palette_png(os.path.join(self.failed, "one", "page.png"))[2], self.shows["page"][3])
        w, h, palette, pens = pictures.read(os.path.join(self.failed, "one", "page-diff.png"))
        self.assertEqual([i for i in range(w * h) if palette[pens[i]] == [255, 0, 0]], [9, 18])
        self.shows["page"] = self.picture()
        self.assertEqual(self.run_rdd()[0], 0)
        self.assertEqual(self.kept(), [], "of a difference that is gone nothing is left")

    def test_a_color_is_a_difference(self):
        """also one that no pixel has: a program may use the pen later"""
        self.run_rdd(update=True)
        for pen in (0, 3):
            palette = [list(c) for c in PALETTE]
            palette[pen] = [1, 2, 3]
            self.shows["page"] = self.picture(palette=palette)
            rc, out = self.run_rdd()
            self.assertEqual(rc, 1)
            self.assertIn("pen %d is [1, 2, 3], was %r" % (pen, PALETTE[pen]), out)

    def test_another_size_and_other_snapshots(self):
        self.run_rdd(update=True)
        self.shows = {"page": self.picture(size=(8, 5)), "more": self.picture()}
        rc, out = self.run_rdd()
        self.assertEqual(rc, 1)
        self.assertIn("one/page: is 8x5, was 8x4", out)
        self.assertIn("one/more: there is no picture of it", out)
        self.shows = {}
        self.assertIn("one/page: the run has no such snapshot", self.run_rdd()[1])

    def test_only_with_the_own_look(self):
        """A picture with another look would show that one's artwork."""
        for look in ("own", "/x/original.look", None):
            self.result = {"ok": True, "look": look}
            for update in (True, False):
                rc, out = self.run_rdd(update=update)
                self.assertEqual(rc, 1)
                self.assertIn("lxa ran with the look %s" % look, out)
        self.assertFalse(os.path.exists(self.root))

    def test_a_look_that_leaves_something_out(self):
        with mock.patch.object(pylxa, "check_look", side_effect=pylxa.LookError("x.look", "no pointer")):
            rc, out = self.run_rdd(update=True)
        self.assertEqual(rc, 1)
        self.assertIn("no pointer", out)
        self.assertFalse(os.path.exists(self.root))

    def test_a_run_that_fails_changes_nothing(self):
        self.run_rdd(update=True)
        self.shows["page"] = self.picture([1])
        self.result.update(ok=False, steps=[{"step": "launch", "ok": False}])
        self.assertEqual(self.run_rdd(update=True)[0], 1)
        self.assertEqual(self.run_rdd()[0], 1)
        self.assertEqual(pictures.read(os.path.join(self.root, "one", "page.png"))[3], self.picture()[3])

    def test_a_damaged_picture(self):
        """It is named, and the other pictures are compared nevertheless."""
        self.shows["zoom"] = self.picture()
        self.run_rdd(update=True)
        page = os.path.join(self.root, "one", "page.png")
        with open(page, "rb") as f:
            whole = f.read()
        self.shows["zoom"] = self.picture([1])
        for damaged in (b"", whole[:20], whole[:60], whole[:-30], whole.replace(b"PLTE", b"PLTX")):
            with open(page, "wb") as f:
                f.write(damaged)
            rc, out = self.run_rdd()
            self.assertEqual(rc, 1)
            self.assertIn("FAIL one/page: %s cannot be read\n" % page, out)
            self.assertIn("FAIL one/zoom: 1 pixels differ", out)
            with mock.patch.object(pictures, "ROOT", self.d):
                self.assertIn("one/page: %s cannot be read" % page, pictures.lint())
        self.run_rdd(update=True)
        self.assertEqual(self.run_rdd()[0], 0)

    def test_update(self):
        self.shows["old"] = self.picture()
        self.run_rdd(update=True)
        page = os.path.join(self.root, "one", "page.png")
        os.utime(page, (1, 1))
        del self.shows["old"]
        rc, out = self.run_rdd(update=True)
        self.assertEqual(rc, 0)
        self.assertEqual(os.stat(page).st_mtime, 1, "the same picture is not written again")
        self.assertIn("removed", out)
        self.assertEqual(os.listdir(os.path.join(self.root, "one")), ["page.png"])
        self.shows["page"] = self.picture([3])
        self.assertIn(page, self.run_rdd(update=True)[1])
        self.assertEqual(pictures.read(page)[3], self.shows["page"][3])

    def test_names(self):
        self.assertEqual(self.run_rdd(update=True, names=["one"])[0], 0)
        rc, out = self.run_rdd(names=["two"])
        self.assertEqual(rc, 1)
        self.assertIn("two: is not a scenario with pictures", out)

    def test_an_app_that_is_not_here_is_skipped(self):
        with mock.patch.object(pictures.golden, "not_installed", return_value="X not installed"):
            self.assertEqual(self.run_rdd(), (77, "SKIP one: X not installed\n"))

    def test_which_scenarios(self):
        """none that shows a program that is not free, or fonts of the Workbench 3.1"""
        for sample, more, public in (("SimpleGad", "", True), ("Other/Program", "", False),
                                     ("SimpleGad", "wb31: true\n", False), ("SimpleGad", "fonts: wb31\n", False)):
            self.assertEqual(pictures.is_public(self.write("x", sample, more)), public, (sample, more))
        path = self.write("x")
        with open(path, "w") as f:
            f.write((SCENARIO % ("x", "SimpleGad", "")).replace("page", "{name: page, screen: false}"))
        self.assertFalse(pictures.is_public(path), "it has no picture")

    def test_a_program_with_the_pointer_of_3_1(self):
        path = self.write("x")
        self.assertTrue(pictures.is_public(path))
        with mock.patch.dict(pictures.HAS_ARTWORK, {"SimpleGad": "a copy of the pointer"}):
            self.assertFalse(pictures.is_public(path))

    def test_lint(self):
        root = mock.patch.object(pictures, "ROOT", self.d)
        root.start()
        self.addCleanup(root.stop)
        self.run_rdd(update=True)
        self.assertEqual(pictures.lint(), [])
        page = os.path.join(self.root, "one", "page.png")
        with open(page, "rb") as f:
            data = f.read()
        with open(page, "wb") as f:
            f.write(data[:-12] + b"\0\0\0\1tEXtx\0\0\0\0" + data[-12:])
        self.assertIn("one/page.png: has a tEXt chunk", pictures.lint()[0])
        with open(page, "wb") as f:
            f.write(data)
        os.mkdir(os.path.join(self.root, "gone"))
        with mock.patch.object(pictures, "scenarios", lambda: {"one": self.scenario, "new": self.scenario}):
            self.assertEqual(pictures.lint(), ["gone: no public scenario has this name", "new: has no pictures (rdd pictures --update new)"])
        os.rmdir(os.path.join(self.root, "gone"))
        subprocess.run(["git", "init", "-q", self.d], check=True)
        self.assertIn("git does not track one/page.png", pictures.lint()[0])


class RealTest(unittest.TestCase):
    def test_the_repository(self):
        self.assertEqual(pictures.lint(), [])


if __name__ == "__main__":
    unittest.main()
