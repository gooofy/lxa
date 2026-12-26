"""lxa as a command line tool (Phase 276): the real program is started as a
subprocess, what comes out of stdout, stderr and the exit code is compared
to the byte."""

import contextlib
import os
import pty
import select
import shutil
import signal
import subprocess
import tempfile
import time
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.abspath(os.environ.get("LXA_BUILD", os.path.join(ROOT, "build")))
LXA = os.path.join(BUILD, "host", "bin", "lxa")
TOOL = os.path.join(BUILD, "target", "samples", "Samples", "Tests", "Cli", "clitool")
SCREEN = os.path.join(BUILD, "target", "samples", "Samples", "CloneScreen")


@unittest.skipUnless(os.path.exists(LXA) and os.path.exists(TOOL), "lxa is not built")
class CliTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        """A home where the first run is over."""
        # a job in the background ignores Ctrl-C, and lxa leaves it at that
        cls.addClassCleanup(signal.signal, signal.SIGINT, signal.signal(signal.SIGINT, signal.default_int_handler))
        cls.home = os.path.realpath(tempfile.mkdtemp(prefix="test-cli-home-"))
        cls.addClassCleanup(shutil.rmtree, cls.home)
        # the user's own settings do not count, and there is no display
        cls.env = {k: v for k, v in os.environ.items()
                   if not k.startswith(("LXA_", "SDL_")) and k not in ("DISPLAY", "WAYLAND_DISPLAY")}
        cls.env.update(HOME=cls.home, LXA_AUDIO="0")
        cls.first = subprocess.run([LXA, "C:Version"], env=cls.env, cwd=cls.home, stdin=subprocess.DEVNULL,
                                   capture_output=True, timeout=60)

    def setUp(self):
        self.dir = os.path.realpath(tempfile.mkdtemp(prefix="test-cli-"))
        self.addCleanup(shutil.rmtree, self.dir)
        self.file("hello.txt", b"one line\n")

    def file(self, name, data=b"", where=None):
        path = os.path.join(where or self.dir, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        return path

    def read(self, name):
        with open(os.path.join(self.dir, name), "rb") as f:
            return f.read()

    def tool(self, name="clitool"):
        path = os.path.join(self.dir, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        shutil.copy(TOOL, path)
        return path

    def run_lxa(self, *args, stdin=b"", cwd=None, **env):
        r = subprocess.run([LXA, *args], cwd=cwd or self.dir, env={**self.env, **env}, input=stdin,
                           capture_output=True, timeout=60)
        return r.returncode, r.stdout, r.stderr

    def check(self, expected, *args, **kw):
        self.assertEqual(self.run_lxa(*args, **kw), expected, args)

    def fails(self, code, text, *args, **kw):
        """One line on stderr that names the trouble, nothing on stdout."""
        rc, out, err = self.run_lxa(*args, **kw)
        self.assertEqual((rc, out), (code, b""), err)
        self.assertRegex(err, rb"\Alxa: [^\n]*" + text + rb"[^\n]*\n\Z")

    # -- output ------------------------------------------------------------

    def test_the_first_run_is_one_line_on_stderr(self):
        self.assertEqual(self.first.returncode, 0)
        self.assertRegex(self.first.stdout, rb"\A[^\n]*\n\Z")
        self.assertNotIn(b"lxa:", self.first.stdout)
        self.assertRegex(self.first.stderr, rb"\Alxa: [^\n]*%s/\.lxa[^\n]*\n\Z" % self.home.encode())

    def test_only_the_program_writes_to_stdout(self):
        self.check((0, b"one line\n", b""), "C:Type", "hello.txt")
        self.check((0, b"one line\n", b""), "--screen", "C:Type", "hello.txt")
        self.check((0, b"one line\n", b""), "--deterministic", "C:Type", "hello.txt")

    def test_every_byte_arrives(self):
        self.tool()
        self.check((0, bytes(range(256)), b""), "clitool", "bytes")
        self.check((0, bytes(range(256)) * 300, b""), "clitool", "copy", stdin=bytes(range(256)) * 300)

    def test_the_start_directory_stays_clean(self):
        self.run_lxa("C:Type", "hello.txt")
        self.assertEqual(os.listdir(self.dir), ["hello.txt"])
        with open(os.path.join(self.home, ".lxa", "lxa.log"), "rb") as f:
            self.assertIn(b"_dos_open", f.read())

    def test_the_log_goes_where_LXA_LOG_says(self):
        log = os.path.join(self.dir, "my.log")
        self.check((0, b"one line\n", b""), "C:Type", "hello.txt", LXA_LOG=log)
        self.assertIn(b"_dos_open", self.read("my.log"))
        self.fails(0, b"my.log", "C:Execute", "NIL:", LXA_LOG=os.path.join(self.dir, "no", "my.log"))

    def test_details_on_request_go_to_stderr(self):
        rc, out, err = self.run_lxa("-v", "C:Type", "hello.txt")
        self.assertEqual((rc, out), (0, b"one line\n"))
        self.assertIn(b"_dos_open", err)

    def test_the_console_is_not_the_output(self):
        """`*` is the console whatever the output is redirected to."""
        self.tool()
        self.check((0, b"output\n", b"console\n"), "clitool", "console")

    def test_help_goes_to_stdout(self):
        rc, out, err = self.run_lxa("--help")
        self.assertEqual((rc, err), (0, b""))
        self.assertIn(b"--assign", out)

    # -- the exit code -------------------------------------------------------

    def test_the_exit_code_is_the_programs(self):
        self.tool()
        for rc in (0, 5, 10, 20, 42, 255):
            self.check((rc, b"", b""), "clitool", "rc", str(rc))
        for rc in (-1, 256, 1000):      # none that would pass for another one
            self.check((255, b"", b""), "clitool", "rc", str(rc))

    def test_lxas_own_failures(self):
        self.fails(127, b"nosuch", "nosuch")
        self.fails(127, b"SYS:C/nosuch", "SYS:C/nosuch")
        self.fails(127, b"/no/such", "/no/such")
        self.fails(126, b"hello.txt", "hello.txt")
        self.fails(125, b"-x", "-x")
        self.fails(125, b"-c", "-c")
        self.fails(125, b"no.ini", "-c", "no.ini", "C:Type", "hello.txt")
        self.fails(125, b"no.rom", "-r", "no.rom", "C:Type", "hello.txt")
        self.fails(125, b"too long", "C:Type", "x" * 5000)
        self.file("lost.ini", b"[drives]\nSYS = /no/such/dir\n")
        self.fails(125, b"/no/such/dir", "-c", "lost.ini", "C:Type", "hello.txt")

    def test_a_crash(self):
        self.tool()
        self.fails(139, b"CWD:clitool crashed: divide by zero", "clitool", "crash")

    # -- input ---------------------------------------------------------------

    def test_input_from_a_file_and_a_pipe(self):
        self.tool()
        self.check((0, b"a\nb", b""), "clitool", "copy", stdin=b"a\nb")
        self.check((0, b"", b""), "clitool", "copy")
        with open(os.path.join(self.dir, "hello.txt"), "rb") as f:
            r = subprocess.run([LXA, "clitool", "copy"], cwd=self.dir, env=self.env, stdin=f, capture_output=True,
                               timeout=60)
        self.assertEqual((r.returncode, r.stdout, r.stderr), (0, b"one line\n", b""))
        self.check((0, b"input no\noutput no\n", b""), "clitool", "interactive")

    def test_a_shell_script_from_a_pipe(self):
        """no greeting and no prompt; the script's return code"""
        self.check((5, b"hi\none line\n", b""), stdin=b"echo hi\ntype hello.txt\nquit 5\n")

    # -- the current directory -------------------------------------------------

    def test_names_are_relative_to_the_start_directory(self):
        self.file("sub/inner.txt", b"inner\n")
        self.check((0, b"inner\n", b""), "C:Type", "sub/inner.txt")
        self.assertEqual(self.run_lxa("C:Copy", "hello.txt", "sub/copy.txt")[0], 0)
        self.assertEqual(self.read("sub/copy.txt"), b"one line\n")
        self.assertEqual(self.run_lxa("C:Delete", "sub/copy.txt", "QUIET")[0], 0)
        self.assertEqual(os.listdir(os.path.join(self.dir, "sub")), ["inner.txt"])
        self.assertEqual(self.run_lxa("C:MakeDir", "new")[0], 0)
        self.assertTrue(os.path.isdir(os.path.join(self.dir, "new")))

    def test_the_directory_has_a_name_that_can_be_passed_on(self):
        self.tool("bin/clitool")
        self.check((0, b"CWD:\nfound\nCWD:bin\nfound\n", b""), "bin/clitool", "names", "hello.txt")
        other = os.path.realpath(tempfile.mkdtemp(prefix="test-cli-prog-"))
        self.addCleanup(shutil.rmtree, other)
        shutil.copy(TOOL, other)
        self.check((0, b"CWD:\nfound\nPROG:\nfound\n", b""), os.path.join(other, "clitool"), "names", "hello.txt")

    def test_a_program_started_by_the_program(self):
        self.tool()
        self.check((0, b"one line\n", b""), "clitool", "run", '"type hello.txt"')

    def test_a_directory_above_the_start_directory(self):
        """CWD: is a volume, and a volume's root has no parent: an error, not
        a file of the same name below."""
        self.file("tmp/x", b"wrong\n")
        rc, out, _ = self.run_lxa("C:Type", "/tmp/x")
        self.assertEqual(rc, 10)
        self.assertNotIn(b"wrong", out)

    def test_the_root_directory(self):
        path = os.path.join(self.dir, "hello.txt")
        self.check((0, b"one line\n", b""), "C:Type", path[1:], cwd="/")
        self.check((0, b"one line\n", b""), "--assign", "ROOT=/", "C:Type", "ROOT:" + path[1:])
        self.tool()
        self.check((0, b"CWD:\nfound\nCWD:%s\nfound\n" % self.dir[1:].encode(), b""),
                   self.dir + "/clitool", "names", path[1:], cwd="/")

    # -- which program -----------------------------------------------------------

    def test_ways_to_name_the_program(self):
        self.tool("sub/clitool")
        for name in ("sub/clitool", "./sub/clitool", self.dir + "/sub/clitool", "CWD:sub/clitool"):
            self.check((3, b"", b""), name, "rc", "3")
        self.check((3, b"", b""), "clitool", "rc", "3", cwd=self.dir + "/sub")
        self.check((3, b"", b""), "../sub/clitool", "rc", "3", cwd=self.dir + "/sub")
        for name in ("SYS:C/Type", "C:Type", "Type", "type", "C/Type", self.home + "/.lxa/System/C/Type"):
            self.check((0, b"one line\n", b""), name, "hello.txt")
        os.symlink(self.dir + "/sub/clitool", self.dir + "/link")
        self.check((0, b"CWD:\nfound\nCWD:sub\nfound\n", b""), "link", "names", "hello.txt")

    # -- no display ----------------------------------------------------------------

    def test_a_program_that_wants_a_window_without_a_display(self):
        rc, out, err = self.run_lxa("--deterministic", SCREEN)
        self.assertRegex(err, rb"\Alxa: [^\n]*display[^\n]*\n\Z")

    # -- signals ---------------------------------------------------------------

    def start(self, *args):
        """lxa at a terminal of its own, when the program is ready"""
        self.tool()
        pid, fd = pty.fork()
        if pid == 0:
            os.chdir(self.dir)
            os.execve(LXA, [LXA, *args], self.env)
        self.addCleanup(os.close, fd)
        self.pid, self.fd, self.seen = pid, fd, b""
        self.expect(b"ready\r\n")

    def expect(self, text):
        while text not in self.seen:
            data = b""
            if select.select([self.fd], [], [], 20)[0]:
                with contextlib.suppress(OSError):      # EIO: lxa has ended
                    data = os.read(self.fd, 1000)
            if not data:
                self.fail("no %r in %r" % (text, self.seen))
            self.seen += data

    def ended(self, seconds=5):
        """the exit code; lxa is killed when it does not end by itself"""
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            pid, status = os.waitpid(self.pid, os.WNOHANG)
            if pid:
                return os.waitstatus_to_exitcode(status)
            time.sleep(0.01)
        os.kill(self.pid, signal.SIGKILL)
        os.waitpid(self.pid, 0)
        return "stuck"

    def test_ctrl_c_is_a_break(self):
        self.start("clitool", "wait")
        os.write(self.fd, b"\x03")
        self.expect(b"break\r\n")
        self.assertEqual(self.ended(), 5)

    def test_ctrl_c_twice_ends_a_program_that_goes_on(self):
        for deed, wait in (("deaf", 1.5), ("deaf", 0.2), ("swallow", 0.2), ("busy", 0.2), ("busy", 1.5)):
            with self.subTest(deed=deed, wait=wait):
                self.start("clitool", deed)
                os.write(self.fd, b"\x03")
                time.sleep(wait)
                self.assertEqual(os.waitpid(self.pid, os.WNOHANG), (0, 0), "one is a break only")
                os.write(self.fd, b"\x03")
                self.assertEqual(self.ended(), 130)

    def test_a_program_may_take_one_break_after_the_other(self):
        self.start("clitool", "swallow")
        for n in range(1, 4):
            os.write(self.fd, b"\x03")
            self.expect(b"break\r\n")
            self.seen = b""
            time.sleep(1.2)
            self.assertEqual(os.waitpid(self.pid, os.WNOHANG), (0, 0), n)
        os.kill(self.pid, signal.SIGTERM)
        self.assertEqual(self.ended(), 143)

    def test_ctrl_c_while_the_program_reads(self):
        """3.1 goes on reading; the second one ends lxa"""
        self.tool()
        p = subprocess.Popen([LXA, "clitool", "copy"], cwd=self.dir, env=self.env, stdin=subprocess.PIPE,
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.addCleanup(p.communicate)
        self.addCleanup(p.kill)
        p.stdin.write(b"x")
        p.stdin.flush()
        self.assertEqual(p.stdout.read(1), b"x")
        p.send_signal(signal.SIGINT)
        time.sleep(0.2)
        self.assertIsNone(p.poll())
        p.send_signal(signal.SIGINT)
        self.assertEqual(p.wait(5), 130)

    def test_sigterm_ends_lxa(self):
        for deed in ("wait", "busy"):
            with self.subTest(deed=deed):
                self.start("clitool", deed)
                os.kill(self.pid, signal.SIGTERM)
                self.assertEqual(self.ended(), 143)

    def test_the_shell_at_a_terminal(self):
        self.tool()
        pid, self.fd = pty.fork()
        if pid == 0:
            os.chdir(self.dir)
            os.execve(LXA, [LXA], self.env)
        self.addCleanup(os.close, self.fd)
        self.pid, self.seen = pid, b""
        self.expect(b"1> ")
        os.write(self.fd, b"clitool wait\n")
        self.expect(b"ready\r\n")
        self.seen = b""
        os.write(self.fd, b"\x03")
        self.expect(b"1> ")
        self.seen = b""
        os.write(self.fd, b"type hello.txt\n")      # not broken by what is over
        self.expect(b"one line\r\n")
        self.expect(b"1> ")
        os.write(self.fd, b"\x04")                  # Ctrl-D: the end of the input
        self.assertEqual(self.ended(), 0)


if __name__ == "__main__":
    unittest.main()
