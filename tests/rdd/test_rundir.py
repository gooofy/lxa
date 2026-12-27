"""Phase 280: run output is only ever deleted where the runner made it."""
import argparse
import contextlib
import glob
import io
import json
import os
import shutil
import sys
import tempfile
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import __main__ as cli, appfiles, backend_ref, captures, golden, rundir, sweep  # noqa: E402
from rdd.scenario import Scenario, ScenarioError  # noqa: E402

HELLO = "app: {sample: Tests/Dos/HelloWorld}\nsteps: [launch, {snapshot: startup}]\n"


def write(root, rel, data=b"x"):
    path = os.path.join(root, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    return path


def listing(root):
    """{relative path: content} of everything below root."""
    out = {}
    for d, dirs, files in os.walk(root):
        for name in dirs + files:
            path = os.path.join(d, name)
            rel = os.path.relpath(path, root)
            if os.path.islink(path):
                out[rel] = os.readlink(path)
            elif os.path.isfile(path):
                with open(path, "rb") as f:
                    out[rel] = f.read()
            else:
                out[rel] = None
    return out


class Base(unittest.TestCase):
    def setUp(self):
        self.d = os.path.realpath(tempfile.mkdtemp())
        self.out = os.path.join(self.d, "out")

    def tearDown(self):
        shutil.rmtree(self.d)

    def scenario(self, name, text=HELLO):
        return write(self.d, "scn/%s.yaml" % name, text.encode())

    def run_args(self, scenarios, backend="both", out=None, jobs=8):
        return argparse.Namespace(backend=backend, out=out or self.out, scenarios=scenarios, jobs=jobs,
                                  build=None, no_cache=False)

    def cmd_run(self, args):
        with mock.patch.object(cli.subprocess, "run") as sub, contextlib.redirect_stdout(io.StringIO()):
            cli.cmd_run(args)
        return sub

    def refused(self, args, pattern):
        before = listing(self.d)
        with mock.patch.object(cli.subprocess, "run") as sub, contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(rundir.UnsafeOutput, pattern):
                cli.cmd_run(args)
        sub.assert_not_called()
        self.assertEqual(listing(self.d), before)


class Run(Base):
    def test_golden_directory_as_out_keeps_the_reference(self):
        gdir = os.path.join(self.d, "golden", "HelloWorld", "cli-helloworld")
        write(gdir, "ref/startup/tree.json")
        write(gdir, "golden.json")
        args = self.run_args([self.scenario("cli-helloworld")], "ref", os.path.dirname(gdir))
        self.refused(args, "cli-helloworld/ref.*remove it or choose another --out")

    def test_the_command_exits_2_with_the_message(self):
        write(self.out, "s/lxa/old")
        with mock.patch.object(sys, "argv", ["rdd", "run", self.scenario("s"), "--out", self.out]), \
                contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as err:
            self.assertEqual(cli.main(), 2)
        self.assertIn(os.path.join(self.out, "s", "lxa"), err.getvalue())

    def test_one_refusal_changes_nothing_for_any_scenario(self):
        rundir.create(os.path.join(self.out, "a", "lxa"))
        write(self.out, "a/lxa/startup/meta.json")
        write(self.out, "a/compare/startup/compare.json")
        write(self.out, "compare-summary.json")
        write(self.out, "b/ref/not-ours")
        self.refused(self.run_args([self.scenario("a"), self.scenario("b")]), "b/ref")

    def test_empty_missing_and_marked_directories_are_fine(self):
        os.makedirs(os.path.join(self.out, "a", "lxa"))        # empty
        args = self.run_args([self.scenario("a")])
        self.cmd_run(args)
        write(self.out, "a/lxa/startup/meta.json")
        self.cmd_run(args)
        self.assertEqual(os.listdir(os.path.join(self.out, "a", "lxa")), [rundir.MARKER])
        self.assertEqual(os.listdir(os.path.join(self.out, "a", "ref")), [rundir.MARKER])

    def test_symlink_below_out_is_not_followed(self):
        other = os.path.join(self.d, "other")
        rundir.create(os.path.join(other, "ref"))       # even a marked one
        write(other, "ref/precious")
        write(other, "compare/startup/compare.json")
        os.makedirs(self.out)
        os.symlink(other, os.path.join(self.out, "s"))
        self.refused(self.run_args([self.scenario("s")]), "symbolic link")

    def test_symlinked_compare_directory_is_not_followed(self):
        write(self.d, "other/startup/compare.json")
        os.makedirs(os.path.join(self.out, "s"))
        os.symlink(os.path.join(self.d, "other"), os.path.join(self.out, "s", "compare"))
        self.refused(self.run_args([self.scenario("s")]), "symbolic link")

    def test_nothing_inside_the_goldens_is_deleted(self):
        goldens = os.path.join(self.d, "goldens")
        rundir.create(os.path.join(goldens, "App", "s", "ref"))     # a marker does not help
        write(goldens, "App/s/ref/startup/tree.json")
        os.symlink(os.path.join(goldens, "App"), os.path.join(self.d, "alias"))
        with mock.patch.object(rundir, "GOLDEN_ROOT", goldens):
            for out in (os.path.join(goldens, "App"), os.path.join(self.d, "alias")):
                self.refused(self.run_args([self.scenario("s")], "ref", out), "golden")

    def test_two_backends_in_a_reused_directory_do_not_race(self):
        scns = [self.scenario("s%02d" % i) for i in range(20)]
        for attempt in range(5):
            for i in range(20):
                for snap in range(5):
                    write(self.out, "s%02d/compare/menu%d/compare.json" % (i, snap))
                    write(self.out, "s%02d/compare/menu%d/composite.png" % (i, snap))
            self.cmd_run(self.run_args(scns))
            with open(os.path.join(self.out, "summary.json")) as f:
                self.assertEqual(len(json.load(f)), 40)
            self.assertEqual(glob.glob(os.path.join(self.out, "*", "compare", "*", "*")), [])
            os.unlink(os.path.join(self.out, "summary.json"))

    def test_sweep_stops_when_the_run_is_refused(self):
        with mock.patch.object(sweep.subprocess, "run", return_value=argparse.Namespace(returncode=2)) as sub, \
                mock.patch.object(sweep, "rank") as rank:
            self.assertEqual(sweep.main(["run", "--out", self.out]), 2)
        self.assertEqual(sub.call_count, 1)
        rank.assert_not_called()


class Names(Base):
    def test_a_name_is_one_plain_path_component(self):
        for bad in ("../victim", "/tmp/victim", "a/b", "a\\\\b", ".", "..", "5"):
            with self.assertRaisesRegex(ScenarioError, "name", msg=bad):
                Scenario(self.scenario("s", "name: %s\n%s" % (bad, HELLO)))

    def test_snapshot_names_too(self):
        with self.assertRaisesRegex(ScenarioError, "snapshot"):
            Scenario(self.scenario("s", "app: {sample: x}\nsteps: [launch, {snapshot: ../x}]\n"))

    def test_every_checked_in_scenario_passes(self):
        paths = glob.glob(os.path.join(ROOT, "tests", "scenarios", "**", "*.yaml"), recursive=True)
        paths += glob.glob(os.path.join(ROOT, "tests", "golden", "*", "*", "scenario.yaml"))
        self.assertGreater(len(paths), 100)
        for p in paths:
            Scenario(p)


class Keep(Base):
    def setUp(self):
        super().setUp()
        self.gdir = os.path.join(self.d, "golden")
        write(self.gdir, "scenario.yaml", HELLO.encode())
        write(self.gdir, "ref/startup/tree.json")
        write(self.gdir, "golden.json",
              json.dumps({"app": "x", "scenario": "x", "snapshots": {"startup": {}},
                          "ref_sha256": captures.checksum(os.path.join(self.gdir, "ref"))}).encode())

    def check(self, keep):
        done = argparse.Namespace(stdout="crash")
        with mock.patch.object(golden.subprocess, "run", return_value=done) as sub, \
                contextlib.redirect_stdout(io.StringIO()) as out:
            rc = golden.check(self.gdir, keep=keep)
        return rc, out.getvalue(), sub

    def test_keeping_into_the_golden_is_refused(self):
        before = listing(self.d)
        rc, out, sub = self.check(os.path.join(self.gdir, "ref"))
        self.assertEqual(rc, 1)
        self.assertIn("remove it or choose another", out)
        sub.assert_not_called()
        self.assertEqual(listing(self.d), before)

    def test_a_marked_keep_directory_loses_only_this_golden_s_results(self):
        keep = os.path.join(self.d, "keep")
        rundir.create(keep)
        write(keep, "result.json", b'{"ok": true, "steps": []}')
        write(keep, "startup/meta.json")
        write(keep, "other/meta.json")
        self.assertEqual(self.check(keep)[0], 1)
        self.assertEqual(sorted(os.listdir(keep)), [rundir.MARKER, "other"])

    def test_symlinked_snapshot_in_keep_is_not_followed(self):
        keep = os.path.join(self.d, "keep")
        rundir.create(keep)
        write(self.d, "other/meta.json")
        os.symlink(os.path.join(self.d, "other"), os.path.join(keep, "startup"))
        before = listing(self.d)
        self.assertEqual(self.check(keep)[0], 1)
        self.assertEqual(listing(self.d), before)

    def test_relative_keep_means_one_directory(self):
        cwd = os.getcwd()
        os.chdir(self.d)
        try:
            _, _, sub = self.check("keep")
        finally:
            os.chdir(cwd)
        self.assertIn(os.path.join(self.d, "keep"), sub.call_args[0][0])
        self.assertTrue(os.path.exists(os.path.join(self.d, "keep", rundir.MARKER)))


class Cache(Base):
    """The reference result cache: a hit replaces the output directory."""

    def setUp(self):
        super().setUp()
        self.scn = Scenario(self.scenario("s"))
        cache = os.path.join(self.d, "cache")
        key = self.scn.cache_key(self.d, "fp")
        self.cdir = os.path.join(cache, "s-%s" % key)
        write(self.cdir, "result.json", b'{"ok": true}')
        write(self.cdir, "startup/meta.json")
        for target, value in (("CACHE", cache), ("refsys_fingerprint", lambda profile: "fp")):
            patch = mock.patch.object(backend_ref, target, value)
            patch.start()
            self.addCleanup(patch.stop)

    def hit(self):
        with mock.patch.object(backend_ref.subprocess, "run"):
            return backend_ref.run(self.scn, self.out, build=self.d)

    def test_hit_refuses_a_directory_the_runner_did_not_make(self):
        write(self.out, "precious")
        with self.assertRaises(rundir.UnsafeOutput):
            self.hit()
        self.assertEqual(os.listdir(self.out), ["precious"])

    def test_hit_replaces_a_marked_directory_and_keeps_it_marked(self):
        rundir.create(self.out)
        write(self.out, "menu0/meta.json")
        self.assertTrue(self.hit()["cached"])
        self.assertEqual(sorted(os.listdir(self.out)), [rundir.MARKER, "result.json", "startup"])
        self.assertTrue(self.hit()["cached"])

    def test_the_marker_does_not_enter_the_cache(self):
        rundir.create(self.out)
        write(self.out, "result.json")
        shutil.rmtree(self.cdir)
        backend_ref.store_cache(self.out, self.cdir)
        self.assertEqual(os.listdir(self.cdir), ["result.json"])


class Content(Base):
    def test_clearing_stored_content_removes_only_what_was_stored(self):
        write(self.out, "files/0.bin")
        write(self.out, "files/notes.txt")
        write(self.out, "files/deeper/1.bin")
        appfiles.drop_content(self.out)
        self.assertEqual(sorted(os.listdir(os.path.join(self.out, "files"))), ["deeper", "notes.txt"])


if __name__ == "__main__":
    unittest.main()
