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

from rdd import appfiles, play  # noqa: E402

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
        self.assertNotIn("--workbench", cmd)
        cmd = play.command(KP, "/c/kickpascal2", "/b/lxa", workbench="640x256x4")
        self.assertEqual(cmd[cmd.index("--workbench") + 1], "640x256x4")

    def test_assigns_ignore_case(self):
        """AmigaDOS does, and an archive may spell a drawer in another way
        than the manifest (ACE: aide/Libs)."""
        os.makedirs(os.path.join(self.tmp, "Foo", "Aide", "Libs"))
        cmd = play.command({"dir": "Foo", "executable": "foo", "assigns": {"LIBS": "aide/libs", "GONE": "aide/no"}},
                           os.path.join(self.tmp, "Foo"), "lxa")
        self.assertIn("LIBS=%s" % os.path.join(self.tmp, "Foo", "Aide", "Libs"), cmd)
        self.assertIn("GONE=%s" % os.path.join(self.tmp, "Foo", "aide", "no"), cmd)    # lxa names it

    def test_the_directory_of_the_app_itself(self):
        top = os.path.join(self.tmp, "Foo")
        os.makedirs(os.path.join(top, "Sub"))
        self.assertEqual(appfiles.locate_dir(top, "."), top)
        self.assertEqual(appfiles.locate_dir(top, "./sub"), os.path.join(top, "Sub"))
        self.assertIsNone(appfiles.locate_dir(top, "none"))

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
        for rel in play.BUILT + (play.NO_FAST_MEM, play.RUN_SCRIPT):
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
                     os.path.join(self.root, "kickpascal2.log")):
            self.assertIn(text, out)
        self.assertNotIn("previous.log", out)       # there was no run before
        self.assertEqual(self.exec_in, (os.path.dirname(cmd[-1]), os.path.join(self.root, "kickpascal2.log")))

    def needs(self, start, fonts=True):
        """run_play() of an app that needs `start`, with or without the
        Workbench's fonts -> (.., the command, their directory)."""
        m = dict(KP, start=start)
        refsys = os.path.join(self.tmp, "refsys")
        for profile in ("aga", "rtg") if fonts else ():
            write(os.path.join(refsys, "SYS-" + profile, "Fonts", "topaz", "11"), b"font")
        with mock.patch.object(play, "load_manifest", return_value=m), \
                mock.patch.dict(os.environ, {"LXA_REFSYS_DIR": refsys}):
            status, out, err, calls = self.run_play(["kickpascal2"])
        self.assertEqual((status, err), (0, ""))
        self.refsys = refsys
        return out, calls[0][0][1], os.path.join(self.root, ".fonts-aga")

    def test_arguments_and_stack(self):
        self.prepare()      # a copy made before the manifest said so
        _, cmd, _ = self.needs({"args": "-PED x y", "stack": 65536})
        self.assertEqual(cmd[-2:], [os.path.join(self.root, "kickpascal2", "bin", "KP2", "KP"), "-PED x y"])
        self.assertIn(("--stack", "65536"), list(zip(cmd, cmd[1:])))
        self.assertNotIn("--stack", self.needs({})[1])

    def test_graphics_card(self):
        m = {"dir": "Foo", "executable": "foo"}
        self.assertIn("--rtg", play.command({**m, "start": {"rtg": True}}, "/c/Foo", "lxa"))
        self.assertNotIn("--rtg", play.command({**m, "start": {"rtg": False}}, "/c/Foo", "lxa"))

    def test_workbench_fonts(self):
        m_out, cmd, fonts = self.needs({"fonts": "wb31"})
        self.assertIn(("--assign-add", "FONTS=" + fonts), list(zip(cmd, cmd[1:])))
        self.assertNotIn("missing", m_out)
        cmd = play.command(dict(KP, assigns={"FONTS": "f"}, start={"fonts": "wb31"}), "/c", "/b/lxa", fonts=fonts)
        self.assertLess(cmd.index("FONTS=/c/f"), cmd.index("FONTS=" + fonts))
        self.assertFalse([a for a in self.needs({})[1] if a.startswith("FONTS")])

    def test_the_program_gets_a_copy_of_the_fonts(self):
        """FONTS: is writable: the reference system must stay as it is."""
        _, _, fonts = self.needs({"fonts": "wb31"})
        original = os.path.join(self.refsys, "SYS-aga", "Fonts")
        write(os.path.join(fonts, "topaz", "11"), b"changed")
        self.assertEqual(read(os.path.join(original, "topaz", "11")), b"font")
        self.assertIn("FONTS=" + fonts, self.needs({"fonts": "wb31"})[1])
        self.assertEqual(read(os.path.join(fonts, "topaz", "11")), b"changed")
        shutil.rmtree(self.refsys)      # the copy is enough
        out, cmd, _ = self.needs({"fonts": "wb31"}, fonts=False)
        self.assertIn("FONTS=" + fonts, cmd)
        self.assertNotIn("missing", out)
        self.assertEqual([n for n in os.listdir(self.root) if "partial" in n], [])

    def test_fonts_that_cannot_be_copied(self):
        self.prepare()
        with mock.patch.object(play.shutil, "copytree", side_effect=OSError(28, "No space left on device")):
            out, cmd, _ = self.needs({"fonts": "wb31"})
        self.assertFalse([a for a in cmd if a.startswith("FONTS")])
        self.assertIn("No space left on device", out)

    def test_without_the_workbench_fonts(self):
        out, cmd, fonts = self.needs({"fonts": "wb31"}, fonts=False)
        self.assertFalse([a for a in cmd if a.startswith("FONTS")])
        fonts = os.path.join(self.refsys, "SYS-aga", "Fonts")
        lines = [n for n in out.splitlines() if fonts in n]
        self.assertEqual(len(lines), 1, out)
        self.assertIn("missing", lines[0])
        self.assertNotIn(fonts, self.needs({}, fonts=False)[0])

    def test_without_fast_memory(self):
        _, cmd, _ = self.needs({"fast": False, "args": "a b"})
        self.assertTrue(cmd[-3].endswith("/Tests/Dos/NoFastMem"), cmd)
        self.assertEqual(cmd[-2:], ['"CWD:KP"', "a b"])
        self.assertEqual(self.exec_in[0], os.path.join(self.root, "kickpascal2", "bin", "KP2"))

    def test_commands_before(self):
        """The program starts from a shell that has run them, with its stack."""
        _, cmd, _ = self.needs({"before": ["Path M2: ADD", 'Echo "a b"'], "args": "x y", "stack": 65536})
        self.assertTrue(cmd[-2].endswith("/Tests/Dos/RunScript"), cmd)
        self.assertEqual(cmd[-1], 'Path M2: ADD;;Echo "a b";;Stack 65536;;"CWD:KP" x y')
        self.assertEqual(self.exec_in[0], os.path.join(self.root, "kickpascal2", "bin", "KP2"))

    def test_own_examples_are_put_into_a_new_copy(self):
        write(os.path.join(self.tmp, "own", "Ex.p"), b"example")
        start = {"files": {"bin/KP2/Ex.p": "own/Ex.p"}}
        there = os.path.join(self.root, "kickpascal2", "bin", "KP2", "Ex.p")
        with mock.patch.object(play, "EXAMPLES", self.tmp):
            self.needs(start)
            self.assertEqual(read(there), b"example")
            write(there, b"the user's work")
            self.needs(start)
        self.assertEqual(read(there), b"the user's work")
        self.assertFalse(os.path.exists(os.path.join(self.source, "bin", "KP2", "Ex.p")))

    def test_an_example_does_not_go_through_a_link(self):
        write(os.path.join(self.tmp, "own", "Ex.p"), b"example")
        os.symlink("bin/KP2/KP", os.path.join(self.source, "Ex.p"))
        with mock.patch.object(play, "EXAMPLES", self.tmp):
            with self.assertRaisesRegex(play.PlayError, "Ex.p is a symbolic link"):
                play.prepare(dict(KP, start={"files": {"Ex.p": "own/Ex.p"}}), self.source, self.root)
        self.assertEqual(os.listdir(self.root), [])

    def test_ctrl_c_is_one_line(self):
        with mock.patch.object(play.shutil, "copytree", side_effect=KeyboardInterrupt):
            status, _, err, calls = self.run_play(["kickpascal2"])
        self.assertEqual((status, calls), (130, []))
        self.assertEqual(len(err.splitlines()), 1, err)
        self.assertEqual([n for n in os.listdir(self.root) if "partial" in n], [])

    def waiting_lxa(self, script):
        """The real thing: lxa is a program that says "running" and waits,
        started by exec -> a function that starts `rdd play kickpascal2`."""
        root = self.built()
        with open(os.path.join(root, play.LXA), "w") as f:
            f.write("#!/bin/sh\n%s\necho running\nread line\n" % script)
        os.chmod(os.path.join(root, play.LXA), 0o755)
        code = ("import sys; sys.path.insert(0, %r); from rdd import play; play.ROOT, play.APPS_DIR = %r, %r; "
                "sys.exit(play.main(sys.argv[1:]))" % (os.path.join(play.ROOT, "tools"), root, self.apps))
        env = dict(os.environ, XDG_DATA_HOME=os.path.join(self.tmp, "data"))

        def run(*args, **more):
            return subprocess.Popen([sys.executable, "-c", code, "kickpascal2", *args], env=dict(env, **more), text=True,
                                    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        return run

    @staticmethod
    def running(p):
        return any(line == "running\n" for line in iter(p.stdout.readline, ""))

    def test_no_reset_while_the_app_runs(self):
        run, running = self.waiting_lxa(""), self.running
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

    def logs(self):
        return {n: read(os.path.join(self.root, n)).decode() for n in os.listdir(self.root) if n.endswith(".log")}

    def test_each_run_has_its_log_and_the_previous_one_is_kept(self):
        write(os.path.join(self.root, "lxa.log"), b"from before")
        run = self.waiting_lxa('echo "$RUN" > "$LXA_LOG"')

        def once(name):
            p = run(RUN=name)
            self.assertTrue(self.running(p))
            return p

        def end(p):
            p.communicate("\n", timeout=30)

        end(once("one"))
        self.assertEqual(self.logs(), {"lxa.log": "from before", "kickpascal2.log": "one\n"})
        end(once("two"))
        self.assertEqual(self.logs(), {"lxa.log": "from before", "kickpascal2.log": "two\n",
                                       "kickpascal2.previous.log": "one\n"})
        three = once("three")
        four = once("four")         # at the same time
        try:
            self.assertEqual(self.logs(), {"lxa.log": "from before", "kickpascal2.log": "three\n",
                                           "kickpascal2.previous.log": "two\n", "kickpascal2.2.log": "four\n"})
        finally:
            end(three)
        five = once("five")         # while the second one still runs
        end(five)
        end(four)
        self.assertEqual(self.logs(), {"lxa.log": "from before", "kickpascal2.log": "five\n",
                                       "kickpascal2.previous.log": "three\n", "kickpascal2.2.log": "four\n"})

    def released(self):
        """run_play() keeps the lock of the log, which a program that ended does not."""
        return mock.patch.object(play.fcntl, "flock")

    def test_the_log_of_the_run_before_is_named_when_there_is_one(self):
        self.run_play(["kickpascal2"])
        write(os.path.join(self.root, "kickpascal2.log"), b"first")
        with self.released():
            out = self.run_play(["kickpascal2"])[1]
        self.assertIn(os.path.join(self.root, "kickpascal2.previous.log"), out)

    def test_a_full_disk_does_not_keep_the_program_from_starting(self):
        log, previous = (os.path.join(self.root, "kickpascal2" + n) for n in (".log", ".previous.log"))
        full = OSError(errno.ENOSPC, "No space left on device")
        self.run_play(["kickpascal2"])
        write(log, b"second")
        write(previous, b"first")

        def half(source, target):
            write(target, b"sec")
            raise full

        with self.released(), mock.patch.object(play.shutil, "copyfile", side_effect=half):
            status, out, err, calls = self.run_play(["kickpascal2"])
        self.assertEqual((status, len(calls)), (0, 1))
        self.assertIn("is not kept: No space left on device", err)
        self.assertIn(log, out)
        self.assertNotIn(previous, out)
        self.assertEqual(self.logs(), {"kickpascal2.log": "second", "kickpascal2.previous.log": "first"})
        self.assertEqual([n for n in os.listdir(self.root) if n.endswith(".new")], [])

        real = os.open

        def no_log(path, *args, **kw):
            if path == log:
                raise full
            return real(path, *args, **kw)

        with self.released(), mock.patch.object(play.os, "open", side_effect=no_log):
            status, out, err, calls = self.run_play(["kickpascal2"])
        self.assertEqual((status, len(calls)), (0, 1))
        self.assertIn("No space left on device", err)
        self.assertNotIn("previous.log", out)

    def test_a_start_that_fails_leaves_the_logs(self):
        self.run_play(["kickpascal2"])
        write(os.path.join(self.root, "kickpascal2.log"), b"crash")
        shutil.rmtree(os.path.join(self.root, "kickpascal2", "bin"))
        self.assertEqual(self.run_play(["kickpascal2"])[0], 1)
        self.assertEqual(self.logs(), {"kickpascal2.log": "crash"})

    def test_a_file_system_without_locks(self):
        """Some network mounts: only --reset needs the lock, and only when
        there is a copy the app may be running from."""
        self.built()
        none = mock.patch.object(play.fcntl, "flock", side_effect=OSError(errno.ENOLCK, "No locks available"))
        with none:
            status, _, err, calls = self.run_play(["kickpascal2", "--reset"])
            self.assertEqual((status, err, len(calls)), (0, "", 1))
            write(os.path.join(self.root, "kickpascal2.log"), b"first")
            status, _, err, calls = self.run_play(["kickpascal2"])
            self.assertEqual((status, err, len(calls)), (0, "", 1))
            self.assertEqual(self.logs()["kickpascal2.previous.log"], "first")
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
