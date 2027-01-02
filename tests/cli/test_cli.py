"""lxa as a command line tool (Phase 276): the real program is started as a
subprocess, what comes out of stdout, stderr and the exit code is compared
to the byte."""

import contextlib
import fcntl
import os
import pty
import re
import resource
import select
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest

import hostenv

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.abspath(os.environ.get("LXA_BUILD", os.path.join(ROOT, "build")))
LXA = os.path.join(BUILD, "host", "bin", "lxa")
TOOL = os.path.join(BUILD, "target", "samples", "Samples", "Tests", "Cli", "clitool")
FOREIGN = os.path.join(os.path.dirname(TOOL), "foreigndev")
SCREEN = os.path.join(BUILD, "target", "samples", "Samples", "CloneScreen")
# what lxa up to 0.15 wrote into each new config.ini
OLD_DEFAULT = (b"# Track each Intuition window as a separate host window by default\n"
               b"rootless_mode = true\n")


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
        cls.env = hostenv.private(cls.home, LXA_AUDIO="0", LXA_CLIPBOARD="0", LXA_WORKBENCH="640x256x4")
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

    def config(self):
        with open(os.path.join(self.home, ".lxa", "config.ini"), "rb") as f:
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
        self.check((0, b"one line\n", b""), "--deterministic", "C:Type", "hello.txt")

    def test_wrong_amiga_keys(self):
        """One line for the user, and the program runs."""
        for setting, told in (("right_amiga = ralt, altgr", "right_amiga: unknown key 'altgr'"),
                              ("right_amiga = f12\nleft_amiga = F12", "left_amiga and right_amiga: both have the key 'f12'")):
            config = self.file("own.ini", self.config() + b"\n[keyboard]\n" + setting.encode() + b"\n")
            self.check((0, b"one line\n", b"lxa: config.ini [keyboard] " + told.encode() + b", the default stays; the keys "
                        b"are ralt, lalt, rctrl, lctrl, lsuper, rsuper, menu, capslock, scrolllock, pause, printscreen, "
                        b"f11, f12, home, end, pageup, pagedown, numlock\n"), "-c", config, "C:Type", "hello.txt")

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

    def test_an_input_handler_that_is_added_twice_is_in_the_log(self):
        """AmigaOS 3.1 stands still then; lxa goes on and says so, once for each time."""
        self.tool()
        log = os.path.join(self.dir, "my.log")
        self.check((0, b"alive\n", b""), "clitool", "twice", LXA_LOG=log)
        told = [l for l in self.read("my.log").split(b"\n") if b"is added twice" in l]
        self.assertEqual(len(told), 1, told)
        self.assertIn(b"clitool twice", told[0])
        other = os.path.join(self.dir, "other.log")     # lxa's own handlers are added once
        self.check((0, b"one line\n", b""), "C:Type", "hello.txt", LXA_LOG=other)
        self.assertNotIn(b"is added twice", self.read("other.log"))

    def test_details_on_request_go_to_stderr(self):
        rc, out, err = self.run_lxa("-v", "C:Type", "hello.txt")
        self.assertEqual((rc, out), (0, b"one line\n"))
        self.assertIn(b"_dos_open", err)

    def test_the_console_is_not_the_output(self):
        """`*` is the console whatever the output is redirected to."""
        self.tool()
        self.check((0, b"output\n", b"console\n"), "clitool", "console")

    def test_who_has_the_terminal_as_console(self):
        """"*" is the terminal for the program that lxa starts and for what a
        shell runs, in front or with Run, whatever stdin and stdout are, and
        for none that has no console (what 3.1 does then: probe dos/nocon)."""
        type_it = "C:Type hello.txt TO *"
        self.check((0, b"", b"one line\n"), *type_it.split())
        self.check((0, b"", b"one line\n"), *type_it.split(), stdin=b"not read\n")
        self.file("script", f"{type_it}\n".encode())
        self.check((0, b"", b"one line\n"), "C:Execute", "script")
        for line, err in ((f"Run >own {type_it}", b"one line\n"),
                          ("Run >own C:Type hello.txt", b"one line\n"),
                          ("Run >own C:Type >theirs hello.txt", b""),
                          (f"Run >NIL: {type_it}", b""),
                          ("Run >NIL: C:Type hello.txt", b"")):
            self.file("script", f"{line}\nWait 1\n".encode())
            with self.subTest(line):
                self.check((0, b"", err), "C:Execute", "script")
        self.assertEqual(self.read("theirs"), b"one line\n")
        code, out, err = self.run_lxa("C:Run", *type_it.split())
        self.assertEqual((code, re.sub(rb"\d", b"n", out), err), (0, b"[CLI n]\n", b"one line\n"))

    def test_lxas_own_remarks_are_no_output(self):
        self.tool()
        self.check((0, b"hi\n", b""), "clitool", "nowhere")

    def test_file_dates_are_local_time(self):
        """AmigaOS knows no other, the clock of the program is that, too.
        With summer time, where the date of the file counts, not today's."""
        path = os.path.join(self.dir, "hello.txt")
        for month, utc, shown in ((1, 1705316400, b"15-Jan-24 12:00:00"), (7, 1721041200, b"15-Jul-24 13:00:00")):
            os.utime(path, (utc, utc))
            rc, out, err = self.run_lxa("C:List", "hello.txt", TZ="CET-1CEST,M3.5.0,M10.5.0/3")
            self.assertEqual((rc, err), (0, b""))
            self.assertIn(shown, out)
            rc, out, err = self.run_lxa("--deterministic", "C:List", "hello.txt", TZ="CET-1CEST,M3.5.0,M10.5.0/3")
            self.assertIn(b" 11:00:00\n", out)
            os.utime(path, (0, 0))
            self.check((0, b"", b""), "C:SetDate", "hello.txt", shown[:9].decode(), shown[10:].decode(),
                       TZ="CET-1CEST,M3.5.0,M10.5.0/3")
            self.assertEqual(int(os.stat(path).st_mtime), utc)

    def ticks(self, summer, winter):
        """IntuiTicks while summer time (UTC+1) begins and ends at these moments:
        (seconds the Amiga's clock went on, seconds it took)"""
        def rule(moment, offset):
            # Jn does not count 29 February
            t = time.gmtime(moment + offset)
            leap = t.tm_yday > 60 and t.tm_year % 4 == 0
            return "J%d/%s" % (t.tm_yday - leap, time.strftime("%H:%M:%S", t))
        started = time.monotonic()
        rc, out, _ = self.run_lxa("clitool", "ticks", TZ="WIN0SUM-1,%s,%s" % (rule(summer, 0), rule(winter, 3600)))
        took = time.monotonic() - started
        self.assertEqual(rc, 0)
        self.assertRegex(out, rb"\A30 ticks, -?\d+ s\n\Z")
        return int(out.split()[2]), took

    def test_ticks_go_on_when_the_clock_jumps(self):
        """One every 6 frames, when summer time ends (the clock goes back an
        hour) and when it begins: no pause, and none to make up for."""
        self.tool()
        months = 90 * 86400
        for summer, winter, hour in ((-months, 2, -3600), (2, months, 3600)):
            with self.subTest(hour):
                now = time.time()
                clock, took = self.ticks(now + summer, now + winter)
                self.assertGreater(took, 3)
                self.assertLess(abs(clock - hour), 60)

    # -- the list of devices, volumes and assigns ----------------------------

    def test_the_dos_list_while_it_changes(self):
        self.tool()
        self.check((0, b"System:\n", b""), "clitool", "doslist", "nested")
        self.check((0, b"removed\nSECOND\nFIRST\nmemory\n", b""), "clitool", "doslist", "removed")
        self.check((0, b"no lock\nlock\n", b""), "clitool", "doslist", "full")

    def test_more_drives_than_handlers(self):
        self.tool()
        home = os.path.join(self.dir, "home")
        shutil.copytree(self.home, home)
        with open(os.path.join(home, ".lxa", "config.ini"), "a") as f:
            f.write("\n[drives]\n")
            for i in range(20):
                os.mkdir(os.path.join(self.dir, "drive%d" % i))
                f.write("X%d = %s\n" % (i, os.path.join(self.dir, "drive%d" % i)))
        self.check((0, b"right\n", b""), "clitool", "doslist", "ports", HOME=home)

    # -- a full disk ---------------------------------------------------------

    def test_output_that_cannot_be_written(self):
        """Type and List return 0 on 3.1 too (a requester tells the user)."""
        for args in (("C:List", "SYS:C"), ("C:Type", "hello.txt"), ("clitool", "bytes")):
            self.tool()
            with open("/dev/full", "wb") as full:
                r = subprocess.run([LXA, *args], cwd=self.dir, env=self.env, stdin=subprocess.DEVNULL, stdout=full,
                                   stderr=subprocess.PIPE, timeout=60)
            self.assertEqual(r.returncode, 20 if args[0] == "clitool" else 125, args)
            self.assertRegex(r.stderr, rb"\Alxa: [^\n]*output[^\n]*No space left[^\n]*\n\Z")

    def test_a_file_that_becomes_too_large(self):
        self.file("big", b"0123456789abcde\n" * 5000)

        def limit():
            signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
            resource.setrlimit(resource.RLIMIT_FSIZE, (40000, 40000))
        for args in (("C:Type", "big"), ("C:Type", "big", "TO", "out"), ("C:Join", "big", "AS", "out")):
            with open(os.path.join(self.dir, "out"), "wb") as out:
                r = subprocess.run([LXA, *args], cwd=self.dir, env={**self.env, "LXA_LOG": "/dev/null"}, stdout=out,
                                   stdin=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=60, preexec_fn=limit)
            self.assertNotEqual(r.returncode, 0, args)
            self.assertRegex(r.stderr, rb"\Alxa: [^\n]*out[^\n]*File too large[^\n]*\n")

    def test_the_answers_of_dos_library_on_a_full_disk(self):
        """What 3.1 answers: nothing is lost from the buffer, Flush() and
        Close() do not tell."""
        self.tool()
        rc, out, err = self.run_lxa("--assign", "DEV=/dev", "clitool", "full", "DEV:full")
        self.assertEqual([line.rsplit(" = ", 1)[1] for line in out.decode().splitlines()],
                         ["-1 221", "120 0", "-1 0", "-1 0", "0 0", "-1 0", "10 0", "-1 0", "181 0", "-1 0", "-1 0",
                          "-1 0", "-1 0", "-1 0"])
        self.assertEqual(rc, 125)
        self.assertRegex(err, rb"\Alxa: [^\n]*/dev/full[^\n]*\n\Z")

    def test_help_goes_to_stdout(self):
        rc, out, err = self.run_lxa("--help")
        self.assertEqual((rc, err), (0, b""))
        self.assertIn(b"--assign", out)

    def test_the_version(self):
        with open(os.path.join(ROOT, "src/include/lxa_version.h")) as f:
            version = re.search(r'LXA_VERSION_STRING\s+"([^"]+)"', f.read()).group(1).encode()
        self.assertEqual(self.run_lxa("--version"), (0, b"lxa %s\n" % version, b""))
        with open(os.path.join(BUILD, "CMakeCache.txt"), "rb") as f:
            self.assertIn(b"CMAKE_PROJECT_VERSION:STATIC=%s\n" % version, f.read())
        with open(os.path.join(BUILD, "target", "sys", "System", "Shell"), "rb") as f:     # in its first line
            self.assertIn(b"\0%s\0" % version, f.read())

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

    def test_a_crash_in_a_command_of_a_script(self):
        """The Shell waits for a command that never returns; without a window
        nobody can do anything about it."""
        self.tool()
        self.file("script", b"echo one\nclitool crash\necho two\n")
        rc, out, err = self.run_lxa("C:Execute", "script")
        self.assertEqual((rc, out), (139, b"one\n"))
        self.assertRegex(err, rb"\Alxa: clitool crashed: divide by zero[^\n]*\n\Z")
        rc, out, err = self.run_lxa("clitool", "run", '"clitool crash"')
        self.assertEqual((rc, out), (139, b""))

    def test_a_crash_that_leaves_the_program_running(self):
        self.tool()
        rc, out, err = self.run_lxa("clitool", "crashed-helper")
        self.assertEqual((rc, out), (7, b""))
        self.assertRegex(err, rb"\Alxa: helper crashed: divide by zero[^\n]*\n\Z")

    def test_a_crash_of_a_helper_with_a_cli(self):
        """It has its creator's command name, as on 3.1, but it is not the
        creator that crashed; nor the command in a shell that runs that one."""
        self.tool()
        self.file("script", b"clitool crashed-helper cli\n")
        for args in (("clitool", "crashed-helper", "cli"), ("clitool", "crashed-helper", "command"),
                     ("C:Execute", "script"), ("clitool", "run", '"clitool crashed-helper cli"')):
            with self.subTest(args=args):
                _, out, err = self.run_lxa(*args)
                self.assertEqual(out, b"")
                self.assertRegex(err, rb"\Alxa: helper crashed: divide by zero[^\n]*\n\Z")

    def test_a_crash_of_a_command_in_the_background(self):
        self.tool()
        self.file("script", b"Run >NIL: clitool crash\nWait 2\n")
        _, _, err = self.run_lxa("C:Execute", "script")
        self.assertRegex(err, rb"\Alxa: clitool crashed: divide by zero[^\n]*\n\Z")

    def test_a_crash_of_the_program_leaves_its_tasks_running(self):
        self.tool()
        rc, out, _ = self.run_lxa("clitool", "crash-beside-helper")
        self.assertEqual((rc, out), (139, b"helper\n"))

    def test_a_crash_beside_an_interrupt_server(self):
        """The program waits for its own interrupt server, longer than lxa
        waits after a crash."""
        self.tool()
        self.fails(7, b"", "clitool", "crashed-helper-server")

    def test_a_crash_beside_a_timer(self):
        """Its request is sent again by a software interrupt, whichever task
        is the current one then."""
        self.tool()
        self.fails(7, b"", "clitool", "crashed-helper-timer")

    def test_a_crash_beside_a_cia_timer_or_an_input_handler(self):
        """Both may signal the program; once they are gone nobody does."""
        self.tool()
        for deed in ("cia", "handler"):
            with self.subTest(deed=deed):
                rc, out, err = self.run_lxa("clitool", deed, "crashed")
                self.assertEqual((rc, out), (7, b"woken\n"), err)
                self.fails(139, b"helper crashed: divide by zero", "clitool", deed, "gone")

    def test_the_interrupt_server_of_a_crashed_task(self):
        """It still runs, but nobody waits for it."""
        self.tool()
        self.fails(139, b"helper crashed: divide by zero", "clitool", "crashed-helpers-server")

    def test_a_crash_beside_a_clipboard_hook(self):
        """No clipboard is shared here, so nothing calls the hook."""
        self.tool()
        self.fails(139, b"helper crashed: divide by zero", "clitool", "crashed-helper-hook")

    def test_a_crash_beside_a_window(self):
        """The program waits for its user, who can still act; without a
        display nobody can."""
        self.tool()
        rc, out, _ = self.run_lxa("clitool", "crashed-helper-window")
        self.assertEqual((rc, out), (139, b""))
        for mode in ("--screen", "--rootless"):
            p = subprocess.Popen([LXA, mode, "clitool", "crashed-helper-window"], cwd=self.dir,
                                 env={**self.env, "SDL_VIDEODRIVER": "dummy"}, stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.addCleanup(p.communicate)
            self.addCleanup(p.kill)
            self.assertRegex(p.stderr.readline(), rb"helper crashed")
            time.sleep(2.5)
            self.assertIsNone(p.poll(), mode)
            p.send_signal(signal.SIGINT)
            self.assertEqual(p.wait(5), 7, mode)

    def test_an_alert(self):
        self.tool()
        rc, out, err = self.run_lxa("clitool", "alert", "84038007")
        self.assertEqual((rc, out), (0, b""))
        self.assertRegex(err, rb"\Alxa: [^\n]*clitool[^\n]*84038007[^\n]*\n\Z")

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

    def test_waiting_for_input(self):
        """WaitForChar() on a pipe takes its time, and other tasks run."""
        self.tool()
        for wait, late, expected in ((3, 0, b"input\nhelper\n"), (4, 2.5, b"helper\ninput\n"),
                                     (2.5, 9, b"helper\nnothing\n")):
            with self.subTest(wait=wait, late=late):
                p = subprocess.Popen([LXA, "clitool", "waitforchar", str(int(wait * 1000000))], cwd=self.dir,
                                     env=self.env, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
                with contextlib.suppress(subprocess.TimeoutExpired):
                    p.wait(late)
                self.assertEqual(p.communicate(b"x", timeout=20)[0], expected)

    def test_run_tells_the_number_of_the_new_process(self):
        """also when it is a free one below that of another"""
        rc, out, err = self.run_lxa("--deterministic", stdin=b"run wait 1\nrun wait 3\nwait 2\nrun echo >nil: x\n")
        self.assertEqual((rc, out, err), (0, b"[CLI 2]\n[CLI 3]\n[CLI 2]\n", b""))

    def test_a_shell_script_from_a_pipe(self):
        """no greeting and no prompt; the script's return code"""
        self.check((5, b"hi\none line\n", b""), stdin=b"echo hi\ntype hello.txt\nquit 5\n")

    def test_all_that_a_failing_command_in_backticks_writes(self):
        """3.1 cuts it at a length that varies; here the reason, which is at the end, is always there."""
        self.file("long.txt", b"".join(b"%4d %s\n" % (i, b"x" * 60) for i in range(100)))
        self.file("fails", b"Type long.txt\nNoSuch\n")
        self.file("lines", b"Echo `Execute fails`\nEcho two\n")
        rc, out, err = self.run_lxa("C:Execute", "lines")
        self.assertEqual(rc, 10, err)
        said = [b"%4d %s" % (i, b"x" * 60) for i in range(100)] + [b"NoSuch: Unknown command", b"NoSuch failed returncode 10"]
        self.assertEqual(out, b" ".join(said) + b"\nEcho failed returncode 10\n")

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

    # what the program and its commands say (deed "streams"), and whether that is on
    # the console instead of the program's output, when that is a file
    STREAMS = [(b"start", False)] + [
        (when + what, console) for when in (b"", b"asynchronous, ")
        for what, console in ((b"no tag", False), (b"output 0", True), (b"input 0", False), (b"both 0", True))] + [
        (b"Execute", True), (b"ready", False), (b"typed", False)]

    def test_commands_without_input_or_output(self):
        """Nothing gets lost or out of order, and stdout is what the user made it."""
        self.tool()
        said = b"".join(line + b"\n" for line, _ in self.STREAMS)
        self.check((0, said, b""), "clitool", "streams", stdin=b"typed\n")
        path = os.path.join(self.dir, "out")
        with open(path, "wb") as out:
            r = subprocess.run([LXA, "clitool", "streams"], cwd=self.dir, env=self.env, input=b"typed\n", stdout=out,
                               stderr=subprocess.PIPE, timeout=60)
        self.assertEqual((r.returncode, self.read("out"), r.stderr), (0, said, b""))

    def test_commands_without_output_of_a_redirected_program(self):
        """They write to the console, as on 3.1 (probe dos/sysstream)."""
        self.tool()
        self.file("in", b"typed\n")
        self.file("script", b"clitool >own <in streams\n")
        console = b"".join(line + b"\n" for line, there in self.STREAMS if there)
        self.check((0, b"", console), "C:Execute", "script")
        self.assertEqual(self.read("own"), b"".join(line + b"\n" for line, there in self.STREAMS if not there))

    def test_commands_without_input_or_output_at_a_terminal(self):
        self.start("clitool", "streams")
        os.write(self.fd, b"typed\n")
        self.expect(b"typed\r\ntyped\r\n")        # the echo, then the program
        self.assertEqual(self.seen, b"".join(line + b"\r\n" for line, _ in self.STREAMS) + b"typed\r\n")
        self.assertEqual(self.ended(), 0)

    def test_a_directory_above_the_start_directory(self):
        """CWD: is a volume, and a volume's root has no parent: an error, not
        a file of the same name below."""
        self.file("tmp/x", b"wrong\n")
        rc, out, _ = self.run_lxa("C:Type", "/tmp/x")
        self.assertEqual(rc, 10)
        self.assertNotIn(b"wrong", out)

    def outside(self):
        """Files next to the start directory, and what they are like."""
        out = os.path.realpath(tempfile.mkdtemp(prefix="test-cli-outside-"))
        self.addCleanup(shutil.rmtree, out)
        self.file("victim", b"mine\n", where=out)
        self.file("dir/victim", b"mine\n", where=out)

        def state():
            return {os.path.join(p, n): (os.stat(os.path.join(p, n)).st_mode, os.stat(os.path.join(p, n)).st_mtime_ns,
                                         os.listxattr(os.path.join(p, n)))
                    for p, dirs, files in os.walk(out) for n in dirs + files}
        return out, state

    def test_no_name_leads_out_of_a_drive(self):
        """`..` is a name like any other (probe dos/dotnames), `/` ends at the
        root, and a Linux path is no Amiga path: with every call that takes a
        name, with and without a current directory."""
        out, state = self.outside()
        before = state()
        self.tool()
        self.file("sub/x")
        up = "../" * 12 + out[1:]
        parents = "/" * 12 + out[1:]
        paths = [start + rest + end for end in ("/victim", "/new", "/dir")
                 for start, rest in [("", out), ("", up), ("", parents), ("sub", "/" + up), ("sub", parents)] +
                 [(v, r) for v in ("CWD:", "SYS:", "SYS:C/", "RAM:", "T:", "C:", "PROGDIR:", "Ram Disk:")
                  for r in (out, up, parents)]]
        for i in range(0, len(paths), 9):
            self.check((0, b"", b""), "clitool", "reach", *('"%s"' % p for p in paths[i:i + 9]))
        self.assertEqual(state(), before)
        self.assertEqual(sorted(os.listdir(self.dir)), ["clitool", "hello.txt", "sub"])

    def test_commands_stay_in_the_drive(self):
        out, state = self.outside()
        before = state()
        for path in (out, "SYS:" + "../" * 12 + out[1:], "RAM:" + "../" * 12 + out[1:], "../" * 12 + out[1:]):
            for args in (("C:Type", path + "/victim"), ("C:List", path), ("C:Copy", "hello.txt", path + "/new"),
                         ("C:Copy", "hello.txt", path), ("C:MakeDir", path + "/new"), ("C:Delete", path + "/victim"),
                         ("C:Rename", "hello.txt", path + "/new"), ("C:Rename", path + "/victim", "mine"),
                         ("C:Protect", path + "/victim", "r"), ("C:Filenote", path + "/victim", "mine")):
                rc, text, err = self.run_lxa(*args)
                self.assertNotIn(b"mine\n", text, args)
                self.assertEqual(state(), before, (args, rc, text, err))
        self.assertEqual(os.listdir(self.dir), ["hello.txt"])

    def test_a_link_of_the_user_leads_out(self):
        """... and only to what it names."""
        out, _ = self.outside()
        self.tool()
        os.symlink(out + "/dir", os.path.join(self.dir, "there"))
        os.symlink(out + "/victim", os.path.join(self.dir, "file"))
        self.check((0, b"mine\n", b""), "C:Type", "there/victim")
        self.check((0, b"mine\n", b""), "C:Type", "file")
        self.assertEqual(self.run_lxa("C:Copy", "hello.txt", "there/new")[0], 0)
        with open(out + "/dir/new", "rb") as f:
            self.assertEqual(f.read(), b"one line\n")
        self.check((0, b"one line\n", b""), "C:Type", "there//hello.txt")
        self.check((0, b"CWD:file\nCWD:\n", b""), "clitool", "climb", "file", "victim")
        self.check((0, b"CWD:there/new\nCWD:there\nOpen\nCWD:\n", b""), "clitool", "climb", "there/new", "victim")

    def ops(self, *lines, args=(), err=b"", **kw):
        """Operations of `clitool ops` ("r old new"), each with what must come of it."""
        self.tool()
        words = [w for line, _ in lines for w in [line.split()[0]] + ['"%s"' % n.strip('"') for n in line.split()[1:]]]
        rc, out, told = self.run_lxa(*args, "clitool", "ops", *words, **kw)
        self.assertEqual((rc, told), (0, err))
        self.assertEqual(list(zip([line for line, _ in lines], out.decode().splitlines())),
                         [(line, line[0] + " " + want) for line, want in lines])

    def outside_of(self, *names):
        """A drawer beside the start directory, for assigns."""
        top = os.path.realpath(tempfile.mkdtemp(prefix="test-cli-top-"))
        self.addCleanup(shutil.rmtree, top)
        for name in names:
            if name.endswith("/"):
                os.makedirs(os.path.join(top, name))
            else:
                self.file(name, b"mine\n", top)
        return top

    def test_the_root_of_a_drive_stays(self):
        """Whatever name leads to it (probe dos/roots), and whatever contains it."""
        top = self.outside_of("emp/", "cwd/sub/x", "cwd/own/x")
        far = self.outside_of("v/in/x", "v/x", "empty/")
        cwd = os.path.join(top, "cwd")
        with open(os.path.join(self.home, ".lxa", "config.ini"), "rb") as f:
            config = f.read()
        home = os.path.join(self.dir, "home")
        shutil.copytree(self.home, home, symlinks=True)
        with open(home + "/.lxa/config.ini", "wb") as f:
            f.write(config + b"\n[drives]\nEMP = %s\nTOP = %s\nOWN = %s\n"
                    % ((top + "/emp").encode(), top.encode(), (cwd + "/own").encode()))
        shutil.copy(TOOL, cwd)

        def tree():
            return [sorted(os.path.join(p, n) for p, dirs, files in os.walk(d) for n in dirs + files) for d in (top, far)]
        before = tree()
        roots = ("CWD:", "CWD:sub//", "CWD:/", "sub//", ":", "/", "TOP:", "TOP:cwd//", "EMP:", "SYS:", "V:", "V:/", "V:in//", "E:",
                 "U:")
        lines = []
        for name in roots:
            lines += [("r %s %s" % (name, to), None) for to in ("SYS:moved", "CWD:moved", "CWD:sub/moved", "TOP:moved",
                                                                "V:moved", "moved", "RAM:moved")]
            lines += [("d " + name, None)]
        # a drive in a drive, also under the drawer it lies in, and an assign's directory
        for name in ("TOP:cwd", "TOP:emp", "CWD:own", "own", "V:in"):
            lines += [("r %s %s" % (name, to), None) for to in ("TOP:moved", "CWD:moved", "V:moved")] + [("d " + name, None)]
        args = ("--assign", "V=" + far + "/v", "--assign", "U=" + far + "/v/in", "--assign",
                "E=" + far + "/empty")
        for i in range(0, len(lines), 12):
            part = [w for line, _ in lines[i:i + 12] for w in line.split()]
            rc, out, err = self.run_lxa(*args, "clitool", "ops", *part, cwd=cwd, HOME=home)
            self.assertEqual((rc, err), (0, b""))
            self.assertEqual(len(out.splitlines()), len(lines[i:i + 12]), out)
            for (line, _), got in zip(lines[i:i + 12], out.splitlines()):
                self.assertRegex(got, rb"\A[rd] \d+\Z", line)
        self.assertEqual(tree(), before)

    def test_the_directory_of_an_assign(self):
        """In a volume it may be renamed, as on 3.1, and the assign goes along."""
        self.file("d/x", b"x\n")
        self.ops(("r A: CWD:e", "205"), ("d A:", "216"), ("d d", "216"), ("r d e", "ok"), ("l A:", "CWD:e"),
                 ("o A:x", "x"), ("m f", "ok"), ("r e f/g", "ok"), ("o A:x", "x"), ("r f h", "ok"), ("l A:x", "CWD:h/g/x"),
                 ("m empty", "ok"), ("a B empty", "ok"), ("d empty", "202"), ("d B:", "202"), args=("--assign", "A=d"))

    def test_a_link_that_is_moved(self):
        """A relative link that stays in the drive never leads out of it later."""
        out, state = self.outside()
        up = "../" + os.path.basename(out)
        for name in ("p/bin", "deep/a/b", "in"):
            os.makedirs(os.path.join(self.dir, name))
        self.file("in/f", b"in\n")
        base = os.path.basename(self.dir)
        for name, text in (("p/bin/w", "../" + up + "/victim"),              # leads to p/../<out>: nothing there
                           ("deep/a/b/w", "../../" + up + "/victim"), ("p/bin/f", "../../in/f"),
                           ("p/bin/back", "../../../%s/in/f" % base), ("p/own", "bin/f"), ("ext", up + "/victim"),
                           ("in/far", "../" + up + "/victim"),
                           ("abs", out + "/victim")):
            os.symlink(text, os.path.join(self.dir, name))
        before = state()
        self.ops(("o p/bin/w", "205"), ("r p/bin/w w", "215"), ("r p/bin/w p/w", "215"), ("m p/b", "ok"),
                 ("r p/bin/w p/b/v", "ok"), ("h w p/b/v", "205"), ("n w", "ok"), ("d w", "ok"),
                 # with the drawer it is in, and the drawer around that
                 ("r deep/a/b b", "215"), ("r deep/a/b deep/b", "215"), ("r deep/a a", "215"), ("m deep/c", "ok"),
                 ("r deep/a/b deep/c/b", "ok"), ("r deep deep2", "ok"), ("o deep2/c/b/w", "205"),
                 # inside it may go on leading elsewhere
                 ("o p/bin/f", "in"), ("r p/bin/f p/f", "215"), ("r p/bin/f p/bin/g", "ok"), ("o p/bin/g", "in"),
                 ("r p q", "ok"), ("o q/bin/g", "in"),
                 # what led out leads to the same or stays
                 ("o ext", "mine"), ("r ext ext2", "ok"), ("o ext2", "mine"), ("o in/far", "mine"),
                 ("r in/far far", "215"), ("r in/far deep2/far", "ok"), ("o deep2/far", "mine"),
                 ("r abs in/abs", "ok"), ("o in/abs", "mine"),
                 ("h hard abs", "205"), ("h hard in/abs", "215"), ("h hard q/bin/g", "ok"), ("o hard", "in"))
        self.assertEqual(state(), before)
        self.assertFalse(os.path.islink(os.path.join(self.dir, "hard")))

    def test_a_link_through_what_was_replaced(self):
        out, state = self.outside()
        os.makedirs(self.dir + "/a/b/c")
        os.symlink("b/../../%s/victim" % os.path.basename(out), self.dir + "/a/w")      # nothing: in the drive
        os.symlink("b/../../%s/new" % os.path.basename(out), self.dir + "/a/n")
        os.symlink("c/../x", self.dir + "/a/b/fine")
        self.file("a/b/x", b"x\n")
        before = state()
        self.ops(("o a/w", "205"), ("o a/b/fine", "x"), ("r a/b was", "ok"), ("s a/b CWD:was", "ok"), ("o a/b/x", "x"),
                 ("o a/w", "205"), ("n a/w", "205"), ("n a/n", "205"), ("l a/w", "205"), ("d a/w", "ok"),
                 ("o was/fine", "x"),
                 # nor through the file with the name of a soft link
                 ("r a/n a/L.amiga.readlink", "ok"), ("s a/L CWD:none", "ok"), ("o a/L", "205"))
        self.assertEqual(state(), before)

    def test_a_link_that_was_inside_and_leads_out_now(self):
        """Its text did not change, but the program replaced a part of it that
        stands before a "..": each way out is tried for reading and writing."""
        def tree(*parts):
            """A volume V in an own directory with "f" beside it."""
            top = self.outside_of("f", "out/victim", "v/a/", "v/c/d/e/")
            self.file("v/f", b"in\n", top)
            for name, text in parts:
                os.symlink(text, os.path.join(top, "v", name))
            return top

        def contents(top):
            found = {}
            for name in ("f", "out/victim"):
                with open(os.path.join(top, name), "rb") as f:
                    found[name] = f.read()
            return found, sorted(os.listdir(top)), os.listdir(top + "/out")

        for gone in (("d V:a/deep", "ok"), ("r V:a/deep V:a/was", "ok")):
            for made in (("m V:a/deep", "ok"), ("s V:a/deep V:c", "ok"), ("r V:c/d V:a/deep", "ok")):
                for way in ("o", "n", "l"):
                    with self.subTest(gone=gone[0], made=made[0], way=way):
                        top = tree(("a/deep", "../c/d/e"), ("a/w", "deep/../../../f"))
                        before = contents(top)
                        self.ops(("o V:a/w", "in"), gone, made, (way + " V:a/w", "205"),
                                 args=("--assign", "V=%s/v" % top))
                        self.assertEqual(contents(top), before)
        for text in ("nodir/../../../out/victim", "/%s/v/a/nodir/../../../out/victim"):
            for way in ("o", "n", "l"):
                with self.subTest(text=text, way=way):
                    top = self.outside_of("out/victim", "f", "v/a/")
                    os.symlink(text.replace("/%s", top), top + "/v/a/w")
                    before = contents(top)
                    self.ops((way + " V:a/w", "205"), ("m V:a/nodir", "ok"), (way + " V:a/w", "205"),
                             args=("--assign", "V=%s/v" % top))
                    self.assertEqual(contents(top), before)

    def test_links_of_the_user_that_go_on_working(self):
        top = self.outside_of("shared/f", "shared/sub/f", "v/a/b/f", "v/in")
        os.symlink("../shared", top + "/v/dir")
        os.symlink("../f", top + "/shared/sub/up")
        for name, text in (("up", "../shared/f"), ("a/up", "../../shared/sub/f"), ("abs", top + "/shared/f"),
                           ("through", "dir/f"), ("a/in", "b/../../in"), ("a/twice", "b/../../dir/sub/up"),
                           ("a/back", "b/../../../v/in")):
            os.symlink(text, os.path.join(top, "v", name))
        # the one kind that does not: out of the drive by a ".." after a name
        os.symlink("a/../../shared/f", top + "/v/not")
        self.ops(*[("o V:" + n, "mine") for n in ("up", "a/up", "abs", "through", "dir/f", "a/in", "a/twice", "a/back",
                                                  "dir/sub/up")],
                 ("n V:up", "ok"), ("o V:abs", "new"), ("n V:dir/more", "ok"), ("o V:not", "205"), ("n V:not", "205"),
                 args=("--assign", "V=%s/v" % top))
        with open(top + "/shared/more", "rb") as f:
            self.assertEqual(f.read(), b"new\n")

    def test_a_soft_link_to_what_comes_later(self):
        out, state = self.outside()
        before = state()
        self.ops(("s L1 CWD:later/f", "ok"), ("s L2 CWD:later", "ok"), ("s L3 later/F", "ok"), ("s L4 soon:f", "ok"),
                 ("o L1", "205"), ("l L1", "205"), ("n L1", "203"), ("m L1", "203"), ("o L2/f", "205"),
                 ("m Later", "ok"), ("l L2", "CWD:Later"), ("n Later/f", "ok"), ("o L1", "new"), ("o L2/f", "new"),
                 ("o L3", "new"), ("m d", "ok"), ("r L1 d/L1", "ok"), ("o d/L1", "new"), ("a soon Later", "ok"),
                 ("o L4", "new"), ("d d/L1", "ok"), ("o later/f", "new"),
                 # never by a way out
                 ('s E1 CWD:%s/victim' % ("../" * 9 + out[1:]), "ok"), ("s E2 CWD:%s/victim" % ("/" * 9 + out[1:]), "ok"),
                 ("s E3 %s/victim" % out, "ok"), ("o E1", "205"), ("o E2", "205"), ("o E3", "205"), ("n E1", "203"),
                 ("s loop1 CWD:loop2/x", "ok"), ("s loop2 CWD:loop1/x", "ok"), ("o loop1", "205"))
        self.assertEqual(state(), before)
        self.assertEqual(sorted(n for n in os.listdir(self.dir) if n.startswith(("L1", "d"))), ["d"])
        self.assertEqual(os.listdir(self.dir + "/d"), [])

    @unittest.skipIf(os.geteuid() == 0, "root may read everything")
    def test_a_directory_that_cannot_be_listed(self):
        """... but searched: the exact name works, as for any Linux program."""
        self.file("shut/sub/f", b"in it\n")
        os.chmod(self.dir + "/shut", 0o311)
        self.addCleanup(os.chmod, self.dir + "/shut", 0o755)
        self.ops(("o shut/sub/f", "in it"), ("l shut/sub", "CWD:shut/sub"), ("o SHUT/sub/F", "in it"),
                 ("o shut/none/f", "205"), ("n shut/new", "ok"), ("o shut/new", "new"), ("o shut/..", "205"),
                 ("d shut/new", "ok"))

    def test_an_assign_in_the_root_directory(self):
        first = self.dir.split("/")[1]
        rest = self.dir[len(first) + 2:]
        home = os.path.join(self.dir, "home")
        shutil.copytree(self.home, home, symlinks=True)
        with open(home + "/.lxa/config.ini", "a") as f:
            f.write("\n[drives]\nROOT = /\n")
        self.ops(("l U:", "ROOT:" + first), ("l U:/", "ROOT:"), ("l U:/" + first, "ROOT:" + first),
                 ("l U:/" + first.upper(), "ROOT:" + first), ("l U:%s/hello.txt" % rest, "CWD:hello.txt"),
                 ("o U:/%s/%s/hello.txt" % (first, rest), "one line"), ("l U://", "205"), ("d ROOT:", "216"),
                 args=("--assign", "U=/" + first), HOME=home)

    def test_linux_paths_for_lxa_itself(self):
        """What lxa is given on its command line and in config.ini is a Linux path."""
        self.file("sub/x")
        self.file("data/file", b"data\n")
        self.tool("bin/clitool")
        sub = self.dir + "/sub"
        self.check((3, b"", b""), "../bin/clitool", "rc", "3", cwd=sub)
        self.check((0, b"data\n", b""), "--assign", "X=../data", "C:Type", "X:file", cwd=sub)
        home = os.path.join(self.dir, "home")
        shutil.copytree(self.home, home, symlinks=True)
        with open(home + "/.lxa/config.ini", "a") as f:
            f.write("\n[drives]\nY = ../data\n[assigns]\nZ = ../data\n")
        self.check((0, b"data\n", b""), "C:Type", "Y:file", cwd=sub, HOME=home)
        self.check((0, b"data\n", b""), "C:Type", "Z:file", cwd=sub, HOME=home)

    def test_the_root_directory(self):
        path = os.path.join(self.dir, "hello.txt")
        self.check((0, b"one line\n", b""), "C:Type", path[1:], cwd="/")
        self.check((0, b"one line\n", b""), "--assign", "ROOT=/", "C:Type", "ROOT:" + path[1:])
        self.tool()
        self.check((0, b"CWD:\nfound\nCWD:%s\nfound\n" % self.dir[1:].encode(), b""),
                   self.dir + "/clitool", "names", path[1:], cwd="/")

    def test_a_start_directory_that_is_gone(self):
        """No program may work in another directory instead."""
        avail = os.path.join(self.home, ".lxa", "System", "C", "Avail")
        for args in ("C:Delete Avail", "Delete Avail", ""):
            r = subprocess.run(["sh", "-c", 'mkdir gone; cd gone; rmdir ../gone; echo "delete Avail" | "$0" ' + args,
                                LXA], cwd=self.dir, env=self.env, capture_output=True, timeout=60)
            self.assertTrue(os.path.exists(avail), args)
            self.assertEqual((r.returncode, r.stdout), (125, b""), args)
            self.assertRegex(r.stderr, rb"\Alxa: [^\n]*directory[^\n]*\n\Z")

    def test_a_start_directory_that_cannot_be_searched(self):
        avail = os.path.join(self.home, ".lxa", "System", "C", "Avail")
        r = subprocess.run(["sh", "-c", 'mkdir shut; cd shut; chmod 0 .; "$0" C:Delete Avail', LXA], cwd=self.dir,
                           env=self.env, capture_output=True, timeout=60)
        os.chmod(os.path.join(self.dir, "shut"), 0o755)
        self.assertTrue(os.path.exists(avail))
        self.assertNotEqual(r.returncode, 0)

    def test_a_directory_with_a_very_long_name(self):
        avail = os.path.join(self.home, ".lxa", "System", "C", "Avail")
        parts = [c * 90 for c in "abcd"]
        self.file("/".join(parts) + "/x")
        script = b"".join(b"cd %s\n" % part.encode() for part in parts) + b"delete Avail\n"
        self.run_lxa(stdin=b"failat 30\n" + script)
        self.assertTrue(os.path.exists(avail))

    # -- the first run -----------------------------------------------------------

    def fresh_home(self):
        home = os.path.realpath(tempfile.mkdtemp(prefix="test-cli-fresh-"))
        self.addCleanup(shutil.rmtree, home)
        return home

    def together(self, home, count=8):
        """the same small job, several times at once"""
        jobs = [subprocess.Popen([LXA, "Type", "hello.txt"], cwd=self.dir, env={**self.env, "HOME": home},
                                 stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                for _ in range(count)]
        done = [job.communicate(timeout=60) for job in jobs]
        self.assertEqual([(job.returncode, out) for job, (out, _) in zip(jobs, done)], [(0, b"one line\n")] * count,
                         done)
        return b"".join(err for _, err in done)

    def test_first_runs_at_the_same_time(self):
        for _ in range(4):
            home = self.fresh_home()
            err = self.together(home)
            self.assertRegex(err, rb"\Alxa: first run: created %s/\.lxa [^\n]*\n\Z" % home.encode())
            self.assertEqual(os.listdir(home), [".lxa"])
            with open(home + "/.lxa/config.ini") as f:
                self.assertIn("SYS = %s/.lxa/System\n" % home, f.read())

    @unittest.skipUnless(sys.platform == "linux", "only Linux has the names that address_slot() takes")
    def test_programs_at_the_same_time_have_their_own_addresses(self):
        """Temporary names are made from the address of the task or the stack:
        three of its last four digits.  Aztec's cc took the assembler source
        of another cc in the same directory (make -j)."""
        self.tool()
        jobs = [subprocess.Popen([LXA, "clitool", "id"], cwd=self.dir, env=self.env, stdin=subprocess.PIPE,
                                 stdout=subprocess.PIPE) for _ in range(16)]
        ids = [job.stdout.readline().split() for job in jobs]       # all of them run now
        for job in jobs:
            job.communicate(timeout=60)
        for n in (0, 1):
            self.assertEqual(len({int(i[n]) % 1000 for i in ids}), 16, ids)
            self.assertEqual(len({int(i[n]) // 10 % 1000 for i in ids}), 16, ids)
        runs = [self.run_lxa("--deterministic", "clitool", "id") for _ in range(2)]
        self.assertEqual(runs[0], runs[1])
        # nor does it matter which process IDs Linux gives them: two with the
        # same digits, and the first and second of lxa's numbers
        first, second = self.id_of_process(0), self.id_of_process(0)
        for n in (0, 1):
            self.assertNotEqual(first[n] % 1000, second[n] % 1000)
            self.assertNotEqual(first[n] // 10 % 1000, second[n] // 10 % 1000)

    def id_of_process(self, rest):
        """of an lxa with a process ID that leaves this rest; it stays until the test ends"""
        for _ in range(50):
            pid = 0
            while (pid + 1) % 125 != rest:
                pid = os.fork()
                if not pid:
                    os._exit(0)
                os.waitpid(pid, 0)
            job = subprocess.Popen([LXA, "clitool", "id"], cwd=self.dir, env=self.env, stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE)
            self.addCleanup(job.communicate)
            if job.pid % 125 == rest:
                return [int(n) for n in job.stdout.readline().split()]
        self.skipTest("other programs took the process ID each time")

    def test_an_update_at_the_same_time(self):
        home = self.fresh_home()
        self.together(home, 1)
        commands = home + "/.lxa/System/C/"
        self.file("Mine", b"the user's own", commands)
        for name in os.listdir(commands):       # what an older lxa left there
            if name != "Mine":
                st = os.stat(commands + name)
                with open(commands + name, "ab") as f:
                    f.write(b"old")
                os.utime(commands + name, ns=(st.st_atime_ns, st.st_mtime_ns))
        self.assertEqual(self.together(home), b"")
        with open(commands + "Mine", "rb") as f:
            self.assertEqual(f.read(), b"the user's own")
        self.assertEqual(sorted(os.listdir(home + "/.lxa")), ["System", "config.ini", "lxa.log"])

    def rootless(self, home, *args):
        """whether a program with a screen runs rootless, and what lxa says"""
        rc, _, err = self.run_lxa("--deterministic", *args, SCREEN, HOME=home, SDL_VIDEODRIVER="dummy")
        self.assertEqual(rc, 0, err)
        with open(home + "/.lxa/lxa.log", "rb") as f:
            return b"Rootless mode enabled" in f.read(), err

    def test_the_default_that_an_older_lxa_wrote(self):
        """It was no choice of the user: it goes once, and lxa says so."""
        home = self.fresh_home()
        self.together(home, 1)
        path = home + "/.lxa/config.ini"
        with open(path, "rb") as f:
            new = f.read()
        self.assertEqual(self.rootless(home), (False, b""))
        head = new[:new.index(b"[display]\n")]
        user = b"workbench = 640x256x4\n# mine\n[audio]\nenabled = false\n"
        self.file("config.ini", head + b"[display]\n" + OLD_DEFAULT + user, home + "/.lxa")
        os.rename(path, home + "/mine.ini")         # kept elsewhere
        os.symlink("../mine.ini", path)
        os.chmod(home + "/mine.ini", 0o600)
        err = self.together(home)
        self.assertRegex(err, rb"\Alxa: [^\n]*/config\.ini[^\n]*--rootless[^\n]*\n\Z")
        self.assertTrue(os.path.islink(path))
        self.assertEqual(os.stat(path).st_mode & 0o777, 0o600)
        with open(path, "rb") as f:
            self.assertEqual(f.read(), new + user)
        self.assertEqual(self.rootless(home), (False, b""))
        self.assertEqual(self.rootless(home, "--rootless"), (True, b""))

    def test_the_old_default_without_stderr(self):
        """The file that is open for the change gets a free descriptor, 2 for
        one: what lxa says must not land in it."""
        home = self.fresh_home()
        self.together(home, 1)
        path = home + "/.lxa/config.ini"
        with open(path, "rb") as f:
            new = f.read()
        user = b"[assigns]\n" + b"".join(b"A%d = /tmp\n" % n for n in range(100))
        for closed in ("<&- 2>&-", "2>&-", "<&-"):
            self.file("config.ini", new + OLD_DEFAULT + user, home + "/.lxa")
            subprocess.run(["sh", "-c", '"$0" Type hello.txt %s >/dev/null' % closed, LXA], cwd=self.dir,
                           env={**self.env, "HOME": home}, stderr=subprocess.DEVNULL, timeout=60)
            with open(path, "rb") as f:
                self.assertEqual(f.read(), new + new[-len(OLD_DEFAULT):] + user, closed)

    def test_a_display_setting_of_the_user(self):
        """is never changed, wherever it stands, and counts."""
        home = self.fresh_home()
        self.together(home, 1)
        path = home + "/.lxa/config.ini"
        with open(path, "rb") as f:
            new = f.read()
        comment, line = OLD_DEFAULT.splitlines(True)
        for text, rootless in ((b"rootless_mode = true\n", True), (comment + b"rootless_mode = false\n", False),
                               (comment + b"rootless_mode = 1\n", True), (comment + b"\n" + line, True),
                               (b"# " + comment + line, True), (comment + line[:-1] + b"  # yes\n", False)):
            self.file("config.ini", new + text, home + "/.lxa")
            self.assertEqual(self.rootless(home), (rootless, b""), text)
            with open(path, "rb") as f:
                self.assertEqual(f.read(), new + text)
        if os.geteuid():        # lxa's own line, but it cannot be written: it counts, too
            self.file("config.ini", new + OLD_DEFAULT, home + "/.lxa")
            os.chmod(path, 0o444)
            self.assertEqual(self.rootless(home), (True, b""))

    def test_what_the_user_changed_is_kept(self):
        home = self.fresh_home()
        self.together(home, 1)
        for n, text in enumerate((b"changed", b"changed again")):
            self.file("Avail", text, home + "/.lxa/System/C")
            err = self.together(home)
            self.assertRegex(err, rb"\Alxa: [^\n]*C/Avail[^\n]*\n\Z")
            with open(home + "/.lxa/replaced/System/C/Avail" + ("" if n == 0 else ".1"), "rb") as f:
                self.assertEqual(f.read(), text)
            self.assertEqual(self.together(home, 1), b"")

    def installed(self):
        """a data directory as `make install` lays it out"""
        data, system = os.path.join(self.dir, "data"), os.path.join(BUILD, "target", "sys")
        shutil.copytree(os.path.join(ROOT, "share", "lxa", "System", "S"), data + "/System/S")
        for name in ("C", "System", "Libs", "Devs", "Tools"):
            os.symlink(os.path.join(system, name), os.path.join(data, "System", name))
        return data

    def test_the_commands_of_a_new_shell(self):
        """S:Shell-Startup is there in every home, and the user's own stays,
        whatever its age, its size and the case of its name."""
        with open(os.path.join(ROOT, "share", "lxa", "System", "S", "Shell-Startup"), "rb") as f:
            ours = f.read()
        for data in (os.path.join(BUILD, "target", "sys"), self.installed()):
            home = self.fresh_home()
            scripts = home + "/.lxa/System/S/"

            def look(expected):
                self.assertEqual(self.run_lxa("C:Type", "S:Shell-Startup", HOME=home, LXA_DATA_DIR=data)[:2],
                                 (0, expected))
            with self.subTest(data=data):
                look(ours)                                      # a fresh home
                os.unlink(scripts + "Shell-Startup")
                look(ours)                                      # one that an older lxa made
                for name in ("Shell-Startup", "shell-startup"):
                    os.unlink(scripts + "Shell-Startup")
                    self.file(name, b"; my own\n", scripts)
                    os.utime(scripts + name, (0, 0))
                    look(b"; my own\n")
                    self.assertEqual(sorted(os.listdir(scripts)), sorted([name, "Startup-Sequence"]))
                    self.assertFalse(os.path.exists(home + "/.lxa/replaced"))
                    os.rename(scripts + name, scripts + "Shell-Startup")

    def test_the_tools_are_in_every_home(self):
        for data in (os.path.join(BUILD, "target", "sys"), self.installed()):
            with self.subTest(data=data):
                home = self.fresh_home()
                code, out = self.run_lxa("C:List", "SYS:Tools LFORMAT %N", HOME=home, LXA_DATA_DIR=data)[:2]
                self.assertEqual((code, out), (0, b"SaveLook\n"))

    def test_an_update_on_a_full_disk(self):
        """Nothing is replaced, so nothing is kept; the next start does it."""
        home = self.fresh_home()
        self.together(home, 1)
        commands = home + "/.lxa/System/C/"
        old = b"changed" * 1000
        self.file("Avail", old, commands)

        def limit():
            signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
            resource.setrlimit(resource.RLIMIT_FSIZE, (1000, 1000))
        for _ in range(2):
            r = subprocess.run([LXA, "Type", "hello.txt"], cwd=self.dir, preexec_fn=limit, capture_output=True,
                               env={**self.env, "HOME": home, "LXA_LOG": "/dev/null"}, stdin=subprocess.DEVNULL)
            self.assertEqual((r.returncode, r.stdout), (0, b"one line\n"))
            self.assertNotIn(b"updated", r.stderr)
            with open(commands + "Avail", "rb") as f:
                self.assertEqual(f.read(), old)
            self.assertFalse(os.path.exists(home + "/.lxa/replaced/System/C/Avail"))
        self.assertEqual([name for name in os.listdir(commands) if name.startswith(".")], [])
        self.assertRegex(self.together(home, 1), rb"\Alxa: updated a system file [^\n]*C/Avail\n\Z")
        self.assertEqual(os.listdir(home + "/.lxa/replaced/System/C"), ["Avail"])

    def test_a_signal_while_another_lxa_updates(self):
        for sig in (signal.SIGTERM, signal.SIGINT):
            fd = os.open(self.home + "/.lxa", os.O_RDONLY)
            try:
                fcntl.flock(fd, fcntl.LOCK_EX)
                p = subprocess.Popen([LXA, "Type", "hello.txt"], cwd=self.dir, env=self.env,
                                     stdin=subprocess.DEVNULL, stdout=subprocess.PIPE)
                self.addCleanup(p.communicate)
                self.addCleanup(p.kill)
                with self.assertRaises(subprocess.TimeoutExpired):
                    p.wait(0.5)
                p.send_signal(sig)
                self.assertEqual(p.wait(5), 128 + sig)
            finally:
                os.close(fd)

    @unittest.skipIf(os.geteuid() == 0, "root may write everywhere")
    def test_a_home_that_cannot_be_written(self):
        home = self.fresh_home()
        os.chmod(home, 0o555)
        self.addCleanup(os.chmod, home, 0o755)
        self.fails(125, b"%s/.lxa: Permission denied" % home.encode(), "C:Type", "hello.txt", HOME=home)

    def test_the_stack(self):
        """--stack is what the STACK command of a shell sets."""
        self.tool()
        self.check((0, b"32768 yes\n", b""), "clitool", "stack", "32768")
        self.check((0, b"200000 yes\n", b""), "--stack", "200000", "clitool", "stack", "200000")
        self.check((0, b"200000 yes\n", b""), "--stack=200000", "clitool", "stack", "200000")
        for bad in ("", "0", "-5", "64k", "1000", "99999999999999999999"):
            self.fails(125, b"--stack", "--stack", bad, "clitool", "stack", "1")
        self.fails(125, b"--stack", "--stack")

    def test_the_command_stack(self):
        """The file does what the shell's own Stack does, which is compared with
        3.1's in tests/shell_parity (paths, badargs)."""
        self.check((0, b"Current stack size is 32768 bytes\n", b""), "C:Stack")
        for command in (b"Stack", b"C:Stack"):
            with self.subTest(command=command):
                self.file("script", b"""FailAt 21
Stack 8000
CMD
CMD 100
Echo "$RC"
CMD x
Echo "$RC $Result2"
CMD 40000
Stack
""".replace(b"CMD", command))
                self.check((0, b"Current stack size is 8000 bytes\nRequested size too small\n10\nbad number\n10 115\n"
                            b"Current stack size is 40000 bytes\n", b""), "C:Execute", "script")

    def test_the_assigns_of_the_startup_sequence(self):
        """3.1 makes these at boot, so no program is asked to insert them."""
        for name in ("LOCALE:", "KEYMAPS:", "PRINTERS:", "HELP:"):
            self.assertIn(b"object not found", self.run_lxa("C:Type", name + "nosuch")[1], name)

    def own_config(self, **drives):
        """own.ini: the configuration with these drives, too"""
        with open(self.home + "/.lxa/config.ini", "rb") as f:
            config = f.read()
        lines = "".join("\n%s = %s" % d for d in drives.items())
        self.file("own.ini", config.replace(b"[drives]", b"[drives]" + lines.encode()))
        return "-c", "own.ini"

    def test_a_drive_without_its_directory(self):
        """T: and LIBS: are lxa's own then, and one line for each says so."""
        self.tool()
        top = self.outside_of("file")
        self.file("script", b".key name\nEcho \"<name>\"\n")
        for gone in (top + "/gone", top + "/file"):
            config = self.own_config(T=gone, libs=gone)
            told = b"".join(b"lxa: %s: is lxa's own, the drive's directory is not there: %s\n" % (n, gone.encode())
                            for n in (b"LIBS", b"T"))
            with self.subTest(gone=gone):
                self.ops(("n T:x", "ok"), ("m T:d", "ok"), ("o T:x", "new"), ("d T:d", "ok"), ("d T:x", "ok"),
                         ("l LIBS:asl.library", "System:Libs/asl.library"), args=config, err=told)
                self.check((0, b"works\n", told), *config, "C:Execute", "script", "works")
            self.assertEqual(os.listdir(top), ["file"])         # nothing was made

    def test_a_drive_with_its_directory(self):
        top = self.outside_of("t/", "libs/own.library")
        config = self.own_config(T=top + "/t", LIBS=top + "/libs")
        self.check((0, b"mine\n", b""), *config, "C:Type", "LIBS:own.library")
        self.check((0, b"", b""), *config, "C:Copy", "hello.txt", "T:new", "QUIET")
        self.assertEqual(os.listdir(top + "/t"), ["new"])

    DEVICES = ("clipboard.device", "narrator.device", "parallel.device", "printer.device", "serial.device")

    def test_the_devices_get_into_an_older_home(self):
        """lxa had them in its ROM, so DEVS: was without them."""
        self.tool()
        for data in (os.path.join(BUILD, "target", "sys"), self.installed()):
            home = self.fresh_home()
            env = {"HOME": home, "LXA_DATA_DIR": data}
            self.run_lxa("Type", "hello.txt", **env)
            devs = home + "/.lxa/System/Devs/"
            for name in self.DEVICES:
                os.unlink(devs + name)
            self.file("mine.device", b"the user's own", devs)
            for name in self.DEVICES:
                with self.subTest(data=data, device=name):
                    self.assertEqual(self.run_lxa("clitool", "device", name, "20", **env), (0, b"", b""))
            self.assertLessEqual({*self.DEVICES, "mine.device"}, set(os.listdir(devs)))

    def test_a_devs_drawer_without_lxas_devices(self):
        """One line says so, and nobody is asked for a disk."""
        self.tool()
        config = self.own_config(DEVS=self.outside_of("devs/") + "/devs")
        for name in self.DEVICES:
            rc, out, err = self.run_lxa(*config, "clitool", "device", name, "5")
            self.assertEqual((rc, out), (5, b""))
            told = re.fullmatch(rb"lxa: DEVS: has no %s; the one that comes with lxa is in ([^\n]*)\n" % name.encode(), err)
            self.assertTrue(told, err)
            self.assertTrue(os.path.isfile(os.path.join(told[1].decode(), name)))
        self.check((5, b"", b""), *config, "clitool", "device", "nosuch.device", "5")
        self.check((20, b"", b"lxa: CWD:clitool could not open nosuch.device\n"),
                   *config, "clitool", "device", "nosuch.device", "20")
        self.check((0, b"", b""), *config, "clitool", "device", "timer.device", "5")

    def foreign(self, name, drawer):
        """a device that is not lxa's"""
        with open(FOREIGN, "rb") as f:
            data = f.read()
        blank = b"NAME-OF-THE-DEVICE-------------"
        self.assertEqual(data.count(blank), 1)
        return self.file(name, data.replace(blank, name.encode().ljust(len(blank), b"\0")), drawer)

    def test_the_devices_a_program_brings(self):
        """The drawer devs of a program comes behind DEVS:, which has lxa's; many
        disks carry Commodore's, which want an Amiga's hardware."""
        self.tool("app/clitool")
        for name in self.DEVICES:
            self.foreign(name, self.dir + "/app/devs")
            with self.subTest(device=name):
                self.check((0, b"", b""), "app/clitool", "device", name, "5")
                self.check((0, b"", b""), "app/clitool", "device", "DEVS:" + name, "5")
        # one that lxa does not have; its task waits for ever, and lxa ends
        self.foreign("own.device", self.dir + "/app/devs")
        self.check((5, b"", b""), "app/clitool", "device", "own.device", "5")

    def test_devices_of_others_in_devs(self):
        """What DEVS: has is loaded, and lxa says so, once."""
        self.tool()
        devs = self.outside_of("devs/") + "/devs"
        config = self.own_config(DEVS=devs)
        for name in (*self.DEVICES, "other.device"):
            path = self.foreign(name, devs)
            means = {"clipboard.device": "the clipboard is not shared with Linux", "other.device": None}.get(
                name, "it is made for an Amiga's hardware, which lxa does not have")
            with self.subTest(device=name):
                told = "lxa: %s is not lxa's own but %s: %s\n" % (name, path, means) if means else ""
                self.check((5, b"", told.encode()), *config, "clitool", "device", name, "5")
                self.file("script", b"clitool device %s 5\nclitool device DEVS:%s 5\n" % ((name.encode(),) * 2))
                self.check((5, b"", told.encode()), *config, "C:Execute", "script")
        # lxa's own, whoever has put it there
        for name in self.DEVICES:
            shutil.copy(os.path.join(BUILD, "target", "sys", "Devs", name), devs)
            self.check((0, b"", b""), *config, "clitool", "device", name, "5")

    def test_the_libraries_a_program_brings(self):
        """lxa's own come before those in a program's drawer libs, which many a
        bootable disk had; any other library is the program's to choose."""
        self.tool("app/clitool")
        libs = self.dir + "/app/libs"
        own = os.path.join(BUILD, "target", "sys", "Libs")
        names = [os.path.relpath(os.path.join(d, name), own) for d, _, files in os.walk(own) for name in files]
        self.assertIn("gadgets/colorwheel.gadget", names)
        for name in names:
            self.file(name, b"no library", libs)
            with self.subTest(library=name):
                self.check((0, b"", b""), "--rtg", "app/clitool", "library", name, "5")
                self.check((0, b"", b""), "--rtg", "app/clitool", "library", "LIBS:" + name, "5")
        # in the drawer it may be spelled in another way
        os.rename(libs + "/asl.library", libs + "/Asl.Library")
        self.check((0, b"", b""), "app/clitool", "library", "asl.library", "5")
        # LIBS: has this one, too, but it is not lxa's own
        name = "foreign.library"
        top = self.outside_of("libs/" + name)
        self.foreign_library(libs)
        self.check((0, b"", b""), *self.own_config(LIBS=top + "/libs"), "app/clitool", "library", name, "5")

    def test_a_task_that_waits_for_ever(self):
        """It does not keep lxa running once the program has ended."""
        self.tool()
        self.check((7, b"", b""), "clitool", "waiting-task")

    def test_what_a_program_leaves_running(self):
        """It goes on after the program, whatever it waits for."""
        self.tool()
        for deed in ("cia", "handler"):
            with self.subTest(deed=deed):
                self.file("script", b"Run >NIL: clitool %s >CWD:out\n" % deed.encode())
                self.check((0, b"", b""), "C:Execute", "script")
                self.assertEqual(self.read("out"), b"woken\n")
        for deed in ("wait", "hotkey"):         # for Ctrl-C, for a key
            with self.subTest(deed=deed):
                self.file("script", b"Run >NIL: clitool %s >CWD:out\n" % deed.encode())
                p = subprocess.Popen([LXA, "C:Execute", "script"], cwd=self.dir, env=self.env, stdin=subprocess.DEVNULL,
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                self.addCleanup(p.communicate)
                self.addCleanup(p.kill)
                with self.assertRaises(subprocess.TimeoutExpired):
                    p.wait(3)
                self.assertEqual(self.read("out"), b"ready\n")
                p.send_signal(signal.SIGINT)    # nobody is there to break any more
                self.assertEqual(p.wait(5), 130)

    def test_a_console_window_that_waits_for_the_user(self):
        """CON:.../WAIT: the program has ended, its window has not, and one
        Ctrl-C ends lxa."""
        self.tool()
        for mode in ("--screen", "--rootless"):
            p = subprocess.Popen([LXA, mode, "clitool", "window-stays"], cwd=self.dir,
                                 env={**self.env, "SDL_VIDEODRIVER": "dummy"}, stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.addCleanup(p.communicate)
            self.addCleanup(p.kill)
            self.assertEqual(p.stdout.readline(), b"ready\n", mode)
            time.sleep(2.5)
            self.assertIsNone(p.poll(), mode)
            p.send_signal(signal.SIGINT)
            self.assertEqual(p.wait(5), 130, mode)

    def test_a_console_window_that_the_program_closes_itself(self):
        """CON:.../WAIT: the user cannot end the input any more, so nothing
        waits for that, and lxa ends with the program."""
        self.tool()
        for mode in ("--screen", "--rootless"):
            p = subprocess.Popen([LXA, mode, "clitool", "window-closed"], cwd=self.dir,
                                 env={**self.env, "SDL_VIDEODRIVER": "dummy"}, stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.addCleanup(p.communicate)
            self.addCleanup(p.kill)
            self.assertEqual(p.stdout.readline(), b"ready\n", mode)
            self.assertEqual(p.wait(10), 3, mode)

    def test_a_libs_drawer_without_lxas_libraries(self):
        """Without diskfont.library no font comes from the disk: that is told,
        and where the library is, whatever the program makes of it."""
        self.tool()
        top = self.outside_of("libs/")
        config = self.own_config(LIBS=top + "/libs")
        for name in (b"diskfont.library", b"asl.library"):
            rc, out, err = self.run_lxa(*config, "clitool", "library", name.decode(), "0")
            self.assertEqual((rc, out), (0, b""))
            told = re.fullmatch(rb"lxa: LIBS: has no %s; the one that comes with lxa is in ([^\n]*)\n" % name, err)
            self.assertTrue(told, err)
            self.assertTrue(os.path.isfile(os.path.join(told[1].decode(), name.decode())))
        # the graphics board's: only with --rtg is there something to copy
        for name in (b"Picasso96API.library", b"cybergraphics.library"):
            self.check((0, b"", b"lxa: %s needs a graphics board: use --rtg\n" % name),
                       *config, "clitool", "library", name.decode(), "0")
            rc, out, err = self.run_lxa(*config, "--rtg", "clitool", "library", name.decode(), "0")
            self.assertRegex(err, rb"^lxa: LIBS: has no %s; the one that comes with lxa is in [^\n]*\n$" % name)
        shutil.copy(os.path.join(told[1].decode(), "diskfont.library"), top + "/libs")
        self.check((0, b"", b""), *config, "clitool", "library", "diskfont.library", "0")

    AMINET = {b"req.library": b"util/libs/ReqLib28", b"reqtools.library": b"util/libs/ReqToolsUsr",
              b"powerpacker.library": b"util/libs/pplib16", b"bgui.library": b"dev/gui/bgui",
              b"arp.library": b"text/edit/vim53rt"}

    def not_there(self, name, who, *places):
        """the line about a well-known library"""
        return (b"lxa: %s is not there. If %s needs it, put it into %s; it is on https://aminet.net/package/%s\n"
                % (name, who, b" or, for all programs, into ".join(places), self.AMINET[name]))

    def places(self):
        """an application and the two places for its libraries"""
        self.tool("app/clitool")
        return self.dir.encode() + b"/app/libs", self.home.encode() + b"/.lxa/System/Libs"

    def test_a_library_that_is_not_there(self):
        """A well-known one: a line with the places and where to get it, once,
        whatever the program makes of it.  Others: when the program gives up."""
        places = self.places()
        for name in self.AMINET:
            for rc in (0, 20):
                with self.subTest(library=name, rc=rc):
                    self.check((rc, b"", self.not_there(name, b"CWD:app/clitool", *places)),
                               "app/clitool", "libraries", str(rc), name.decode(), name.decode())
        two = b"%s or, for all programs, into %s" % places
        for rc in (0, 5, 9):
            self.check((rc, b"", b""), "app/clitool", "libraries", str(rc), "own.library")
        for rc in (10, 20):
            self.check((rc, b"", b"lxa: CWD:app/clitool could not open own.library (it goes into %s)\n" % two),
                       "app/clitool", "libraries", str(rc), "own.library", "Own.library")
        self.check((10, b"", self.not_there(b"req.library", b"CWD:app/clitool", *places) +
                    b"lxa: CWD:app/clitool could not open own.library, 100%%s.library (they go into %s)\n" % two),
                   "app/clitool", "libraries", "10", "own.library", "req.library", "100%s.library")
        rc, out, err = self.run_lxa("app/clitool", "libraries", "0", "own.library", "crash:")
        self.assertEqual((rc, out), (139, b""))
        self.assertEqual(err.splitlines()[-1], b"lxa: CWD:app/clitool could not open own.library (it goes into %s)" % two)
        # what a script or a shell runs does not get the drawer beside it
        self.tool()
        self.file("script", b"clitool libraries 0 freq.library req.library LIBS:req.library\n"
                            b"app/clitool libraries 0 bgui.library\n")
        self.check((0, b"", self.not_there(b"req.library", b"clitool", places[1])
                    + self.not_there(b"bgui.library", b"app/clitool", places[1])), "C:Execute", "script")
        self.file("script", b"clitool libraries 20 own.library\n")
        rc, _, err = self.run_lxa("C:Execute", "script")
        self.assertEqual((rc, err), (20, b"lxa: clitool could not open own.library (it goes into %s)\n" % places[1]))
        # LIBS: is where the configuration has it, the drawer spelled as it is
        top = self.outside_of("libs/")
        os.makedirs(self.dir + "/app/Libs")
        self.check((0, b"", self.not_there(b"req.library", b"CWD:app/clitool", self.dir.encode() + b"/app/Libs",
                                           top.encode() + b"/libs")),
                   *self.own_config(LIBS=top + "/libs"), "app/clitool", "libraries", "0", "req.library")

    def test_a_library_that_a_helper_with_a_cli_wants(self):
        """It is the helper that wants it, whatever its command name; the
        drawer beside the program serves all its processes."""
        two = b"%s or, for all programs, into %s" % self.places()
        for how in ("cli", "command"):
            self.check((10, b"", b"lxa: helper could not open own.library (it goes into %s)\n" % two),
                       "app/clitool", "library-helper", how)
        self.check((10, b"", b"lxa: ? could not open own.library (it goes into %s)\n" % two),
                   "app/clitool", "library-helper", "wild")
        with open(self.foreign_library(self.dir), "rb") as f:
            self.file("own.library", f.read().replace(b"foreign.library", b"own.library\0\0\0\0"), self.dir + "/app/libs")
        self.check((10, b"", b""), "app/clitool", "library-helper", "cli")

    def test_a_library_that_a_helper_of_a_command_in_the_shell_wants(self):
        """At the prompt the first program is the Shell: neither its drawer nor
        the command's is in LIBS:."""
        one = self.places()[1]
        for how, who in ("", b"SYS:System/Shell"), ("cli", b"helper"):
            with self.subTest(how=how):
                rc, _, err = self.run_lxa(stdin=b"app/clitool library-helper " + how.encode() + b"\nfailat 1\nendcli 20\n")
                self.assertEqual(err, b"lxa: %s could not open own.library (it goes into %s)\n" % (who, one), rc)

    def test_names_that_are_nowhere(self):
        """A program's wild pointer for a name does not end lxa."""
        self.tool()
        for deed in "olcdrpntsLD":
            with self.subTest(deed=deed):
                self.assertEqual(self.run_lxa("clitool", "wild-names", deed)[:2], (7, b""))

    def test_a_missing_library_is_told_after_a_second(self):
        """not before: the program may find it elsewhere, nor at the end only"""
        places = self.places()
        told = self.not_there(b"req.library", b"CWD:app/clitool", *places)
        for wait, output in ((40, b"done\n" + told), (75, told + b"done\n")):
            r = subprocess.run([LXA, "--deterministic", "app/clitool", "libraries", "0", "req.library",
                                "wait:%d" % wait, "say:done"], cwd=self.dir, env=self.env, stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
            self.assertEqual((r.returncode, r.stdout), (0, output), wait)

    def test_a_library_that_is_found_later(self):
        """in another place (ADPro's adpro.library), or spelled in another way"""
        self.tool("app/clitool")
        self.foreign_library(self.dir + "/app/plug")
        for first in ("foreign.library", "LIBS:Foreign.library", "PROGDIR:foreign.library"):
            self.check((20, b"", b""), "app/clitool", "libraries", "20", first, "PROGDIR:plug/foreign.library")
        path = self.foreign_library(self.dir + "/app/plug")
        with open(path, "rb") as f:
            data = f.read()
        self.file("req.library", data.replace(b"foreign.library", b"req.library\0\0\0\0"), self.dir + "/app/plug")
        self.check((20, b"", b""), "app/clitool", "libraries", "20", "req.library", "PROGDIR:plug/req.library", "wait:75")

    def test_a_library_that_the_program_wants_elsewhere(self):
        """A name with a path: that is the place, or the file that is no good."""
        libs = self.places()[1]
        top = self.dir.encode()
        for name, place in ((b"PROGDIR:own.library", top + b"/app"), (b"PROGDIR:plug/deep/own.library", top + b"/app/plug/deep"),
                            (b"plug/own.library", top + b"/plug"), (b"CWD:own.library", top)):
            self.check((10, b"", b"lxa: CWD:app/clitool could not open %s (it goes into %s)\n" % (name, place)),
                       "app/clitool", "libraries", "10", name.decode())
        self.check((0, b"", self.not_there(b"req.library", b"CWD:app/clitool", top + b"/app/plug")),
                   "app/clitool", "libraries", "0", "PROGDIR:plug/req.library")
        self.check((10, b"", b"lxa: CWD:app/clitool could not open own.library (it goes into %s/app/libs or, for all "
                             b"programs, into %s), plug/two.library (it goes into %s/plug)\n" % (top, libs, top)),
                   "app/clitool", "libraries", "10", "PROGDIR:own.library", "LIBS:own.library", "plug/two.library")
        for name, where in ((b"PROGDIR:plug/foreign.library", "app/plug"), (b"plug/foreign.library", "plug"),
                            (b"foreign.library", ".")):
            path = os.path.normpath(self.foreign_library(os.path.join(self.dir, where))).encode()
            self.check((10, b"", b"lxa: CWD:app/clitool could not open %s (%s is too old for it, or damaged)\n" % (name, path)),
                       "app/clitool", "libraries", "10", name.decode() + "=99")

    def test_what_else_could_not_be_opened(self):
        """is told when the program returns 20 or more"""
        self.tool("app/clitool")
        names = ("gadgets/own.gadget", "own.module", "intuition.library=99", "PROGDIR:asl.library=99", "%s%n")
        for rc in (0, 10):
            self.check((rc, b"", b""), "app/clitool", "libraries", str(rc), *names)
        self.check((20, b"", b"lxa: CWD:app/clitool could not open gadgets/own.gadget, own.module, intuition.library, "
                             b"PROGDIR:asl.library, %s%n\n"), "app/clitool", "libraries", "20", *names)
        # both kinds, and a name that is no text for a terminal
        self.check((20, b"", b"lxa: CWD:app/clitool could not open PROGDIR:be\\x07ll.library (it goes into %s/app)\n"
                             b"lxa: CWD:app/clitool could not open own.device\n" % self.dir.encode()),
                   "app/clitool", "libraries", "20", "own.device", "PROGDIR:be\x07ll.library")

    def foreign_library(self, drawer):
        """foreign.library, which is not lxa's, in `drawer`"""
        with open(os.path.join(BUILD, "target", "sys", "Libs", "version.library"), "rb") as f:
            return self.file("foreign.library", f.read().replace(b"version.library", b"foreign.library"), drawer)

    def test_a_library_in_the_places_for_it(self):
        self.tool("app/clitool")
        self.foreign_library(self.dir + "/app/libs")
        self.check((0, b"", b""), "app/clitool", "library", "foreign.library", "5")
        top = self.outside_of("libs/")
        self.foreign_library(top + "/libs")
        self.tool()
        config = self.own_config(LIBS=top + "/libs")
        self.check((0, b"", b""), *config, "clitool", "library", "foreign.library", "5")
        self.file("script", b"clitool library foreign.library 5\n")
        self.check((0, b"", b""), *config, "C:Execute", "script")
        # a LIBS of the configuration counts for a program with a drawer of its own, too
        self.tool("other/clitool")
        os.makedirs(self.dir + "/other/libs")
        self.check((0, b"", b""), *config, "other/clitool", "library", "foreign.library", "5")

    def test_a_library_that_cannot_be_used(self):
        self.tool("app/clitool")
        for name, version in (("own.library", ""), ("foreign.library", "=99")):
            path = (self.foreign_library(self.dir + "/app/libs") if version else
                    self.file("app/libs/own.library", b"no library")).encode()
            self.check((5, b"", b""), "app/clitool", "libraries", "5", name + version)
            self.check((10, b"", b"lxa: CWD:app/clitool could not open %s (%s is too old for it, or damaged)\n"
                        % (name.encode(), path)), "app/clitool", "libraries", "10", name + version)
        path = self.file("app/libs/req.library", b"no library").encode()
        self.check((0, b"", b"lxa: %s is too old for CWD:app/clitool, or damaged\n" % path),
                   "app/clitool", "libraries", "0", "req.library")

    def test_a_directory_added_to_a_drive(self):
        """comes after the drive, as after an assign"""
        self.tool()
        top = self.outside_of("drive/", "more/", "later/")
        for name in ("drive/both", "drive/first", "more/both", "more/second", "later/third"):
            self.file(name, name.split("/")[0].encode() + b"\n", top)
        for name in ("LIBS", "Mine"):
            with self.subTest(name):
                config = self.own_config(**{name: top + "/drive"})
                add = ("--assign-add", "%s=%s/more" % (name.lower(), top), "--assign-add", "%s=%s/later" % (name, top))
                self.ops(*[("o %s:%s" % (name, f), text) for f, text in
                           (("both", "drive"), ("first", "drive"), ("second", "more"), ("third", "later"))],
                         ("n %s:new" % name, "ok"), args=config + add)
                self.assertTrue(os.path.exists(top + "/drive/new"))
                os.unlink(top + "/drive/new")
        config = self.own_config(Mine=top + "/gone")
        self.ops(("o Mine:second", "more"), ("n Mine:new", "ok"), args=config + ("--assign-add", "Mine=%s/more" % top))

    def test_a_drive_of_the_configuration_comes_before_such_an_assign(self):
        names = ("LOCALE", "HELP", "KEYMAPS", "PRINTERS")
        top = self.outside_of(*[n + "/f" for n in names])
        self.own_config(**{n.lower() if n == "HELP" else n: "%s/%s" % (top, n) for n in names})
        for n in names:
            self.check((0, b"mine\n", b""), "-c", "own.ini", "C:Type", n + ":f")
            self.assertEqual(self.run_lxa("-c", "own.ini", "C:Copy", "hello.txt", n + ":new")[0], 0)
            self.assertEqual(sorted(os.listdir(os.path.join(top, n))), ["f", "new"])

    def test_the_ram_disk(self):
        """Every Amiga has one; it is there without a drive of that name in
        the configuration, and gone afterwards."""
        temp = os.path.join(self.dir, "temp")
        os.mkdir(temp)
        self.tool()
        for name in ("RAM:", "Ram Disk:"):
            self.assertIn(b"object not found", self.run_lxa("C:Type", name + "nosuch", TMPDIR=temp)[1], name)
        self.assertEqual(os.listdir(temp), [])
        # what a program left there goes, too, but nothing that a link leads to
        outside = self.file("precious/file", b"mine\n")
        os.chmod(self.file("clean.script", b"""FailAt 21
MakeDir RAM:Drawer
MakeDir RAM:Drawer/Locked
Copy hello.txt RAM:Drawer/Locked/hello
MakeLink RAM:Drawer/Link CWD:precious SOFT
MakeLink RAM:FileLink CWD:precious/file SOFT
List RAM: ALL
Protect RAM:Drawer/Locked
"""), 0o644)
        rc, out, err = self.run_lxa("C:Execute", "clean.script", TMPDIR=temp)
        self.assertEqual((rc, err), (0, b""), out)
        for name in (b"Locked", b"hello", b"Link", b"FileLink"):
            self.assertIn(name, out)
        self.assertEqual(os.listdir(temp), [])
        with open(outside, "rb") as f:
            self.assertEqual(f.read(), b"mine\n")
        mine = os.path.join(self.dir, "mine")
        self.file("hello.txt", b"mine\n", mine)
        with open(self.home + "/.lxa/config.ini", "rb") as f:
            config = f.read()
        self.file("ram.ini", config.replace(b"[drives]", b"[drives]\nRAM = " + mine.encode()))
        self.check((0, b"mine\n", b""), "-c", "ram.ini", "C:Type", "RAM:hello.txt")
        self.assertEqual(self.run_lxa("-c", "ram.ini", "C:Copy", "hello.txt", "RAM:new")[0], 0)
        self.assertEqual(sorted(os.listdir(mine)), ["hello.txt", "new"])        # the user's own stays

    def test_lxas_own_t(self):
        """T: of a system directory without that drawer goes with all that is
        in it; FONTS: with a font that somebody saved there does not."""
        temp = os.path.join(self.dir, "temp")
        os.mkdir(temp)
        system = os.path.join(self.dir, "System")
        shutil.copytree(self.home + "/.lxa/System", system, ignore=shutil.ignore_patterns("T", "Fonts"))
        self.file("own.ini", re.sub(rb"(?m)^SYS *=.*$", b"SYS = " + system.encode(), self.config()))
        self.file("script", b"MakeDir T:Drawer\nCopy hello.txt T:Drawer/left\nCopy hello.txt FONTS:saved\n"
                            b"Type T:Drawer/left\n")
        rc, out, err = self.run_lxa("-c", "own.ini", "C:Execute", "script", TMPDIR=temp)
        self.assertEqual((rc, err), (0, b""), out)
        self.assertIn(b"one line\n", out)
        self.assertFalse(os.path.exists(system + "/T"))
        self.assertEqual([names for _, *names in os.walk(temp)][1:], [[["Fonts"], []], [[], ["saved"]]])

    @unittest.skipUnless(shutil.which("unshare") and subprocess.run(
        ["unshare", "-Urm", "true"], capture_output=True).returncode == 0, "no user namespaces here")
    def test_what_is_mounted_in_ram_stays(self):
        """A bind mount from the same file system has the same device number."""
        temp = os.path.join(self.dir, "temp")
        os.mkdir(temp)
        self.file("precious/file", b"mine\n")
        self.file("precious/drawer/file", b"mine\n")
        r = subprocess.run(["unshare", "-Urm", sys.executable, "-c", """
import glob, os, subprocess, sys, time
lxa = subprocess.Popen(sys.argv[1:], stdin=subprocess.PIPE)
lxa.stdin.write(b"MakeDir RAM:mounted\\nMakeDir RAM:beside\\n")
lxa.stdin.flush()
for i in range(600):
    ram = glob.glob("temp/lxa-sys-*/RAM/beside")
    if ram:
        break
    time.sleep(0.05)
target = os.path.dirname(ram[0]) + "/mounted"
subprocess.run(["mount", "--bind", "precious", target], check=True)
assert os.stat(target).st_dev == os.stat("temp").st_dev
lxa.communicate(timeout=30)
assert not os.path.exists(ram[0])
"""] + [LXA], cwd=self.dir, env={**self.env, "TMPDIR": temp}, capture_output=True, timeout=90)
        self.assertEqual((r.returncode, r.stderr), (0, b""))
        self.assertEqual(self.read("precious/file") + self.read("precious/drawer/file"), b"mine\nmine\n")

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

    def test_data_with_the_name_of_a_command(self):
        self.file("TYPE", b"no program")
        self.check((0, b"one line\n", b""), "Type", "hello.txt")
        self.file("notes", b"no program")
        self.fails(126, b"notes: not an Amiga program", "notes")
        self.fails(126, b"TYPE: not an Amiga program", "./TYPE", "hello.txt")

    def test_a_colon_in_a_linux_path(self):
        self.tool("co:lon/clitool")
        for name in ("./co:lon/clitool", "co:lon/clitool", self.dir + "/co:lon/clitool"):
            self.check((3, b"", b""), name, "rc", "3")
        self.check((0, b"one line\n", b""), "SYS:C/Type", "hello.txt")

    # -- no display ----------------------------------------------------------------

    def test_a_program_that_wants_a_window_without_a_display(self):
        rc, out, err = self.run_lxa("--deterministic", SCREEN)
        self.assertRegex(err, rb"\Alxa: [^\n]*display[^\n]*\n\Z")
        self.assertIn(b"display: opened", self.log())   # what the next test looks for

    def log(self):
        with open(self.home + "/.lxa/lxa.log", "rb") as f:
            return f.read()

    def test_no_window_no_display(self):
        """Without any option: a program that opens no window or screen has no
        host window and needs no display."""
        self.file("script", b"Type hello.txt\nRun >NIL: Echo later\nWait 1\n")
        for display in ({}, {"DISPLAY": ":nosuch", "WAYLAND_DISPLAY": "nosuch"}, {"SDL_VIDEODRIVER": "dummy"}):
            for args, stdin in ((("C:Type", "hello.txt"), b""), (("Execute", "script"), b""),
                                ((), b"Type hello.txt\n")):
                rc, out, err = self.run_lxa(*args, stdin=stdin, **display)
                self.assertEqual((rc, err), (0, b""), (args, display))
                self.assertIn(b"one line\n", out)
                self.assertNotIn(b"display: opened", self.log(), (args, display))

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

    def test_a_signal_while_lxa_starts(self):
        """None gets lost, whenever it comes."""
        self.tool()
        for sig in (signal.SIGTERM, signal.SIGINT):
            for ms in range(0, 80, 2):
                p = subprocess.Popen([LXA, "clitool", "deaf"], cwd=self.dir, env=self.env, stdin=subprocess.DEVNULL,
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                time.sleep(ms / 1000)
                ready = select.select([p.stdout], [], [], 0)[0]
                p.send_signal(sig)
                try:
                    if sig == signal.SIGINT:        # ready: a break only
                        with contextlib.suppress(subprocess.TimeoutExpired):
                            p.wait(0.3)
                        ready = ready or select.select([p.stdout], [], [], 0)[0]
                        if ready and p.poll() is None:
                            p.send_signal(sig)
                    self.assertIn(p.wait(3), (-sig, 128 + sig), "%s after %d ms" % (sig.name, ms))
                finally:
                    p.kill()
                    p.communicate()

    def test_the_same_signal_twice(self):
        """timeout(1) sends it to the process and to its group: the end is
        orderly all the same."""
        profile = os.path.join(self.dir, "profile.json")
        for ms in (0, 1, 2, 3, 4):
            self.start("--profile", profile, "clitool", "wait")
            os.kill(self.pid, signal.SIGTERM)
            time.sleep(ms / 1000)
            os.kill(self.pid, signal.SIGTERM)
            self.assertEqual(self.ended(), 143)
            self.assertTrue(os.path.exists(profile), ms)
            os.unlink(profile)

    def test_the_shell_at_a_terminal(self):
        self.tool()
        pid, self.fd = pty.fork()
        if pid == 0:
            os.chdir(self.dir)
            os.execve(LXA, [LXA], self.env)
        self.addCleanup(os.close, self.fd)
        self.pid, self.seen = pid, b""
        self.expect(b"1> ")
        os.write(self.fd, b"echo again\n")
        self.expect(b"\r\nagain\r\n1> ")
        self.assertEqual(self.seen.count(b"1> "), 2, self.seen)     # one prompt for each command
        self.seen = b""
        os.write(self.fd, b"clitool wait\n")
        self.expect(b"ready\r\n")
        self.seen = b""
        os.write(self.fd, b"\x03")
        self.expect(b"1> ")
        self.seen = b""
        os.write(self.fd, b"type hello.txt\n")      # not broken by what is over
        self.expect(b"one line\r\n")
        self.expect(b"1> ")
        self.seen = b""
        os.write(self.fd, b"run echo later\n")     # goes on while the shell waits for a line
        self.expect(b"1> ")
        if self.seen.count(b"later") < 2:           # the line typed, and what it says
            self.seen = b""
            self.expect(b"later\r\n")
        os.write(self.fd, b"\x04")                  # Ctrl-D: the end of the input
        self.assertEqual(self.ended(), 0)
        self.assertNotIn(b"display: opened", self.log())

    def debug(self, *args, **env):
        """a program that stands at its first instruction"""
        pid, self.fd = pty.fork()
        if pid == 0:
            os.chdir(self.dir)
            os.execve(LXA, [LXA, "-b", "_start", *(args or ("C:Type", "hello.txt"))], {**self.env, **env})
        self.addCleanup(os.close, self.fd)
        self.pid, self.seen = pid, b""
        self.expect(b">> ")

    def test_the_debugger_at_a_terminal(self):
        self.debug()
        for typed, answer in ((b"\n", b"\r\n"),
                              (b"xz\x7fy\n", b"*** unknown command error *** (xy)"),
                              (b"b 0x1000\n", b"added breakpoint at 0x00001000"),
                              (b"x" * 6000 + b"\n", b"*** (xxx"),      # more than a terminal takes
                              (b"b 0x1000\n", b"removed breakpoint at 0x00001000"),
                              (b"xy\x03", b"^C"),                     # the text is gone
                              (b"h\n", b"this help screen"),
                              (b"zz\x04\x04", b"(zz)")):               # Ctrl-D behind a text ends only that
            self.seen = b""
            os.write(self.fd, typed)
            self.expect(answer)
            self.expect(b">> ")
        self.seen = b""
        os.write(self.fd, b"c\n")
        self.expect(b"***Break\r\n")                # the Ctrl-C was for the program, too
        self.ended()

    def test_a_break_from_the_debugger_is_there_at_once(self):
        """The program does not have to run up to the next frame for it: a short
        one would be over by then."""
        self.tool()
        for clock in (), ("--deterministic",):      # there no frame begins while the debugger waits
            self.debug(*clock, "clitool", "broken")
            self.seen = b""
            os.write(self.fd, b"\x03")
            self.expect(b"\n>> ")
            os.write(self.fd, b"c\n")
            self.expect(b"broken: ")
            self.expect(b"\r\n")
            self.assertEqual(self.ended(), 1, self.seen)

    def test_ctrl_c_while_the_terminal_forgets_the_text(self):
        library = os.path.join(self.dir, "torn_terminal.so")
        source = os.path.join(os.path.dirname(os.path.abspath(__file__)), "torn_terminal.c")
        subprocess.run(["cc", "-shared", "-fPIC", "-o", library, source], check=True)
        self.debug(LD_PRELOAD=library)
        self.seen = b""
        os.write(self.fd, b"xy\x03")
        self.expect(b"\n>> ")
        self.seen = b""
        os.write(self.fd, b"zz\n")
        self.expect(b"(zz)")
        os.kill(self.pid, signal.SIGTERM)
        self.assertEqual(self.ended(), 143)

    def test_the_debugger_goes_on(self):
        for last in b"c\n", b"\x04":                # Ctrl-D: the end of the input
            self.debug()
            self.seen = b""
            os.write(self.fd, b"s\n")               # one instruction
            self.expect(b">> ")
            os.write(self.fd, last)
            self.expect(b"one line\r\n")
            self.assertEqual(self.ended(), 0)

    def test_a_signal_ends_the_debugger(self):
        """One is enough, as everywhere else in lxa."""
        for sig in signal.SIGTERM, signal.SIGHUP:
            self.debug()
            os.kill(self.pid, sig)
            self.assertEqual(self.ended(), 128 + sig)

    def test_ctrl_c_in_the_debugger(self):
        self.debug()
        for _ in range(3):                          # each takes back a line, nothing else
            self.seen = b""
            os.write(self.fd, b"xy\x03")
            self.expect(b"\n>> ")
            time.sleep(1.2)
            os.write(self.fd, b"zz\n")
            self.expect(b"(zz)")
            before, self.seen = self.seen.split(b"(zz)")
            self.assertEqual(before.count(b">> "), 1)
            self.expect(b">> ")
        self.seen = b""
        os.write(self.fd, b"c\n")
        self.expect(b"***Break\r\n")
        self.ended()
        self.debug()
        self.seen = b""
        os.write(self.fd, b"\x03")
        self.expect(b"\n>> ")
        os.write(self.fd, b"\x03")                  # two within a second end lxa
        self.assertEqual(self.ended(), 128 + signal.SIGINT)

if __name__ == "__main__":
    unittest.main()
