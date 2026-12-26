"""`rdd play`: an app in a persistent private copy (Phase 281)."""
import contextlib
import errno
import io
import json
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import play  # noqa: E402

with open(os.path.join(ROOT, "apps", "kickpascal2.json")) as f:
    KP = json.load(f)


def write(path, data=b""):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def read(path):
    with open(path, "rb") as f:
        return f.read()


class PlayTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="test-play-")
        self.addCleanup(self.remove)
        self.apps = os.path.join(self.tmp, "apps")
        self.source = os.path.join(self.apps, "kickpascal2")
        self.root = os.path.join(self.tmp, "data", "lxa", "play")
        write(os.path.join(self.source, "bin", "KP2", "KP"), b"program")
        write(os.path.join(self.source, "bin", "KP2", "libs", "rct.library"), b"lib")

    def remove(self):
        for d, _, _ in os.walk(self.tmp):
            os.chmod(d, 0o755)
        shutil.rmtree(self.tmp)

    def prepare(self, **kw):
        return play.prepare(KP, self.source, self.root, **kw)

    def test_command_uses_assigns(self):
        cmd = play.command(KP, "/c/kickpascal2", "/b/lxa")
        pairs = list(zip(cmd, cmd[1:]))
        self.assertEqual(cmd[0], "/b/lxa")
        self.assertIn(("--assign", "KP2=/c/kickpascal2/bin/KP2"), pairs)
        self.assertIn(("--assign-add", "LIBS=/c/kickpascal2/bin/KP2/libs"), pairs)
        self.assertIn(("--assign-add", "S=/c/kickpascal2/bin/KP2/s"), pairs)
        self.assertEqual(cmd[-1], "/c/kickpascal2/bin/KP2/KP")
        self.assertNotIn("--rtg", cmd)
        self.assertIn("--rtg", play.command(KP, "/c/kickpascal2", "/b/lxa", rtg=True))

    def test_the_whole_screen_unless_rootless(self):
        for argv, given, other in (([], "--screen", "--rootless"), (["--rootless"], "--rootless", "--screen")):
            cmd = self.run_play(["kickpascal2"] + argv)[3][0][0][1]
            self.assertIn(given, cmd)
            self.assertNotIn(other, cmd)

    def test_second_start_keeps_user_files(self):
        copy, backup, fresh = self.prepare()
        self.assertEqual((copy, backup, fresh), (os.path.join(self.root, "kickpascal2"), None, True))
        write(os.path.join(copy, "bin", "KP2", "mine.p"), b"begin end.")
        write(os.path.join(copy, "bin", "KP2", "KP"), b"configured")
        self.assertEqual(self.prepare(), (copy, None, False))
        self.assertEqual(read(os.path.join(copy, "bin", "KP2", "mine.p")), b"begin end.")
        self.assertEqual(read(os.path.join(copy, "bin", "KP2", "KP")), b"configured")
        self.assertEqual(read(os.path.join(self.source, "bin", "KP2", "KP")), b"program")

    def test_reset_keeps_a_backup(self):
        copy = self.prepare()[0]
        write(os.path.join(copy, "mine.p"), b"first")
        _, one, fresh = self.prepare(reset=True, stamp="20261225-200000")
        self.assertTrue(fresh)
        self.assertEqual(one, copy + ".bak-20261225-200000")
        self.assertFalse(os.path.exists(os.path.join(copy, "mine.p")))
        write(os.path.join(copy, "mine.p"), b"second")
        _, two, _ = self.prepare(reset=True, stamp="20261225-200000")
        self.assertNotEqual(one, two)
        self.assertEqual(read(os.path.join(one, "mine.p")), b"first")
        self.assertEqual(read(os.path.join(two, "mine.p")), b"second")

    def test_reset_without_the_source_leaves_the_copy(self):
        copy = self.prepare()[0]
        shutil.rmtree(self.source)
        with self.assertRaises(play.PlayError):
            self.prepare(reset=True)
        self.assertTrue(os.path.isfile(os.path.join(copy, "bin", "KP2", "KP")))
        self.assertEqual(os.listdir(self.root), ["kickpascal2"])
        self.assertEqual(self.prepare(), (copy, None, False))

    def test_copy_of_a_read_only_source_is_writable(self):
        for d, _, files in os.walk(self.source, topdown=False):
            for name in files:
                os.chmod(os.path.join(d, name), 0o444)
            os.chmod(d, 0o555)
        copy = self.prepare()[0]
        for d, _, files in os.walk(copy):
            for path in [d] + [os.path.join(d, n) for n in files]:
                self.assertTrue(os.stat(path).st_mode & stat.S_IWUSR, path)
        self.assertFalse(os.stat(self.source).st_mode & stat.S_IWUSR)

    def test_links_never_lead_out_of_the_copy(self):
        outside = os.path.join(self.tmp, "outside", "data")
        write(outside, b"original")
        os.symlink(outside, os.path.join(self.source, "out"))
        os.symlink(os.path.join(self.source, "bin", "KP2", "KP"), os.path.join(self.source, "abs"))
        os.symlink("bin/KP2/KP", os.path.join(self.source, "rel"))
        copy = self.prepare()[0]
        for name in ("out", "abs", "rel"):
            real = os.path.realpath(os.path.join(copy, name))
            self.assertTrue(real.startswith(os.path.realpath(copy) + os.sep), "%s -> %s" % (name, real))
        self.assertEqual(read(os.path.join(copy, "out")), b"original")

    def test_interrupted_copy_is_not_taken_for_a_complete_one(self):
        def half(src, dst, **kw):
            write(os.path.join(dst, "bin", "KP2", "KP"), b"pro")
            raise KeyboardInterrupt

        with mock.patch.object(play.shutil, "copytree", half), self.assertRaises(KeyboardInterrupt):
            self.prepare()
        self.assertFalse(os.path.exists(os.path.join(self.root, "kickpascal2")))
        copy, _, fresh = self.prepare()
        self.assertTrue(fresh)
        self.assertEqual(read(os.path.join(copy, "bin", "KP2", "KP")), b"program")
        self.assertEqual(os.listdir(self.root), ["kickpascal2"])

    def failing_rename(self, *fail):
        """os.rename that fails for the calls with these numbers (from 1)"""
        real, calls = os.rename, []

        def rename(src, dst):
            calls.append((src, dst))
            if len(calls) in fail:
                raise OSError(5, "no luck")
            return real(src, dst)
        return mock.patch.object(play.os, "rename", rename)

    def test_failed_reset_puts_the_old_copy_back(self):
        copy = self.prepare()[0]
        mine = os.path.join(copy, "bin", "KP2", "mine.p")
        write(mine, b"mine")
        with self.failing_rename(2), self.assertRaises(play.PlayError) as e:
            self.prepare(reset=True, stamp="S")
        self.assertIn("no luck", str(e.exception))
        self.assertEqual(os.listdir(self.root), ["kickpascal2"])
        self.assertEqual(read(mine), b"mine")

    def test_failed_reset_names_the_backup_when_it_cannot(self):
        copy = self.prepare()[0]
        with self.failing_rename(2, 3), self.assertRaises(play.PlayError) as e:
            self.prepare(reset=True, stamp="S")
        self.assertIn(copy + ".bak-S", str(e.exception))
        self.assertEqual(os.listdir(self.root), ["kickpascal2.bak-S"])

    def test_manifest_by_name(self):
        self.assertEqual(play.load_manifest("kickpascal2"), KP)
        self.assertEqual(play.load_manifest("KickPascal2"), KP)
        self.assertEqual(play.load_manifest("KP2"), KP)     # an alias
        with self.assertRaises(play.PlayError) as e:
            play.load_manifest("kickpasc")
        self.assertIn("kickpascal2", str(e.exception))

    def built(self):
        """A repository root with a built lxa."""
        root = os.path.join(self.tmp, "repo")
        for rel in play.BUILT:
            write(os.path.join(root, rel))
        return root

    def run_play(self, argv, root=None, apps=None):
        """(exit status, stdout, stderr, the exec calls)"""
        def execv(*_):
            self.exec_in = os.getcwd(), os.environ.get("LXA_LOG")

        out, err = io.StringIO(), io.StringIO()
        cwd = os.getcwd()
        env = {"XDG_DATA_HOME": os.path.join(self.tmp, "data")}
        with mock.patch.dict(os.environ, env), mock.patch.object(play, "ROOT", root or self.built()), \
                mock.patch.object(play, "APPS_DIR", apps or self.apps), mock.patch.object(os, "execv", side_effect=execv) as ex, \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            try:
                status = play.main(argv)
            finally:
                os.chdir(cwd)
        return status, out.getvalue(), err.getvalue(), ex.call_args_list

    def test_start_says_what_the_user_must_know(self):
        status, out, err, calls = self.run_play(["kickpascal2"])
        self.assertEqual((status, err), (0, ""))
        lxa, cmd = calls[0][0]
        self.assertEqual(cmd[0], lxa)
        self.assertEqual(cmd[1], "-r")
        self.assertEqual(cmd[-1], os.path.join(self.root, "kickpascal2", "bin", "KP2", "KP"))
        for text in (os.path.join(self.root, "kickpascal2"), "without asking", "save", "Right Ctrl",
                     os.path.join(self.root, "lxa.log")):
            self.assertIn(text, out)
        self.assertEqual(self.exec_in, (os.path.dirname(cmd[-1]), os.path.join(self.root, "lxa.log")))

    def test_ctrl_c_is_one_line(self):
        with mock.patch.object(play.shutil, "copytree", side_effect=KeyboardInterrupt):
            status, _, err, calls = self.run_play(["kickpascal2"])
        self.assertEqual((status, calls), (130, []))
        self.assertEqual(len(err.splitlines()), 1, err)
        self.assertEqual([n for n in os.listdir(self.root) if "partial" in n], [])

    def test_no_reset_while_the_app_runs(self):
        """The real thing: lxa is a program that waits, started by exec."""
        root = self.built()
        with open(os.path.join(root, play.LXA), "w") as f:
            f.write("#!/bin/sh\necho running\nread line\n")
        os.chmod(os.path.join(root, play.LXA), 0o755)
        code = ("import sys; sys.path.insert(0, %r); from rdd import play; play.ROOT, play.APPS_DIR = %r, %r; "
                "sys.exit(play.main(sys.argv[1:]))" % (os.path.join(play.ROOT, "tools"), root, self.apps))
        env = dict(os.environ, XDG_DATA_HOME=os.path.join(self.tmp, "data"))

        def run(*args):
            return subprocess.Popen([sys.executable, "-c", code, "kickpascal2", *args], env=env, text=True,
                                    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)

        def running(p):
            return any(line == "running\n" for line in iter(p.stdout.readline, ""))

        first, second = run(), None
        try:
            self.assertTrue(running(first))
            reset = run("--reset")
            out, err = reset.communicate("\n", timeout=30)
            self.assertEqual(reset.returncode, 1, out)
            self.assertIn("running", err)
            self.assertEqual([n for n in os.listdir(self.root) if ".bak-" in n], [])
            second = run()
            self.assertTrue(running(second))        # a second one may
        finally:
            for p in (first, second):
                if p:
                    p.communicate("\n", timeout=30)
        reset = run("--reset")
        out, err = reset.communicate("\n", timeout=30)
        self.assertEqual((reset.returncode, err), (0, ""))
        self.assertEqual(len([n for n in os.listdir(self.root) if ".bak-" in n]), 1)

    def test_a_file_system_without_locks(self):
        """Some network mounts: only --reset needs the lock, and only when
        there is a copy the app may be running from."""
        self.built()
        none = mock.patch.object(play.fcntl, "flock", side_effect=OSError(errno.ENOLCK, "No locks available"))
        with none:
            status, _, err, calls = self.run_play(["kickpascal2", "--reset"])
            self.assertEqual((status, err, len(calls)), (0, "", 1))
            status, _, err, calls = self.run_play(["kickpascal2"])
            self.assertEqual((status, err, len(calls)), (0, "", 1))
            status, _, err, calls = self.run_play(["kickpascal2", "--reset"])
        self.assertEqual((status, calls), (1, []))
        self.assertIn("cannot tell whether KickPascal 2 is running", err)
        self.assertIn(os.path.join(self.root, "kickpascal2"), err)
        self.assertEqual([n for n in os.listdir(self.root) if ".bak-" in n], [])

    def test_problems_are_messages(self):
        for argv, kw, text in ((["nosuchapp"], {}, "nosuchapp"),
                               (["kickpascal2"], {"apps": os.path.join(self.tmp, "none")}, "LXA_APPS"),
                               (["kickpascal2"], {"root": os.path.join(self.tmp, "unbuilt")}, "./build.sh")):
            status, _, err, calls = self.run_play(argv, **kw)
            self.assertEqual((status, calls), (1, []), argv)
            self.assertIn(text, err)
            self.assertNotIn("Traceback", err)

    def test_data_home(self):
        self.assertEqual(play.play_root({"XDG_DATA_HOME": "/x", "HOME": "/h"}), "/x/lxa/play")
        for env in ({"HOME": "/h"}, {"XDG_DATA_HOME": "", "HOME": "/h"}, {"XDG_DATA_HOME": "rel", "HOME": "/h"}):
            self.assertEqual(play.play_root(env), "/h/.local/share/lxa/play")


if __name__ == "__main__":
    unittest.main()
