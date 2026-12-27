"""Captures of programs that are not freely licensed stay out of the repository."""
import contextlib
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from rdd import __main__ as cli, captures, corpus, golden, rundir, scenario  # noqa: E402
from test_compare import make_bundle  # noqa: E402

LICENCES = {"Paid": {"licence": {"name": "commercial"}},
            "Open": {"licence": {"name": "MIT", "stated_in": "LICENSE"}},
            "Shown": {"licence": {"name": "freeware", "stated_in": "ReadMe"}, "public": True},
            "Silent": {}}


def put(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    return path


class Licence(unittest.TestCase):
    def test_what_counts_as_free(self):
        for name, free in (("Paid", False), ("Open", True), ("Shown", True), ("Silent", False)):
            self.assertIs(corpus.is_free(LICENCES[name]), free, name)
        for m in ({"licence": {"name": "MIT"}}, {"licence": {"name": "shareware", "stated_in": "ReadMe"}},
                  {"licence": "MIT"}, {"public": "true"}, {"licence": {"name": "not MIT", "stated_in": "x"}}):
            self.assertFalse(corpus.is_free(m), m)

    def test_the_catalogue(self):
        apps = corpus.load()
        free = {n for n, m in apps.items() if corpus.is_free(m)}
        self.assertEqual(free, {n for n, m in apps.items() if corpus.is_public(m)} | {"AQB"})


class Place(unittest.TestCase):
    def setUp(self):
        self.d = os.path.realpath(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.d)

    def test_a_worktree_finds_the_place_of_the_main_checkout(self):
        repo, tree = os.path.join(self.d, "repo"), os.path.join(self.d, "far", "away", "tree")
        git = ["git", "-c", "user.name=x", "-c", "user.email=x", "-C", repo]
        subprocess.run(["git", "init", "-q", repo], check=True)
        subprocess.run(git + ["commit", "-q", "--allow-empty", "-m", "x"], check=True)
        subprocess.run(git + ["worktree", "add", "-q", tree], check=True, stderr=subprocess.DEVNULL)
        self.assertEqual(captures.main_checkout(repo), repo)
        self.assertEqual(captures.main_checkout(tree), repo)
        self.assertEqual(captures.main_checkout(self.d), self.d)

    def test_default_and_override(self):
        with mock.patch.dict(os.environ):
            os.environ.pop("LXA_PRIVATE_GOLDENS", None)
            self.assertEqual(captures.private_root(),
                             os.path.join(os.path.dirname(captures.main_checkout()), "lxa-private-goldens"))
            os.environ["LXA_PRIVATE_GOLDENS"] = self.d
            self.assertEqual(captures.private_root(), self.d)
            self.assertIsNone(captures.private_root_problem())
            os.environ["LXA_PRIVATE_GOLDENS"] = os.path.join(ROOT, "tests", "golden")
            self.assertIn("inside the repository", captures.private_root_problem())


class Private(unittest.TestCase):
    def setUp(self):
        self.d = os.path.realpath(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.d)
        self.root, self.priv = os.path.join(self.d, "golden"), os.path.join(self.d, "private")
        meta, apps = os.path.join(self.d, "meta"), os.path.join(self.d, "apps")
        for name, licence in LICENCES.items():
            put(os.path.join(meta, name + ".json"), json.dumps({"dir": name, "executable": "x", **licence}))
            os.makedirs(os.path.join(apps, name))
        for p in (mock.patch.object(scenario, "APPS_META", meta), mock.patch.object(scenario, "APPS_DIR", apps),
                  mock.patch.dict(os.environ, LXA_PRIVATE_GOLDENS=self.priv)):
            p.start()
            self.addCleanup(p.stop)
        for side in ("ref", "lxa"):
            make_bundle(self.d, side, bytes([0] * 512))
        put(os.path.join(self.d, "run", "s", "ref", "result.json"), '{"ok": true, "snapshots": ["startup"]}')
        self.roadmap = put(os.path.join(self.d, "roadmap.md"), "### Phase 223 x\n")

    def promote(self, app, phase=223):
        if app == "sample":
            line = "{sample: Tests/Dos/HelloWorld}"
        else:
            line = "{manifest: %s}" % app
        scn = put(os.path.join(self.d, "s.yaml"), "name: s\napp: %s\nsteps: [launch, {snapshot: startup}]\n" % line)
        return golden.promote(scn, os.path.join(self.d, "run"), phase, root=self.root)

    def check(self, gdir):
        """golden.check up to the lxa run -> (exit code, "run" when it got there; output)"""
        with mock.patch.object(golden, "check_run", return_value="run"), \
                contextlib.redirect_stdout(io.StringIO()) as out:
            return golden.check(gdir), out.getvalue()

    def lint(self):
        return golden.lint(self.root, self.roadmap)

    def test_promote_puts_captures_where_they_belong(self):
        for app, outside in (("Paid", True), ("Silent", True), ("Open", False), ("Shown", False), ("sample", False)):
            gdir = self.promote(app)
            ref = os.path.join(self.priv, app, "s", "ref") if outside else os.path.join(gdir, "ref")
            self.assertEqual(captures.ref_dir(gdir), ref)
            self.assertTrue(os.path.isfile(os.path.join(ref, "startup", "screen.png")), app)
            self.assertEqual(set(os.listdir(gdir)), {"golden.json", "scenario.yaml"} | (set() if outside else {"ref"}))
            with open(os.path.join(gdir, "golden.json")) as f:
                self.assertEqual(json.load(f)["ref_sha256"], captures.checksum(ref))
            self.assertEqual(self.check(gdir), ("run", ""))
        self.assertEqual(sorted(os.listdir(self.priv)), ["Paid", "Silent"])
        self.assertEqual(self.lint(), [])

    def test_promote_again_replaces_and_leaves_nothing_behind(self):
        gdir = self.promote("Paid")
        put(os.path.join(captures.ref_dir(gdir), "old"), "x")
        put(os.path.join(gdir, "ref", "old"), "x")
        self.promote("Paid")
        self.assertEqual(os.listdir(os.path.join(self.priv, "Paid", "s")), ["ref"])
        self.assertEqual(os.listdir(captures.ref_dir(gdir)), ["startup"])
        self.assertEqual(self.lint(), [])

    def test_a_failed_promote_changes_neither_place(self):
        gdir = self.promote("Paid")
        before = {p: captures.checksum(p) for p in (self.root, self.priv)}
        rename = os.rename

        def last_step_fails(src, dst):
            if dst == gdir and ".promote-" in src and not src.endswith("-old"):
                raise OSError("disk full")
            rename(src, dst)
        put(os.path.join(self.d, "run", "s", "ref", "startup", "stdout.txt"), "new")
        with mock.patch.object(golden.os, "rename", last_step_fails), self.assertRaisesRegex(OSError, "disk full"):
            self.promote("Paid")
        shutil.rmtree(os.path.join(self.d, "run", "s", "lxa", "startup"))
        with self.assertRaisesRegex(RuntimeError, "no lxa bundle"):
            self.promote("Paid")
        self.assertEqual({p: captures.checksum(p) for p in (self.root, self.priv)}, before)
        self.assertEqual(os.listdir(os.path.join(self.priv, "Paid", "s")), ["ref"])

    def test_promote_says_that_a_commit_is_due(self):
        for app, due in (("Paid", True), ("Open", False)):
            gdir = os.path.join(self.root, app, "s")
            with mock.patch.object(golden, "promote", side_effect=lambda *a, app=app, **k: self.gdir(app)), \
                    contextlib.redirect_stdout(io.StringIO()) as out:
                cli.cmd_promote(mock.Mock(scenarios=["x"], run="r", phase=1, note=None))
            self.assertIn(app, out.getvalue())
            self.assertEqual("commit" in out.getvalue(), due, gdir)
            self.assertEqual(self.priv in out.getvalue(), due)

    def gdir(self, app):
        gdir = os.path.join(self.root, app, "s")
        put(os.path.join(gdir, "scenario.yaml"), "app: {manifest: %s}\nsteps: [launch]\n" % app)
        return gdir

    def test_promote_refuses_a_private_place_in_the_repository(self):
        with mock.patch.dict(os.environ, LXA_PRIVATE_GOLDENS=os.path.join(ROOT, "build", "x")):
            with self.assertRaisesRegex(RuntimeError, "inside the repository"):
                self.promote("Paid")
            self.promote("Open")
        self.assertFalse(os.path.exists(os.path.join(ROOT, "build", "x")))

    def test_without_the_private_captures_a_golden_is_skipped(self):
        gdir = self.promote("Paid")
        with mock.patch.dict(os.environ, LXA_PRIVATE_GOLDENS=os.path.join(self.d, "none")):
            rc, out = self.check(gdir)
            self.assertEqual(rc, 77)
            self.assertEqual(len(out.splitlines()), 1)
            self.assertRegex(out, "^SKIP s: no reference captures in .*/none/Paid/s/ref;")
            self.assertEqual(self.lint(), [])

    def test_other_captures_fail(self):
        gdir = self.promote("Paid")
        for change in (lambda ref: put(os.path.join(ref, "startup", "stdout.txt"), "other"),
                       lambda ref: put(os.path.join(ref, "more", "x"), ""),
                       lambda ref: shutil.rmtree(os.path.join(ref, "startup"))):
            self.promote("Paid")
            change(captures.ref_dir(gdir))
            rc, out = self.check(gdir)
            self.assertEqual(rc, 1)
            self.assertRegex(out, "^FAIL Paid/s: the reference captures in .* are not those golden.json was made with")
            self.assertTrue(any("not those" in p for p in self.lint()))

    def test_missing_captures_of_a_free_program_fail(self):
        gdir = self.promote("Open")
        shutil.rmtree(os.path.join(gdir, "ref"))
        self.assertEqual(self.check(gdir)[0], 1)
        self.assertTrue(any("missing" in p for p in self.lint()))

    def test_lint_finds_captures_that_must_not_be_in_the_repository(self):
        gdir = self.promote("Paid")
        shutil.copytree(captures.ref_dir(gdir), os.path.join(gdir, "ref"))
        put(os.path.join(self.root, "Gone", "s", "ref", "startup", "screen.png"), "no golden.json, no manifest")
        put(os.path.join(self.promote("Open"), "screen.png"), "beside ref")
        text = "\n".join(self.lint())
        for path in ("Paid/s/ref: must not", "Gone/s/ref: must not", "Open/s/screen.png: must not"):
            self.assertIn(path, text)
        self.assertNotIn("Open/s/ref", text)

    def test_an_unknown_program_is_not_free(self):
        for app in ("{manifest: Unknown}", "{sample: Tools/Commodities/Exchange}", "{}", "x"):
            gdir = os.path.join(self.root, "A", "s")
            put(os.path.join(gdir, "scenario.yaml"), "app: %s\n" % app)
            self.assertTrue(captures.keeps_outside(gdir), app)

    def test_a_run_deletes_nothing_in_the_private_place(self):
        self.promote("Paid")
        rundir.create(os.path.join(self.priv, "Paid", "s", "marked"))
        with self.assertRaisesRegex(rundir.UnsafeOutput, "golden"):
            rundir.check_marked(os.path.join(self.priv, "Paid", "s", "marked"))


if __name__ == "__main__":
    unittest.main()
