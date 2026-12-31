"""Pictures of AmigaOS, and captures of programs that are not freely licensed, stay
out of the repository."""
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
from test_compare import DEFAULT_LOOK, UNUSABLE, make_bundle  # noqa: E402

LICENCES = {"Paid": {"licence": {"name": "commercial"}},
            "Open": {"licence": {"name": "MIT", "stated_in": "LICENSE"}},
            "Shown": {"licence": {"name": "freeware", "stated_in": "ReadMe"}, "public": True},
            "Silent": {}}


def put(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    return path


def git(where, *args):
    subprocess.run(["git", "-C", where, "-c", "user.name=x", "-c", "user.email=x", *args], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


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
        # free, but another version of a public app is shown instead
        self.assertEqual(free, {n for n, m in apps.items() if corpus.is_public(m)} | {"AQB", "AmiBlitz3", "ASMPro"})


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
            self.addCleanup(os.chdir, os.getcwd())
            os.chdir(self.d)
            os.environ["LXA_PRIVATE_GOLDENS"] = "../elsewhere"      # from the main checkout, not from here
            self.assertEqual(captures.private_root(),
                             os.path.join(os.path.dirname(captures.main_checkout()), "elsewhere"))
            os.environ["LXA_PRIVATE_GOLDENS"] = os.path.join(ROOT, "tests", "golden")
            self.assertIn("inside the repository", captures.private_root_problem())


class Private(unittest.TestCase):
    def setUp(self):
        self.d = os.path.realpath(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.d)
        self.root, self.priv = os.path.join(self.d, "repo", "tests", "golden"), os.path.join(self.d, "private")
        os.makedirs(self.priv)
        git(self.priv, "init", "-q")
        os.mkdir(os.path.join(self.priv, "look"))
        shutil.copy(DEFAULT_LOOK, os.path.join(self.priv, "look", "original.look"))      # any that lxa can use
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

    def commit(self):
        git(self.priv, "add", "-A", "-f")
        git(self.priv, "commit", "-q", "--allow-empty", "-m", "x")

    def no_pictures(self):
        """from here on the runs have none"""
        for side in ("ref", "lxa"):
            os.remove(os.path.join(self.d, "run", "s", side, "startup", "screen.png"))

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
            self.assertTrue(os.path.isfile(os.path.join(ref, "startup", "tree.json")), app)
            pictures = os.path.join(self.priv, app if app != "sample" else "HelloWorld", "s", "ref")
            self.assertEqual(captures.pictures_dir(gdir), pictures)
            self.assertEqual([captures.pictures(d) for d in (ref, pictures)],
                             [[os.path.join(pictures, "startup", "screen.png")] if d == pictures else [] for d in (ref, pictures)])
            self.assertEqual(set(os.listdir(gdir)), {"golden.json", "scenario.yaml"} | (set() if outside else {"ref"}))
            with open(os.path.join(gdir, "golden.json")) as f:
                doc = json.load(f)
            self.assertEqual(doc["ref_sha256"], captures.checksum(ref))
            self.assertEqual(doc["pictures_sha256"], captures.checksum(pictures, of_pictures=True))
            self.assertEqual(len({doc["ref_sha256"], doc["pictures_sha256"], captures.checksum(self.d)}), 3)
            self.assertEqual(self.check(gdir), ("run", ""))
        self.assertEqual(sorted(os.listdir(self.priv)), [".git", "HelloWorld", "Open", "Paid", "Shown", "Silent", "look"])
        self.commit()
        self.assertEqual(self.lint(), [])

    def test_a_golden_without_pictures_has_nothing_outside(self):
        self.no_pictures()
        gdir = self.promote("Open")
        with open(os.path.join(gdir, "golden.json")) as f:
            self.assertNotIn("pictures_sha256", json.load(f))
        self.assertFalse(os.path.exists(os.path.join(self.priv, "Open")))
        self.assertIsNone(golden.no_pictures(gdir))
        self.commit()
        self.assertEqual(self.lint(), [])

    def test_promote_again_replaces_and_leaves_nothing_behind(self):
        gdir = self.promote("Paid")
        put(os.path.join(captures.ref_dir(gdir), "old"), "x")
        put(os.path.join(gdir, "ref", "old"), "x")
        self.commit()
        self.promote("Paid")
        self.commit()
        self.assertEqual(os.listdir(os.path.join(self.priv, "Paid", "s")), ["ref"])
        self.assertEqual(os.listdir(captures.ref_dir(gdir)), ["startup"])
        self.assertEqual(self.lint(), [])

    def test_a_failed_promote_changes_neither_place(self):
        gdir = self.promote("Paid")
        self.commit()
        paid = os.path.join(self.priv, "Paid")
        before = {p: captures.checksum(p) for p in (self.root, paid)}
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
        self.assertEqual({p: captures.checksum(p) for p in (self.root, paid)}, before)
        self.assertEqual(os.listdir(os.path.join(self.priv, "Paid", "s")), ["ref"])

    def test_promote_says_that_a_commit_is_due(self):
        for app, picture, due in (("Paid", False, True), ("Open", False, False), ("Open", True, True)):
            if picture:
                put(os.path.join(self.priv, app, "s", "ref", "startup", "screen.png"), "x")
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
            with self.assertRaisesRegex(RuntimeError, "inside the repository"):
                self.promote("Open")        # its pictures
            self.no_pictures()
            self.promote("Open")
        self.assertFalse(os.path.exists(os.path.join(ROOT, "build", "x")))

    def test_cmake_can_say_what_is_not_compared(self):
        def said(where):
            return subprocess.run([sys.executable, "-m", "rdd.captures"], cwd=os.path.join(captures.ROOT, "tools"), check=True,
                                  env=dict(os.environ, LXA_PRIVATE_GOLDENS=where), capture_output=True, text=True).stdout
        out = said(os.path.join(self.d, "none"))
        for word in ("No captures of AmigaOS 3.1", "pictures", "skipped", "doc/rdd-snapshot.md"):
            self.assertIn(word, out)
        there = os.path.join(self.d, "there")
        os.makedirs(os.path.join(there, "look"))
        with open(os.path.join(there, "look", "original.look"), "w"):
            pass
        self.assertEqual(said(there), "")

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
            self.commit()
            self.promote("Paid")
            self.commit()
            change(captures.ref_dir(gdir))
            rc, out = self.check(gdir)
            self.assertEqual(rc, 1)
            self.assertRegex(out, "^FAIL Paid/s: the reference captures in .* are not those golden.json was made with")
            self.assertTrue(any("not those" in p for p in self.lint()))

    def test_without_the_pictures_a_golden_is_compared_all_the_same(self):
        gdir = self.promote("Open")
        self.commit()
        self.assertIsNone(golden.no_pictures(gdir))
        with mock.patch.dict(os.environ, LXA_PRIVATE_GOLDENS=os.path.join(self.d, "none")):
            self.assertEqual(self.check(gdir), ("run", ""))
            self.assertRegex(golden.no_pictures(gdir), "no reference pictures in .*/none/Open/s/ref")
            self.assertIsNone(captures.original_look())
            self.assertEqual(self.lint(), [])
        os.remove(captures.original_look())
        self.assertRegex(golden.no_pictures(gdir), "no look/original.look in .*private")
        self.assertRegex("\n".join(self.lint()), "no look/original.look")

    def test_lint_tries_the_original_look(self):
        self.promote("Open")
        self.commit()
        self.assertEqual(self.lint(), [])
        look = captures.original_look()
        for text, reason in UNUSABLE:
            put(look, text)
            self.assertEqual(self.lint(), ["the look %s cannot be used: %s" % (look, reason)])
            self.assertIsNone(captures.no_original_look())      # it is there: nothing may be skipped

    def test_other_pictures_fail(self):
        gdir = self.promote("Open")
        for change in (lambda ref: put(os.path.join(ref, "startup", "screen.png"), "other"),
                       lambda ref: put(os.path.join(ref, "more", "screen.png"), "one more"),
                       lambda ref: os.rename(os.path.join(ref, "startup"), os.path.join(ref, "moved"))):
            self.commit()
            self.promote("Open")
            self.commit()
            change(captures.pictures_dir(gdir))
            rc, out = self.check(gdir)
            self.assertEqual(rc, 1)
            self.assertRegex(out, "^FAIL Open/s: the reference pictures in .* are not those golden.json was made with")
            self.assertTrue(any("not those" in p for p in self.lint()))
        with open(os.path.join(gdir, "golden.json")) as f:
            doc = json.load(f)
        del doc["pictures_sha256"]          # nobody says which pictures belong to it
        put(os.path.join(gdir, "golden.json"), json.dumps(doc))
        self.assertEqual(self.check(gdir)[0], 1)

    def test_lint_finds_pictures_in_the_repository(self):
        gdir, repo = self.promote("Open"), os.path.join(self.d, "repo")
        self.commit()
        shot = os.path.join(captures.pictures_dir(gdir), "startup", "screen.png")
        shutil.copy(shot, os.path.join(gdir, "ref", "startup"))
        git(repo, "init", "-q")
        for name in ("doc/shot.png", "doc/other.png"):
            os.makedirs(os.path.join(repo, "doc"), exist_ok=True)
            shutil.copy(shot, os.path.join(repo, name))
        with open(os.path.join(repo, "doc", "other.png"), "ab") as f:
            f.write(b"x")
        git(repo, "add", "-A", "-f")
        problems = self.lint()
        self.assertTrue(any(p.startswith("Open/s/ref/startup/screen.png: must not") for p in problems), problems)
        self.assertEqual([p.split(":")[0] for p in problems if "same picture" in p],
                         ["doc/shot.png", "tests/golden/Open/s/ref/startup/screen.png"])

    def test_missing_captures_of_a_free_program_fail(self):
        gdir = self.promote("Open")
        shutil.rmtree(os.path.join(gdir, "ref"))        # nothing private is needed for this
        self.assertEqual(self.check(gdir)[0], 1)
        self.assertTrue(any("missing" in p for p in self.lint()))

    def test_lint_finds_captures_that_must_not_be_in_the_repository(self):
        gdir = self.promote("Paid")
        shutil.copytree(captures.ref_dir(gdir), os.path.join(gdir, "ref"))
        put(os.path.join(self.root, "Gone", "s", "ref", "startup", "screen.png"), "no golden.json, no manifest")
        put(os.path.join(self.promote("Open"), "screen.png"), "beside ref")
        self.commit()
        text = "\n".join(self.lint())
        for path in ("Paid/s/ref: must not", "Gone/s/ref: must not", "Open/s/screen.png: must not"):
            self.assertIn(path, text)
        self.assertNotIn("Open/s/ref", text)

    def test_an_unknown_program_is_not_free(self):
        for app in ("{manifest: Unknown}", "{sample: Tools/Commodities/Exchange}", "{}", "x"):
            gdir = os.path.join(self.root, "A", "s")
            put(os.path.join(gdir, "scenario.yaml"), "app: %s\n" % app)
            self.assertTrue(captures.keeps_outside(gdir), app)

    def test_a_program_of_ours_that_runs_a_workbench_program_is_not_free(self):
        """`wb31: true` gives the scenario AmigaOS 3.1's own programs."""
        gdir = os.path.join(self.root, "A", "s")
        for line, outside in (("wb31: true", True), ("wb31: false", False), ("fonts: wb31", False)):
            put(os.path.join(gdir, "scenario.yaml"), "app: {sample: Tests/Dos/HelloWorld}\n%s\n" % line)
            self.assertIs(captures.keeps_outside(gdir), outside, line)
        put(os.path.join(gdir, "scenario.yaml"), "app: {manifest: Open}\nwb31: true\n")
        self.assertTrue(captures.keeps_outside(gdir))

    def test_a_run_deletes_nothing_in_the_private_place(self):
        self.promote("Paid")
        rundir.create(os.path.join(self.priv, "Paid", "s", "marked"))
        with self.assertRaisesRegex(rundir.UnsafeOutput, "golden"):
            rundir.check_marked(os.path.join(self.priv, "Paid", "s", "marked"))

    # -- an interrupted promote

    def state(self):
        """{path: content} of both places, hidden directories included, without .git"""
        out = {}
        for place in (self.root, self.priv):
            for top, dirs, files in os.walk(place):
                dirs[:] = [d for d in dirs if d != ".git"]
                for d in dirs:
                    out[os.path.join(top, d)] = None
                for name in files:
                    with open(os.path.join(top, name), "rb") as f:
                        out[os.path.join(top, name)] = f.read()
        return out

    def test_ctrl_c_at_any_rename_restores_both_places(self):
        for app in ("Paid", "Open"):
            self.promote(app)
            self.commit()
            put(os.path.join(self.d, "run", "s", "ref", "startup", "stdout.txt"), "new " + app)
            before, rename = self.state(), os.rename
            for stop in range(4):
                for after in (False, True):
                    calls = []

                    def interrupted(src, dst, calls=calls, stop=stop, after=after):
                        calls.append(dst)
                        if len(calls) == stop + 1 and not after:
                            raise KeyboardInterrupt
                        rename(src, dst)
                        if len(calls) == stop + 1:
                            raise KeyboardInterrupt
                    with mock.patch.object(golden.os, "rename", interrupted), self.assertRaises(KeyboardInterrupt):
                        self.promote(app)
                    self.assertEqual(self.state(), before, (app, stop, after))
            self.promote(app)
            self.assertNotEqual(self.state(), before)

    def test_ctrl_c_in_a_first_promote_leaves_nothing(self):
        rename = os.rename

        def interrupted(src, dst):
            if dst.startswith(self.root):
                raise KeyboardInterrupt
            rename(src, dst)
        with mock.patch.object(golden.os, "rename", interrupted), self.assertRaises(KeyboardInterrupt):
            self.promote("Paid")
        self.assertEqual([p for p, content in self.state().items() if content is not None and "/look/" not in p], [])

    def test_left_overs_are_reported_and_kept(self):
        self.promote("Paid")
        self.commit()
        public = put(os.path.join(self.root, "Paid", ".promote-s-1", "golden.json"), "{}")
        put(os.path.join(self.priv, "Paid", "s", ".promote-1-old", "startup", "screen.png"), "the only copy")
        before = self.state()
        text = [p for p in self.lint() if "interrupted promote" in p]
        self.assertEqual(len(text), 2, text)
        with self.assertRaisesRegex(RuntimeError, "interrupted promote"):
            self.promote("Paid")
        self.assertEqual(self.state(), before)
        shutil.rmtree(os.path.dirname(public))
        with self.assertRaisesRegex(RuntimeError, "promote-1-old"):
            self.promote("Paid")

    # -- the state of the private place

    def test_promote_needs_a_git_repository_there(self):
        for place in ("none", os.path.join("private", "inner")):    # missing; a directory of another repository
            where = os.path.join(self.d, place)
            with mock.patch.dict(os.environ, LXA_PRIVATE_GOLDENS=where):
                with self.assertRaisesRegex(RuntimeError, "not a git repository.*git init"):
                    self.promote("Paid")
                with self.assertRaisesRegex(RuntimeError, "not a git repository.*git init"):
                    self.promote("Open")
            self.assertFalse(os.path.exists(where))
            self.assertFalse(os.path.exists(os.path.join(self.root, "Open", "s")))
        self.assertFalse(os.path.exists(os.path.join(self.root, "Paid", "s")))

    def test_promote_overwrites_nothing_that_is_not_committed(self):
        gdir = self.promote("Paid")
        shot = os.path.join(captures.ref_dir(gdir), "startup", "screen.png")
        for prepare in (lambda: None, lambda: git(self.priv, "add", "-A"),
                        lambda: (self.commit(), put(shot, "changed")),
                        lambda: (self.commit(), put(os.path.join(self.priv, ".gitignore"), "*.log\n"), self.commit(),
                                 put(shot + ".log", "ignored"))):
            prepare()
            before = self.state()
            with self.assertRaisesRegex(RuntimeError, "not committed"):
                self.promote("Paid")
            self.assertEqual(self.state(), before)
        self.commit()
        put(os.path.join(self.priv, "Silent", "s", "ref", "x"), "of another golden")
        self.promote("Paid")

    def test_the_command_exits_2_with_the_message(self):
        scn = put(os.path.join(self.d, "s.yaml"), "name: s\napp: {manifest: Paid}\nsteps: [launch]\n")
        with mock.patch.dict(os.environ, LXA_PRIVATE_GOLDENS=os.path.join(self.d, "none")), \
                mock.patch.object(golden.promote, "__defaults__", (self.root, None)), \
                mock.patch.object(sys, "argv", ["rdd", "promote", scn, "--phase", "223", "--run",
                                                os.path.join(self.d, "run")]), \
                contextlib.redirect_stderr(io.StringIO()) as err:
            self.assertEqual(cli.main(), 2)
        self.assertRegex(err.getvalue(), "^rdd: .*git init .*/none\n$")

    def test_git_variables_of_a_hook_do_not_matter(self):
        with mock.patch.dict(os.environ, GIT_DIR=os.path.join(self.d, "nowhere")):
            self.promote("Paid")

    # -- both places are complete

    def test_lint_compares_what_is_there(self):
        for app in ("Paid", "Silent", "Open"):
            self.promote(app)
        self.commit()
        self.assertEqual(self.lint(), [])
        shutil.rmtree(os.path.join(self.priv, "Silent"))
        put(os.path.join(self.priv, "Gone", "s", "ref", "startup", "screen.png"), "x")
        shutil.rmtree(os.path.join(self.priv, "Open"))
        self.commit()
        problems = self.lint()
        self.assertEqual(len(problems), 3, problems)
        self.assertRegex(problems[0], "^Open/s: no reference pictures")
        self.assertRegex(problems[1], "^Silent/s: no reference captures")
        self.assertRegex(problems[2], "^Gone/s: .*no golden")

    def test_an_empty_or_missing_place_passes(self):
        self.promote("Paid")
        self.promote("Open")
        for place in (os.path.join(self.d, "none"), os.path.join(self.d, "empty")):
            with mock.patch.dict(os.environ, LXA_PRIVATE_GOLDENS=place):
                self.assertEqual(self.lint(), [])
                os.makedirs(place)
                git(place, "init", "-q")
                self.assertEqual(self.lint(), [])

    # -- files git does not have

    def ignore(self, place, what):
        put(os.path.join(place, ".gitignore"), what + "\n")

    def test_promote_names_files_that_git_ignores(self):
        repo = os.path.join(self.d, "repo")
        os.makedirs(repo)
        git(repo, "init", "-q")
        for app, place, name in (("Paid", self.priv, "*.png"), ("Open", repo, "stdout.txt")):
            self.ignore(place, name)
            scn = put(os.path.join(self.d, "s.yaml"),
                      "name: s\napp: {manifest: %s}\nsteps: [launch, {snapshot: startup}]\n" % app)
            promote = golden.promote
            with mock.patch.object(golden, "promote", side_effect=lambda *a, **k: promote(*a, root=self.root, **k)), \
                    contextlib.redirect_stdout(io.StringIO()) as out:
                cli.cmd_promote(mock.Mock(scenarios=[scn], run=os.path.join(self.d, "run"), phase=223, note=None))
            for name in ("startup/screen.png", *(["startup/stdout.txt"] if app == "Open" else [])):
                self.assertIn(name, out.getvalue())
            self.assertIn("git add -f", out.getvalue())
            self.assertNotIn("tree.json", out.getvalue())

    def test_lint_finds_captures_that_git_does_not_track(self):
        repo = os.path.join(self.d, "repo")
        self.promote("Paid")
        self.promote("Open")
        for place in (repo, self.priv):
            shutil.rmtree(os.path.join(place, ".git"), ignore_errors=True)
        self.assertEqual(self.lint(), [], "an unpacked archive")
        for app, place, name in (("Open", repo, "stdout.txt"), ("Paid", self.priv, "/Paid/s/ref/startup/screen.png")):
            git(place, "init", "-q")
            self.ignore(place, name)
            git(place, "add", "-A")
            problems = self.lint()
            self.assertEqual(len(problems), 1, problems)
            self.assertRegex(problems[0], "^%s/s: git does not track 1 .*startup/%s.*git add -f" % (app, os.path.basename(name)))
            git(place, "add", "-A", "-f")
            self.assertEqual(self.lint(), [])

    def test_an_archive_unpacked_inside_another_repository_passes(self):
        self.promote("Paid")
        self.promote("Open")
        shutil.rmtree(os.path.join(self.priv, ".git"))
        git(self.d, "init", "-q")
        self.assertEqual(self.lint(), [])

    def test_a_repository_that_git_cannot_read_is_a_problem(self):
        self.promote("Paid")
        shutil.rmtree(os.path.join(self.priv, ".git", "objects"))
        self.assertTrue(any("cannot read" in p for p in self.lint()))


if __name__ == "__main__":
    unittest.main()
