"""refctl boot starts a machine again that hangs while it boots."""
import argparse
import contextlib
import importlib.machinery
import importlib.util
import io
import json
import os
import signal
import subprocess
import tempfile
import time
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
                mock.patch.object(refctl, "stop_machine", lambda n: ended.append(n) or True), \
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


# In the place of FS-UAE: notes its number, then lives until SIGTERM, or longer
STAND_IN = """#!/usr/bin/env python3
import os, signal, sys, time
kind, place = %r, %r
def term(*_):
    time.sleep({"quick": 0, "slow": 2}[kind])
    sys.exit(3)
signal.signal(signal.SIGTERM, signal.SIG_IGN if kind == "deaf" else term)
with open(place + ".new", "w") as f:
    f.write(str(os.getpid()))
os.rename(place + ".new", place)
if kind == "ends":
    sys.exit(4)
time.sleep(60)
"""


def lives(pid):
    try:
        with open("/proc/%d/stat" % pid) as f:
            return f.read().rpartition(")")[2].split()[0] not in "ZX"
    except OSError:
        return False


class Stop(unittest.TestCase):
    """When stop returns, the emulator has ended: the next boot needs its port and directory."""
    ID = 977                        # nobody's

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="lxa-refctl-")
        self.addCleanup(tmp.cleanup)
        self.d = tmp.name
        os.makedirs(os.path.join(self.d, "SYS-aga"))
        os.mkdir(os.path.join(self.d, "bin"))
        self.script(os.path.join("bin", "Xvfb"), "#!/bin/sh\nexec sleep 60\n")
        with open(os.path.join(self.d, "rom"), "w"):
            pass
        self.env = dict(os.environ, LXA_REFSYS_DIR=self.d, LXA_REF_KICKSTART=os.path.join(self.d, "rom"),
                        LXA_REF_OS_DIR=self.d, FSUAE=os.path.join(self.d, "fs-uae"),
                        PATH=os.path.join(self.d, "bin") + os.pathsep + os.environ["PATH"])
        refsys = mock.patch.object(backend_ref, "REFSYS", self.d)
        refsys.start()
        self.addCleanup(refsys.stop)

    def script(self, name, text):
        path = os.path.join(self.d, name)
        with open(path, "w") as f:
            f.write(text)
        os.chmod(path, 0o755)

    def refctl(self, *args):
        return subprocess.run([os.path.join(ROOT, "tools", "refsys", "refctl"), *args, "--id", str(self.ID)],
                              env=self.env, capture_output=True, text=True, timeout=60)

    def end(self, pid):
        if lives(pid):
            os.kill(pid, signal.SIGKILL)

    def boot(self, kind, name="pid"):
        """-> the number of the stand-in; it never reports ready, so refctl gives up"""
        place = os.path.join(self.d, name)
        self.script("fs-uae", STAND_IN % (kind, place))
        r = self.refctl("boot", "--timeout", "2")
        self.assertEqual(r.returncode, 1, r.stderr)
        with open(place) as f:
            pid = int(f.read())
        self.addCleanup(self.end, pid)
        return pid

    def state(self):
        with open(os.path.join(self.d, "inst", str(self.ID), "state.json")) as f:
            return json.load(f)

    def says(self):
        return backend_ref.machine_state(self.ID, 0)

    def check(self, kind, want):
        pid = self.boot(kind)
        xvfb = self.state()["xvfb_pid"]
        self.assertTrue(lives(pid) and lives(xvfb))
        self.assertIn("the emulator runs", self.says())
        r = self.refctl("stop")
        self.assertFalse(lives(pid), "it still runs after stop")
        self.assertFalse(lives(xvfb))
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn(want, self.says())

    def test_one_that_ends_at_once(self):
        self.check("quick", "the emulator has ended: exit status 3")

    def test_one_that_needs_two_seconds(self):
        self.check("slow", "the emulator has ended: exit status 3")

    def test_one_that_ignores_SIGTERM(self):
        self.check("deaf", "the emulator was stopped")

    def test_one_whose_shell_was_killed(self):
        pid = self.boot("slow")
        os.kill(self.state()["fsuae_pid"], signal.SIGKILL)
        self.assertIn("the emulator runs", self.says())
        self.refctl("stop")
        self.assertFalse(lives(pid))

    def test_boot_ends_what_is_left_of_the_last_one(self):
        first = self.boot("deaf", "first")
        os.kill(self.state()["fsuae_pid"], signal.SIGKILL)
        second = self.boot("quick", "second")
        self.assertFalse(lives(first))
        self.assertTrue(lives(second))
        self.refctl("stop")
        self.assertFalse(lives(second))

    def test_one_that_ends_by_itself(self):
        self.boot("ends")
        self.assertIn("the emulator has ended: exit status 4", self.says())
        with open(os.path.join(self.d, "inst", str(self.ID), "logs", "fs-uae.stdout"), "w") as f:
            f.write("first\n" + "more\n" * 20 + "last\n")
        self.assertRegex(self.says(), "last$")
        self.assertNotIn("first", self.says())

    def test_one_that_is_lost(self):
        os.kill(self.boot("quick"), signal.SIGSEGV)
        self.assertIn("the emulator has ended: signal 11", backend_ref.machine_state(self.ID))

    def test_a_number_that_somebody_else_has_now(self):
        """also the caller's own group, and another instance's"""
        other = subprocess.Popen(["sleep", "60"], start_new_session=True)
        self.addCleanup(other.wait)
        self.addCleanup(self.end, other.pid)
        self.boot("quick")
        state = self.state()
        ours = state["fsuae_pid"]
        path = os.path.join(self.d, "inst", str(self.ID), "state.json")
        for pid in (other.pid, os.getpgrp()):
            with open(path, "w") as f:
                json.dump(dict(state, fsuae_pid=pid, xvfb_pid=other.pid), f)
            self.assertEqual(self.refctl("stop").returncode, 0)
            self.assertIsNone(other.poll())
        for pid in (ours, state["xvfb_pid"]):
            self.assertTrue(lives(pid))
        with open(path, "w") as f:
            json.dump(state, f)
        self.refctl("stop")
        self.assertFalse(lives(ours))

    def test_a_machine_of_an_older_refctl(self):
        """Its state has no mark, and its emulator no shell."""
        place, inst = os.path.join(self.d, "old"), os.path.join(self.d, "inst", str(self.ID))
        self.script("fs-uae", STAND_IN % ("slow", place))
        os.makedirs(inst)
        commands = ([self.env["FSUAE"], os.path.join(inst, "ref.fs-uae")],
                    ["python3", "-c", "import time; time.sleep(60)", ":%d" % (self.ID + 100)])
        running = [subprocess.Popen(c, start_new_session=True) for c in commands]
        for p in running:
            self.addCleanup(p.wait)
            self.addCleanup(self.end, p.pid)
        while not os.path.exists(place):
            time.sleep(0.05)
        with open(os.path.join(inst, "state.json"), "w") as f:
            json.dump({"id": self.ID, "fsuae_pid": running[0].pid, "xvfb_pid": running[1].pid,
                       "display": ":%d" % (self.ID + 100), "ready": True}, f)
        self.assertEqual(self.refctl("stop").returncode, 0)
        self.assertFalse(any(lives(p.pid) for p in running))

    def test_what_is_said_without_a_machine(self):
        self.assertIn("the emulator was not started", self.says())
        self.boot("ends")
        self.env["LXA_REF_KICKSTART"] = os.path.join(self.d, "none")
        self.assertEqual(self.refctl("boot", "--timeout", "2").returncode, 1)
        self.assertIn("the emulator was not started", self.says())      # nothing of the one before

    def test_no_emulator_is_said_at_once(self):
        self.env["FSUAE"] = os.path.join(self.d, "none")
        r = self.refctl("boot", "--timeout", "2")
        self.assertEqual(r.returncode, 1)
        self.assertIn("no FS-UAE", r.stderr)


if __name__ == "__main__":
    unittest.main()
