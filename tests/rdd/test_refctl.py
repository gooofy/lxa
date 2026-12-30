"""refctl boot starts a machine again that hangs while it boots."""
import argparse
import contextlib
import importlib.machinery
import importlib.util
import io
import json
import os
import subprocess
import tempfile
import unittest
from unittest import mock

from rdd import backend_ref

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


def load_refctl():
    loader = importlib.machinery.SourceFileLoader("refctl", os.path.join(ROOT, "tools", "refsys", "refctl"))
    mod = importlib.util.module_from_spec(importlib.util.spec_from_loader("refctl", loader))
    loader.exec_module(mod)
    return mod


class Media(unittest.TestCase):
    """Where the AmigaOS media are: the environment, local.conf, the main checkout's."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.d = tmp.name
        env = mock.patch.dict(os.environ, HOME="/home/x")
        env.start()
        self.addCleanup(env.stop)
        os.environ.pop("LXA_REF_OS_DIR", None)
        load_refctl()               # its directory is on the path now
        self.refmedia = importlib.import_module("refmedia")

    def conf(self, checkout, text):
        path = os.path.join(self.d, checkout, "tools", "refsys")
        os.makedirs(path)
        with open(os.path.join(path, "local.conf"), "w") as f:
            f.write(text)

    def path(self, checkout):
        return self.refmedia.media_path("LXA_REF_OS_DIR", os.path.join(self.d, checkout))

    def test_the_environment_comes_before_the_file(self):
        self.assertEqual(self.path("main"), "")
        self.conf("main", "# mine\nLXA_REF_OS_DIR = ~/os 3.1\n\nLXA_REF_P96_DIR=/p96\n")
        self.assertEqual(self.path("main"), "/home/x/os 3.1")
        with mock.patch.dict(os.environ, LXA_REF_OS_DIR="/elsewhere"):
            self.assertEqual(self.path("main"), "/elsewhere")

    def test_lines_as_in_a_shell(self):
        self.conf("main", 'export LXA_REF_OS_DIR="~/os 3.1"  # mine\n')
        self.assertEqual(self.path("main"), "/home/x/os 3.1")
        parse = self.refmedia.parse
        self.assertEqual(parse(["A=/a b # c", "B='/x#y'", "C=/x#y", "D=", " E = /e ",
                                "F= # c", "G=#y"], "f"),
                         {"A": "/a b", "B": "/x#y", "C": "/x#y", "D": "", "E": "/e",
                          "F": "", "G": "#y"})
        for bad in ('A="/a', "A='/a\"", "/a", 'A="/a" /b'):
            with self.assertRaisesRegex(SystemExit, "f, line 2: not NAME=path"):
                parse(["# x", bad], "f")

    def test_a_worktree_takes_the_main_checkouts_file_unless_it_has_one(self):
        self.conf("main", "LXA_REF_OS_DIR=/of/main\n")
        gitdir = os.path.join(self.d, "main", ".git", "worktrees", "w")
        os.makedirs(gitdir)
        os.mkdir(os.path.join(self.d, "w"))
        for path, text in ((os.path.join(gitdir, "commondir"), "../..\n"),
                           (os.path.join(self.d, "w", ".git"), "gitdir: %s\n" % gitdir)):
            with open(path, "w") as f:
                f.write(text)
        self.assertEqual(self.path("w"), "/of/main")
        self.conf("w", "LXA_REF_OS_DIR=/of/w\n")
        self.assertEqual(self.path("w"), "/of/w")


class Boot(unittest.TestCase):
    def boot(self, answers, timeout=90):
        """Boot with machines that do (True) or do not (False) report ready
        -> (return code, seconds given to each machine, machines ended)."""
        refctl = load_refctl()
        given, ended = [], []

        def start(a, seconds, restarts=0):
            given.append(seconds)
            self.assertEqual(restarts, len(given) - 1)
            return answers[len(given) - 1]
        with mock.patch.object(refctl, "load_state", lambda n: {}), \
                mock.patch.object(refctl, "keep_logs", lambda n: None), \
                mock.patch.object(refctl, "start_machine", start), \
                mock.patch.object(refctl, "stop_machine", ended.append), \
                contextlib.redirect_stderr(io.StringIO()):
            rc = refctl.cmd_boot(argparse.Namespace(id=7, timeout=timeout))
        return rc, given, ended

    def test_ready_at_once(self):
        self.assertEqual(self.boot([True]), (0, [30], []))

    def test_hung_machine_is_started_again(self):
        self.assertEqual(self.boot([False, True]), (0, [30, 60], [7]))

    def test_two_hangs_are_a_failure(self):
        # the second stays, so that one can look at it
        self.assertEqual(self.boot([False, False]), (1, [30, 60], [7]))

    def test_short_timeout_is_one_try(self):
        self.assertEqual(self.boot([False], timeout=25), (1, [25], []))

    def test_no_kickstart_no_machine(self):
        # FS-UAE would start with a ROM of its own, and all that is captured is wrong
        with tempfile.TemporaryDirectory() as d:
            env = dict(os.environ, HOME=d, LXA_REFSYS_DIR=d)
            for name in ("LXA_REF_OS_DIR", "LXA_REF_KICKSTART"):
                env.pop(name, None)
            os.mkdir(os.path.join(d, "SYS-aga"))
            r = subprocess.run([os.path.join(ROOT, "tools", "refsys", "refctl"), "boot", "--id", "7", "--timeout", "2"],
                               env=env, capture_output=True, text=True, timeout=60)
            self.assertEqual(r.returncode, 1)
            self.assertRegex(r.stderr, "^refctl: no Kickstart at .*LXA_REF_OS_DIR")
            self.assertEqual(os.listdir(d), ["SYS-aga"])        # nothing was started

    def test_the_log_of_the_hung_machine_is_kept(self):
        refctl = load_refctl()
        with tempfile.TemporaryDirectory() as d, mock.patch.object(refctl, "inst_dir", lambda n: d):
            os.mkdir(os.path.join(d, "logs"))
            for name in ("fs-uae.stdout", "fs-uae.log.txt"):
                with open(os.path.join(d, "logs", name), "w") as f:
                    f.write("hung")
            refctl.keep_logs(7)
            self.assertEqual(sorted(os.listdir(os.path.join(d, "logs"))), ["fs-uae.log.txt.hung", "fs-uae.stdout.hung"])

    def test_the_callers_say_it(self):
        with tempfile.TemporaryDirectory() as d, mock.patch.object(backend_ref, "REFSYS", d):
            os.makedirs(os.path.join(d, "inst", "7"))
            for restarts, want in ((0, "^$"), (1, "machine 7 hung .* for some/probe and was started again")):
                with open(os.path.join(d, "inst", "7", "state.json"), "w") as f:
                    json.dump({"restarts": restarts}, f)
                out = io.StringIO()
                with contextlib.redirect_stdout(out):
                    backend_ref.say_restarts(7, "some/probe")
                self.assertRegex(out.getvalue(), want)


if __name__ == "__main__":
    unittest.main()
