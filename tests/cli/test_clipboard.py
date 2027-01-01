"""The clipboard Amiga programs share with the host (Phase 261): the real
lxa on a private X server, tests/cli/cliptool.c as the Amiga program, xclip as
the program on the host.  Never on the user's display: what is there is the
user's own."""

import ctypes
import os
import re
import select
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import unittest

import guard
import hostenv
import wlreader

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.abspath(os.environ.get("LXA_BUILD", os.path.join(ROOT, "build")))
LXA = os.path.join(BUILD, "host", "bin", "lxa")
TOOL = os.path.join(BUILD, "target", "samples", "Samples", "Tests", "Cli", "cliptool")

CMD_UPDATE, CBD_POST = 4, 9         # chm_ChangeCmd
OBSOLETE = 1                        # CBERR_OBSOLETEID


def chunk(name, data):
    return name + struct.pack(">I", len(data)) + data + b"\0" * (len(data) & 1)


def ftxt(*chunks):
    """a clip; bytes are text"""
    return chunk(b"FORM", b"FTXT" + b"".join(c if isinstance(c, bytearray) else chunk(b"CHRS", c) for c in chunks))


PICTURE = chunk(b"FORM", b"ILBM" + chunk(b"BMHD", b"no text") + chunk(b"CHRS", b"none either"))


class Base(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # a shell starts its background jobs with SIGINT ignored; lxa keeps to that
        cls.addClassCleanup(signal.signal, signal.SIGINT, signal.signal(signal.SIGINT, signal.default_int_handler))
        cls.home = tempfile.mkdtemp(prefix="test-clip-home-")
        cls.addClassCleanup(shutil.rmtree, cls.home)
        guard.watch(cls.home)
        cls.env = hostenv.private(cls.home, LXA_AUDIO="0", LXA_WORKBENCH="640x256x4", SDL_VIDEODRIVER="x11")
        subprocess.run([LXA, "C:Version"], env=cls.env, cwd=cls.home, stdin=subprocess.DEVNULL, capture_output=True,
                       timeout=60)

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="test-clip-")
        self.addCleanup(shutil.rmtree, self.dir)
        guard.watch(self.dir)
        shutil.copy(TOOL, self.dir)
        self.start_display()
        self.jobs = []

    def ends(self, process, end=None):
        """At the end of the test the process gets a signal and has 20 s to end.
        One that does not is described on stderr and killed; the test does not
        fail for that."""
        guard.watch(process.pid)

        def cleanup():
            if process.poll() is None:
                (end or process.kill)()
            self.wait_for(process)
            for f in (process.stdin, process.stdout, process.stderr):
                if f:
                    f.close()
        self.addCleanup(cleanup)

    def wait_for(self, process, seconds=20):
        """None, or what the process was doing instead of ending; then it is killed"""
        try:
            process.wait(seconds)
        except subprocess.TimeoutExpired:
            text = "%s: %s did not end within %d s:\n%s" % (self.id(), process.args[0], seconds, guard.describe(process.pid))
            print(text, file=sys.stderr, flush=True)
            guard.kill(process.pid)
            process.wait(20)
            return text

    def start_display(self):
        """an X server nobody else uses"""
        out, inp = os.pipe()
        server = subprocess.Popen(["Xvfb", "-displayfd", str(inp), "-noreset", "-nolisten", "tcp", "-screen", "0", "800x600x24"],
                                  env=self.env, pass_fds=[inp], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                  stderr=subprocess.DEVNULL)
        self.ends(server, server.terminate)
        os.close(inp)
        with os.fdopen(out) as f:
            display = ":" + f.readline().strip()
        self.assertRegex(display, r"\A:\d+\Z")
        self.assertNotEqual(display, os.environ.get("DISPLAY", "").split(".")[0])
        self.display = display
        self.shown = {"DISPLAY": display}

    # -- the host --------------------------------------------------------------

    def xclip(self, *args, **kw):
        return subprocess.Popen(["xclip", "-display", self.display, "-selection", "clipboard", *args], env=self.env,
                                **kw)

    def owner(self):
        """the window of the program that has the clipboard, 0 without one.  Only the X
        server is asked, never the program, which may be a stopped one."""
        x11 = ctypes.CDLL("libX11.so.6")
        for name, result, args in (("XOpenDisplay", ctypes.c_void_p, [ctypes.c_char_p]),
                                   ("XInternAtom", ctypes.c_ulong, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]),
                                   ("XGetSelectionOwner", ctypes.c_ulong, [ctypes.c_void_p, ctypes.c_ulong]),
                                   ("XCloseDisplay", ctypes.c_int, [ctypes.c_void_p])):
            getattr(x11, name).restype = result
            getattr(x11, name).argtypes = args
        display = x11.XOpenDisplay(self.display.encode())
        self.assertTrue(display, self.display)
        try:
            return x11.XGetSelectionOwner(display, x11.XInternAtom(display, b"CLIPBOARD", 0))
        finally:
            x11.XCloseDisplay(display)

    def copy(self, text, *options):
        """on the host.  When this returns, the new program has the clipboard, and the X
        server has told lxa, which sees it when a program asks for the clip; a hook is
        called when lxa gets to it"""
        before = self.owner()
        p = self.xclip("-quiet", "-i", *options, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.ends(p)
        p.stdin.write(text.encode() if isinstance(text, str) else text)
        p.stdin.close()
        end = time.monotonic() + 30
        while self.owner() in (0, before):
            self.assertIsNone(p.poll(), "xclip has ended")
            self.assertLess(time.monotonic(), end)
            time.sleep(0.005)
        return p

    def paste_bytes(self, *options):
        p = self.xclip("-o", *options, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        return p.communicate(timeout=10)[0]

    def paste(self):
        return self.paste_bytes().decode()

    def gtk_owner(self):
        """a function that hands commands to gtk_owner.py"""
        script = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gtk_owner.py")
        p = subprocess.Popen([sys.executable, script], env={**self.env, "DISPLAY": self.display, "GDK_BACKEND": "x11"},
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, bufsize=0)
        self.ends(p)

        def command(line):
            p.stdin.write(line.encode() + b"\n")
            if p.stdout.readline() != b"ok\n":
                self.skipTest("needs GTK 3 for Python")
        return command

    # -- the Amiga program ---------------------------------------------------------

    def start(self, *options, **env):
        self.lxa = subprocess.Popen([LXA, *options, "cliptool"], cwd=self.dir, bufsize=0,
                                    env={**self.env, **self.shown, **env}, stdin=subprocess.PIPE,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.ends(self.lxa)

    def ask(self, *command):
        line = " ".join(c.hex() if isinstance(c, bytes) else str(c) for c in command)
        self.lxa.stdin.write(line.encode() + b"\n")
        answer = b""
        while not answer.endswith(b"\n"):
            self.assertTrue(select.select([self.lxa.stdout], [], [], 20)[0], "no answer to " + line[:80])
            data = os.read(self.lxa.stdout.fileno(), 65536)
            if not data:
                self.fail("lxa has ended: %s" % self.last_words())
            answer += data
        return answer.decode().rstrip("\n").lower()

    def output(self):
        """the rest of it, when lxa has ended"""
        try:
            return self.lxa.communicate(timeout=10)
        except subprocess.TimeoutExpired:
            self.fail("lxa does not end:\n" + guard.describe(self.lxa.pid))

    def last_words(self):
        """exit code (-n: signal n) and messages, if the test has them, of an lxa that should not have ended"""
        err = self.output()[1]
        return "exit code %d, %s" % (self.lxa.returncode, (err or b"").decode(errors="replace"))

    def end(self):
        out, err = self.output()
        self.assertEqual((self.lxa.returncode, out), (0, b""), err)
        return err

    def put(self, clip, unit=0):
        self.assertRegex(self.ask("write", unit, clip), r"\A\d+ 0\Z")
        i, error = self.ask("update", unit).split()
        self.assertEqual(error, "0")
        return int(i)

    def get(self, unit=0):
        """a complete read: the clip's ID and data"""
        i, error, *data = self.ask("read", unit, 2000).split(" ")
        self.assertEqual(error, "0")
        if data[0]:
            self.assertEqual(self.ask("on", unit, 10), "-1 0 ")
        return int(i), bytes.fromhex(data[0])

    def ids(self, unit=0):
        read, write = self.ask("ids", unit).split()
        self.assertEqual(read, write)
        return int(read)

    def called(self, calls, seconds=10):
        """The change hook is called so, "command:clip ..."; waits for it."""
        got = []

        def ask():
            got.extend(self.ask("called").split())
            return " ".join(got)
        self.until(calls, ask, seconds)

    def never_called(self):
        """Nobody calls the hook, though there was time to."""
        time.sleep(0.3)
        self.assertEqual(self.ask("called"), "")

    def asked_in_vain(self, clip):
        """lxa knows of the host's new clip and has asked its owner, which does not
        answer: that question takes 0.5 s."""
        end = time.monotonic() + 10
        while True:
            asked = time.monotonic()
            self.assertEqual(self.ids(), clip)
            if time.monotonic() - asked >= 0.45:
                return
            self.assertLess(asked, end, "lxa does not hear of the clip")
            time.sleep(0.05)

    def goes_on(self, clip):
        """The owner of the host's clip does not answer: lxa waits 0.5 s for it, but
        only once.  A busy machine only adds to the time an answer takes, so four quick
        answers in a row are proof: an lxa that waits again and again, if only at every
        fourth question, never gives them."""
        self.asked_in_vain(clip)
        quick = 0
        for _ in range(60):
            asked = time.monotonic()
            self.assertEqual(self.ids(), clip)
            quick = quick + 1 if time.monotonic() - asked < 0.45 else 0
            if quick == 4:
                return
        self.fail("lxa waits for the owner again and again")

    late_first = False                  # see XwaylandTest

    def late_answer(self):
        """A program answers whose clip has been replaced meanwhile."""
        self.start()
        host = self.copy("late")
        host.send_signal(signal.SIGSTOP)
        self.asked_in_vain(1)
        self.copy("newer")
        host.send_signal(signal.SIGCONT)
        clips = []                              # each that lxa gets

        def newest():
            clip = self.get()
            if clip[1] and clip not in clips[-1:]:
                clips.append(clip)
            return clip[1]
        self.until(ftxt(b"newer"), newest)
        for _ in range(5):
            time.sleep(0.1)
            newest()
        if self.late_first and len(clips) > 1:
            self.assertEqual(clips, [(2, ftxt(b"late")), (3, ftxt(b"newer"))])
        else:
            self.assertEqual(clips, [(2, ftxt(b"newer"))])
        self.assertEqual(self.paste(), "newer")

    def until(self, value, ask, seconds=30):
        end = time.monotonic() + seconds
        while (got := ask()) != value and time.monotonic() < end:
            time.sleep(0.1)
        self.assertEqual(got, value)


@unittest.skipUnless(os.path.exists(LXA) and os.path.exists(TOOL), "lxa is not built")
@unittest.skipUnless(shutil.which("Xvfb") and shutil.which("xclip"), "needs Xvfb and xclip")
class ClipboardTest(Base):
    # -- both ways -------------------------------------------------------------------

    def test_from_the_amiga(self):
        self.copy("old")
        self.start()
        clip = ftxt(b"Gr\xfc\xdfe,\n", bytearray(chunk(b"FONS", b"topaz")), b"zwei Zeilen")
        self.ask("write", 0, clip)
        self.assertEqual(self.paste(), "old")
        self.ask("update", 0)
        self.assertEqual(self.paste(), "Gr\u00fc\u00dfe,\nzwei Zeilen")
        self.put(ftxt(b"next"))
        self.assertEqual(self.paste(), "next")
        self.assertEqual(self.end(), b"")

    def test_from_the_host(self):
        self.copy("there before lxa")
        self.start()
        self.assertEqual(self.get(), (2, ftxt(b"there before lxa")))
        self.copy("\u201eGr\u00fc\u00dfe\u201c \u2013 5 \u20ac\r\nzwei\r\n")
        self.assertEqual(self.ids(), 3)
        self.assertEqual(self.get(), (3, ftxt(b"\"Gr\xfc\xdfe\" - 5 EUR\nzwei\n")))
        self.assertEqual(self.get(), (3, ftxt(b"\"Gr\xfc\xdfe\" - 5 EUR\nzwei\n")))
        self.assertEqual(self.ids(), 3)
        self.copy(b"bad \xff\xc3 bytes")
        self.assertEqual(self.get(), (4, ftxt(b"bad ?? bytes")))
        self.assertEqual(self.end(), b"")

    def test_the_newest_wins(self):
        self.start()
        self.copy("host 1")
        self.assertEqual(self.put(ftxt(b"amiga 1")), 2)
        self.assertEqual(self.paste(), "amiga 1")
        self.assertEqual(self.get(), (2, ftxt(b"amiga 1")))
        self.copy("host 2")
        self.assertEqual(self.get(), (3, ftxt(b"host 2")))

    def test_an_amiga_clip_does_not_come_back(self):
        self.start()
        clip = ftxt(bytearray(chunk(b"FONS", b"topaz")), b"te", b"xt")
        i = self.put(clip)
        time.sleep(0.3)
        self.assertEqual(self.get(), (i, clip))
        self.copy(self.paste())             # as a clipboard manager does
        self.assertEqual(self.get(), (i, clip))

    def test_a_picture_stays_on_the_amiga(self):
        self.start()
        self.copy("text")
        self.assertEqual(self.get(), (2, ftxt(b"text")))
        self.assertEqual(self.put(PICTURE), 3)
        self.assertEqual(self.paste(), "text")
        self.assertEqual(self.get(), (3, PICTURE))
        self.copy("text")                   # again, and newer than the picture
        self.assertEqual(self.get(), (4, ftxt(b"text")))
        self.put(ftxt(b"amiga"))
        self.put(PICTURE)
        self.copy("amiga")                  # also right after the copy on the Amiga
        self.assertEqual(self.get(), (7, ftxt(b"amiga")))
        self.put(ftxt(b"amiga"))
        self.put(PICTURE)                   # at once: the echo of the text comes later
        time.sleep(0.3)
        self.assertEqual(self.get(), (9, PICTURE))

    def test_the_host_copies_at_the_same_time(self):
        """Its clip is not taken for lxa's own."""
        host = self.gtk_owner()
        self.start()
        for i in range(5):
            host("flood 0.5 meanwhile")
            time.sleep(0.2)
            self.put(ftxt(b"amiga"))
            host("copy after %d" % i)           # when the flood is over
            time.sleep(0.2)
            self.assertEqual(self.get()[1], ftxt(b"after %d" % i))

    def test_other_units_are_private(self):
        self.start()
        self.copy("host")
        self.assertEqual(self.ids(1), 1)
        self.put(ftxt(b"unit 1"), 1)
        self.assertEqual(self.paste(), "host")
        self.assertEqual(self.get(1), (2, ftxt(b"unit 1")))
        self.assertEqual(self.get(0), (2, ftxt(b"host")))

    def test_a_clip_when_memory_runs_out(self):
        """Nobody has clipboard.device open, and an allocation fails: it goes, but
        not with a clip in it, nor while its own process looks at the host."""
        self.start()
        self.assertEqual(self.ask("flush"), "1")
        self.put(ftxt(b"amiga"))
        self.put(ftxt(b"unit 1"), 1)
        for _ in range(2):
            self.assertEqual(self.ask("flush"), "0")
            self.assertEqual(self.get(), (1, ftxt(b"amiga")))
            self.assertEqual(self.get(1), (1, ftxt(b"unit 1")))
        self.assertEqual(self.paste(), "amiga")
        self.copy("host")
        self.assertEqual(self.ask("flush"), "0")
        self.assertEqual(self.get(), (2, ftxt(b"host")))
        self.assertEqual(self.ask("flush"), "0")
        self.assertEqual(self.get(), (1, ftxt(b"host")))
        self.assertEqual(self.end(), b"")

    def test_a_hook_when_memory_runs_out(self):
        self.start()
        self.ask("hook", 0, 1)
        self.assertEqual(self.ask("flush"), "0")        # the process that looks for clips runs in it
        self.copy("one")
        self.never_called()                             # as on 3.1 (probe clipboard/expunge)
        self.ask("hook", 0, 1)
        self.called("%d:2" % CMD_UPDATE)
        self.copy("two")
        self.called("%d:3" % CMD_UPDATE)
        self.ask("hook", 0, 0)
        self.assertEqual(self.end(), b"")

    # -- the rules of the device ---------------------------------------------------------

    def test_change_hooks(self):
        self.start()
        self.assertEqual(self.ask("hook", 0, 1), "ok")
        self.copy("one")
        self.called("%d:2" % CMD_UPDATE)
        self.copy("two")
        self.called("%d:3" % CMD_UPDATE)
        self.assertEqual(self.get(), (3, ftxt(b"two")))
        self.put(ftxt(b"amiga"))
        self.called("%d:4" % CMD_UPDATE)
        self.ask("hook", 0, 0)
        self.copy("three")
        self.never_called()
        self.assertEqual(self.ids(), 5)
        self.ask("hook", 0, 1)
        self.copy("four")
        self.called("%d:6" % CMD_UPDATE)
        self.assertEqual(self.end(), b"")

    def test_a_read_in_progress(self):
        self.start()
        clip = ftxt(b"the first text")
        self.put(clip)
        self.ask("hook", 0, 1)
        self.assertEqual(self.ask("read", 0, 24), "2 0 " + clip[:24].hex())
        self.copy("the second text")
        self.assertEqual(self.ids(), 2)
        self.assertEqual(self.ask("on", 0, 100), "2 0 " + clip[24:].hex())
        self.assertEqual(self.ask("on", 0, 100), "-1 0 ")
        self.called("%d:3" % CMD_UPDATE)
        self.assertEqual(self.get(), (3, ftxt(b"the second text")))

    def test_a_write_in_progress(self):
        self.start()
        clip = ftxt(b"from the Amiga")
        self.assertEqual(self.ask("write", 0, clip[:16]), "2 0")
        self.copy("from the host")
        self.ask("ids", 0)
        self.assertEqual(self.ask("more", 0, clip[16:]), "2 0")
        self.assertEqual(self.ask("update", 0), "2 0")
        self.assertEqual(self.paste(), "from the Amiga")
        self.assertEqual(self.get(), (2, clip))

    def test_a_post(self):
        """The data is asked for at once, and a later clip still wins."""
        self.start()
        self.copy("host")
        self.assertEqual(self.ask("post", 0), "2 0")
        self.assertEqual(self.ask("asked"), "2")
        self.assertEqual(self.paste(), "host")
        self.assertEqual(self.ids(), 2)
        self.assertEqual(self.ask("more", 0, ftxt(b"posted")), "2 0")
        self.assertEqual(self.ask("update", 0), "2 0")
        self.assertEqual(self.paste(), "posted")
        self.assertEqual(self.get(), (2, ftxt(b"posted")))

        self.assertEqual(self.ask("post", 0), "3 0")
        self.copy("newer")
        self.assertEqual(self.ids(), 4)
        self.assertEqual(self.ask("asked"), "3")
        self.assertEqual(self.ask("more", 0, ftxt(b"too late")), "3 %d" % OBSOLETE)
        self.assertEqual(self.get(), (4, ftxt(b"newer")))
        self.assertEqual(self.paste(), "newer")

    def test_a_post_that_is_abandoned(self):
        """Somebody wants to read it, the data never comes, the reader gives
        up: the host's next clip takes its place, not before."""
        self.start()
        self.assertEqual(self.ask("post", 0), "2 0")
        self.assertEqual(self.ask("read", 0, 100), "held")
        self.copy("host")
        self.assertEqual(self.ask("done", 0), "held")
        self.ask("abort", 0)
        self.assertEqual(self.get(), (3, ftxt(b"host")))
        self.assertEqual(self.ask("asked"), "2")

    def test_posts_nobody_has_looked_at(self):
        self.start()
        self.assertEqual(self.ask("post", 0), "2 0")
        self.assertEqual(self.ask("post", 0), "3 0")
        self.assertEqual(self.ask("asked"), "3")
        self.assertEqual(self.ask("asked"), "none")
        self.put(ftxt(b"another"))
        self.assertEqual(self.paste(), "another")

    # -- size, time, trouble -----------------------------------------------------------------

    def test_large_clips(self):
        self.start()
        before = int(self.ask("memory"))
        text = b"0123456789abcde\n" * 60000
        self.copy(text)
        clip = ftxt(text)
        self.assertEqual(self.ask("size", 0), "%d %d" % (len(clip), sum(clip)))
        self.assertGreater(int(self.ask("memory")), before - 3 * len(clip) // 2)
        self.copy(b"SECRET! " * (4 << 20))          # 32 MB
        started = time.monotonic()
        self.assertEqual(self.ids(), 2)             # stays as it was
        self.assertLess(time.monotonic() - started, 2)
        self.assertEqual(self.ask("size", 0), "%d %d" % (len(clip), sum(clip)))
        self.assertEqual(len(self.paste()), 32 << 20)       # still the host's
        self.copy("small")
        self.assertEqual(self.get(), (3, ftxt(b"small")))
        self.assertRegex(self.end(), rb"\Alxa: [^\n]*too large[^\n]*\n\Z")

    # -- a program on the host that does not answer ------------------------------------------

    def test_a_host_program_that_does_not_answer(self):
        """It keeps its clip, and the Amiga gets it when it answers again."""
        self.start()
        self.put(ftxt(b"amiga"))
        host = self.copy("host")
        host.send_signal(signal.SIGSTOP)
        self.goes_on(2)
        self.assertEqual(self.get(), (2, ftxt(b"amiga")))
        host.send_signal(signal.SIGCONT)
        self.assertEqual(self.paste(), "host")
        self.until(3, self.ids)
        self.assertEqual(self.get(), (3, ftxt(b"host")))

    def test_a_late_answer(self):
        self.late_answer()

    def test_an_amiga_clip_stays(self):
        """A program on the host copies and is asked what it has.  Its answer comes when
        the Amiga has copied since: that is still the clip, and the host gets it."""
        host = self.gtk_owner()
        self.start()
        host("freeze 1.5 host")
        self.assertEqual(self.ids(), 1)         # everybody knows of its clip
        self.put(ftxt(b"amiga"))
        self.assertEqual(self.paste(), "amiga")
        time.sleep(1.5)
        for _ in range(3):
            time.sleep(0.2)
            self.assertEqual(self.paste(), "amiga")
        self.assertEqual(self.get(), (2, ftxt(b"amiga")))

    def test_what_the_host_may_ask_for(self):
        self.start()
        self.put(ftxt(b"Gr\xfc\xdfe"))
        for target, text in (("UTF8_STRING", "Gr\u00fc\u00dfe".encode()), ("STRING", b"Gr\xfc\xdfe"),
                             ("text/plain;charset=utf-8", "Gr\u00fc\u00dfe".encode()),
                             ("text/plain", "Gr\u00fc\u00dfe".encode()), ("TEXT", "Gr\u00fc\u00dfe".encode())):
            self.assertEqual(self.paste_bytes("-target", target), text, target)
        self.assertEqual(sorted(self.paste_bytes("-target", "TARGETS").decode().split()),
                         ["STRING", "TARGETS", "TEXT", "TIMESTAMP", "UTF8_STRING", "text/plain",
                          "text/plain;charset=utf-8"])
        self.assertEqual(self.paste_bytes("-target", "image/png"), b"")
        text = "\u00e4bcdefghijklmn\n".encode("latin-1") * 1000
        sent = ftxt(text)
        self.assertEqual(self.ask("write", 0, sent[:2000]).split()[1], "0")
        for at in range(2000, len(sent), 2000):
            self.assertEqual(self.ask("more", 0, sent[at:at + 2000]).split()[1], "0")
        self.ask("update", 0)
        self.assertEqual(self.paste(), text.decode("latin-1"))

    def test_a_request_for_an_older_clip(self):
        """A request says when it was made: before lxa's text was there, it is not for it."""
        self.start()
        self.put(ftxt(b"amiga"))
        self.assertEqual(self.paste(), "amiga")
        since = struct.unpack("I", struct.pack("i", int(self.paste_bytes("-target", "TIMESTAMP"))))[0]
        x11 = ctypes.CDLL("libX11.so.6")
        for name, result, args in (("XOpenDisplay", "P", "z"), ("XDefaultRootWindow", "L", "P"),
                                   ("XCreateSimpleWindow", "L", "PLiiIIILL"), ("XInternAtom", "L", "Pzi"),
                                   ("XConvertSelection", "i", "PLLLLL"), ("XFlush", "i", "P"),
                                   ("XCheckTypedEvent", "i", "PiP"), ("XCloseDisplay", "i", "P")):
            kinds = {"P": ctypes.c_void_p, "z": ctypes.c_char_p, "L": ctypes.c_ulong, "i": ctypes.c_int,
                     "I": ctypes.c_uint}
            getattr(x11, name).restype = kinds[result]
            getattr(x11, name).argtypes = [kinds[a] for a in args]
        display = x11.XOpenDisplay(self.display.encode())
        self.addCleanup(x11.XCloseDisplay, display)
        window = x11.XCreateSimpleWindow(display, x11.XDefaultRootWindow(display), 0, 0, 1, 1, 0, 0, 0)
        clipboard, text = (x11.XInternAtom(display, name, 0) for name in (b"CLIPBOARD", b"UTF8_STRING"))
        event = (ctypes.c_ulong * 24)()             # an XSelectionEvent: [7] is the property
        for when, given in ((since - 1, False), (since, True), (0, True)):
            x11.XConvertSelection(display, clipboard, text, text, window, when)
            x11.XFlush(display)
            self.until(1, lambda: x11.XCheckTypedEvent(display, 31, event))
            self.assertEqual(event[7] != 0, given, when - since)

    def test_a_host_program_that_does_not_answer_a_hook(self):
        host = self.gtk_owner()
        self.start()
        self.put(ftxt(b"amiga"))
        self.ask("hook", 0, 1)
        host("copy host")
        host("busy 2 ")
        started = time.monotonic()
        while time.monotonic() - started < 1.8:     # the program goes on meanwhile
            asked = time.monotonic()
            self.ask("memory")
            self.assertLess(time.monotonic() - asked, 0.9)
        self.assertEqual(self.paste(), "host")
        self.until((3, ftxt(b"host")), self.get)
        self.called("%d:3" % CMD_UPDATE)
        self.assertEqual(self.paste(), "host")

    def test_a_second_copy_of_a_busy_program(self):
        """The late answer for the first one is not the second one."""
        host = self.gtk_owner()
        self.start()
        self.put(ftxt(b"amiga"))
        host("freeze 1.5 zero")
        self.assertEqual(self.ids(), 2)         # it does not answer
        time.sleep(1.5)
        self.assertEqual(self.paste(), "zero")
        self.until(3, self.ids)
        host("copy one")
        time.sleep(0.3)
        host("busy 2 ")                         # after everybody knows of its clip
        self.assertEqual(self.ids(), 3)
        time.sleep(2)
        self.assertEqual(self.paste(), "one")
        self.until(4, self.ids)
        self.assertEqual(self.get(), (4, ftxt(b"one")))
        host("copy again")
        time.sleep(0.3)
        host("busy 1.5 two")
        self.assertEqual(self.ids(), 4)
        time.sleep(1.5)
        self.assertEqual(self.paste(), "two")
        self.until(5, self.ids)
        self.assertEqual(self.get(), (5, ftxt(b"two")))
        self.assertEqual(self.paste(), "two")
        host("busy 1 ")
        self.assertEqual(self.ids(), 5)         # nothing new, nothing to ask for
        time.sleep(1)
        self.assertEqual(self.paste(), "two")

    def test_a_host_program_that_ends_without_an_answer(self):
        self.start()
        self.put(ftxt(b"amiga"))
        host = self.copy("host")
        host.send_signal(signal.SIGSTOP)
        self.assertEqual(self.ids(), 2)
        host.kill()
        self.assertIsNone(self.wait_for(host))
        self.assertEqual(self.get(), (2, ftxt(b"amiga")))
        self.copy("next")
        self.assertEqual(self.get(), (3, ftxt(b"next")))

    def test_a_hook_is_a_reason_to_live(self):
        """After a crash lxa ends when nothing can happen any more; the host's
        next clip can."""
        shutil.copy(os.path.join(os.path.dirname(TOOL), "clitool"), self.dir)
        lxa = subprocess.Popen([LXA, "clitool", "crashed-helper-hook"], cwd=self.dir, stdin=subprocess.DEVNULL,
                               env={**self.env, "DISPLAY": self.display}, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE)
        self.ends(lxa)
        self.assertRegex(lxa.stderr.readline(), rb"helper crashed")
        time.sleep(3)
        self.assertIsNone(lxa.poll())
        self.copy("host")
        self.assertEqual(lxa.wait(5), 7)

    def test_a_host_clip_that_is_no_text(self):
        self.start()
        self.put(ftxt(b"amiga"))
        self.copy("<b>host</b>", "-target", "text/html")
        self.assertEqual(self.get(), (2, ftxt(b"amiga")))
        self.copy("host", "-target", "STRING")
        self.assertEqual(self.get(), (3, ftxt(b"host")))

    def test_nothing_gets_into_the_log(self):
        log = os.path.join(self.dir, "log")
        self.start("-v", LXA_LOG=log)
        self.copy("SECRET of the host")
        self.ask("hook", 0, 1)
        self.assertEqual(self.ids(), 2)
        self.assertEqual(self.ask("size", 0).split()[0], str(len(ftxt(b"SECRET of the host"))))
        self.put(ftxt(b"SECRET of the Amiga"))
        self.assertEqual(self.paste(), "SECRET of the Amiga")
        self.assertNotIn(b"SECRET", self.end())
        with open(log, "rb") as f:
            text = f.read()
        self.assertIn(b"_dos_open", text)
        self.assertNotIn(b"SECRET", text)

    def alone(self, *options, **env):
        """the clipboard inside lxa, and nothing of it outside"""
        self.start(*options, **env)
        self.ask("hook", 0, 1)
        self.copy("host")
        self.never_called()
        self.assertEqual(self.ids(), 1)
        clip = ftxt(b"amiga")
        self.put(clip)
        self.assertEqual(self.get(), (2, clip))
        self.assertEqual(self.ask("post", 0), "3 0")
        self.assertEqual(self.ask("asked"), "none")
        self.assertEqual(self.paste(), "host")
        self.called("%d:2 %d:3" % (CMD_UPDATE, CBD_POST))
        self.assertEqual(self.end(), b"")

    def test_switched_off(self):
        self.alone("--no-clipboard")

    def test_switched_off_by_the_environment(self):
        self.alone(LXA_CLIPBOARD="0")

    def test_never_on_the_virtual_clock(self):
        self.alone("--deterministic", "--clipboard")

    def test_never_in_liblxa(self):
        """the library behind the test drivers and rdd"""
        self.copy("host")
        run = ("from rdd.pylxa import Lxa\n"
               "with Lxa() as lxa:\n"
               "    lxa.run('SYS:Tests/Probes/clipboard/strgadget')\n"
               "    lxa.wait_exit(20000)\n"
               "    print(lxa.output())\n")
        r = subprocess.run([sys.executable, "-c", run], cwd=os.path.join(ROOT, "tools"), stdin=subprocess.DEVNULL,
                           env={**self.env, "DISPLAY": self.display, "LXA_CLIPBOARD": "1", "LXA_PREFIX": self.home},
                           capture_output=True, text=True, timeout=60)
        self.assertIn("the clip = 46 4f 52 4d", r.stdout, r.stderr)
        self.assertEqual(self.paste(), "host")

    def test_without_a_display(self):
        self.alone(DISPLAY="")


class NiriBase(Base):
    """On a compositor of its own, niri in a window of a private X server."""

    driver = "wayland"
    config = ""

    def start_display(self):
        super().start_display()
        run = os.path.join(self.dir, "run")
        os.mkdir(run, 0o700)
        config = os.path.join(self.dir, "niri.kdl")
        with open(config, "w") as f:
            f.write(self.config)
        log = open(os.path.join(self.dir, "niri.log"), "w+")
        self.addCleanup(log.close)
        env = {"PATH": os.environ["PATH"], "HOME": self.home, "DISPLAY": self.display, "LIBGL_ALWAYS_SOFTWARE": "1",
               **hostenv.cut(run)}
        niri = subprocess.Popen(["niri", "-c", config], env=env, stdin=subprocess.DEVNULL, stdout=log, stderr=log)
        self.ends(niri, niri.terminate)
        end = time.monotonic() + 15
        while time.monotonic() < end:
            time.sleep(0.2)
            log.seek(0)
            text = log.read()
            wayland = re.search(r"listening on Wayland socket: (\S+)", text)
            x11 = re.search(r"listening on X11 socket: (:\d+)", text)
            ipc = re.search(r"IPC listening on: (\S+)", text)
            if wayland and ipc and (x11 or self.driver == "wayland"):
                break
        else:
            self.skipTest("niri does not start here")
        self.assertNotEqual(run, os.environ.get("XDG_RUNTIME_DIR"))
        self.host = {"XDG_RUNTIME_DIR": run, "WAYLAND_DISPLAY": wayland[1], "NIRI_SOCKET": ipc[1]}
        self.shown = {**self.host, "SDL_VIDEODRIVER": self.driver, "DISPLAY": x11[1] if x11 else ""}

    def last_words(self):
        with open(os.path.join(self.dir, "niri.log")) as f:
            return "%s\nniri's log:\n%s" % (super().last_words(), f.read()[-4000:])


@unittest.skipUnless(os.path.exists(LXA) and os.path.exists(TOOL), "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "niri", "wl-copy", "wl-paste"))), "needs Xvfb, niri and wl-clipboard")
class WaylandTest(NiriBase):
    """A program sees and sets the clipboard while its window has the focus; a
    new window gets it."""

    def copy(self, text, *options):
        """When this returns, the compositor has the clip.  lxa hears of it later: a
        test waits for that, or what it says about lxa means nothing."""
        p = subprocess.Popen(["wl-copy", "--foreground", *options], env={**self.env, **self.host},
                             stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.ends(p)
        p.stdin.write(text if isinstance(text, bytes) else text.encode())
        p.stdin.close()
        self.until(text if isinstance(text, bytes) else text.encode(), self.there)
        return p

    def there(self):
        try:
            return self.paste_bytes(5)
        except subprocess.TimeoutExpired:       # the clip before it, of a program that does not answer
            return None

    def paste_bytes(self, seconds=10):
        return subprocess.run(["wl-paste", "-n"], env={**self.env, **self.host}, capture_output=True,
                              timeout=seconds).stdout

    def paste(self):
        return self.paste_bytes().decode()

    def arrives(self, text):
        """an Amiga clip that has just been put: the compositor has it when
        lxa goes on"""
        self.assertEqual(self.paste(), text)

    def start(self, *options, **env):
        super().start(*options, **env)
        self.assertEqual(self.ask("window"), "ok")
        time.sleep(1)

    def test_both_ways(self):
        self.both_ways()

    def test_both_ways_rootless(self):
        self.both_ways("--rootless")

    def both_ways(self, *options):
        self.copy("before lxa")
        self.start(*options)
        self.until((2, ftxt(b"before lxa")), self.get)
        self.put(ftxt(b"from the ", b"\xc4miga"))
        self.arrives("from the \u00c4miga")
        self.assertEqual(self.get(), (3, ftxt(b"from the ", b"\xc4miga")))
        self.copy("from the host \u20ac")
        self.until((4, ftxt(b"from the host EUR")), self.get)
        self.assertEqual(self.put(PICTURE), 5)
        self.assertEqual(self.get(), (5, PICTURE))
        self.assertEqual(self.paste(), "from the host \u20ac")
        self.put(ftxt(b"again"))
        self.arrives("again")
        self.assertEqual(self.get(), (6, ftxt(b"again")))
        self.assertEqual(self.end(), b"")

    def test_large_clips(self):
        self.start()
        text = b"0123456789abcde\n" * 60000
        clip = ftxt(text)
        self.copy(text)
        self.until("%d %d" % (len(clip), sum(clip)), lambda: self.ask("size", 0))
        self.copy(b"SECRET! " * (4 << 20))          # 32 MB
        said = b""
        end = time.monotonic() + 20
        while b"too large" not in said:
            started = time.monotonic()
            self.assertLess(started, end, "lxa does not hear of the clip")
            self.assertEqual(self.ids(), 2)
            self.assertLess(time.monotonic() - started, 2)
            if select.select([self.lxa.stderr], [], [], 0.1)[0]:
                said += os.read(self.lxa.stderr.fileno(), 4096)
        self.assertEqual(self.ids(), 2)
        self.assertEqual(len(self.paste()), 32 << 20)

    def test_a_host_program_that_does_not_answer(self):
        self.start()
        self.put(ftxt(b"amiga"))
        self.arrives("amiga")
        self.ask("hook", 0, 1)
        host = self.copy("one", "--type", "text/plain")
        self.until((3, ftxt(b"one")), self.get)
        host = self.copy("two")
        self.until((4, ftxt(b"two")), self.get)
        self.put(ftxt(b"amiga"))
        self.arrives("amiga")
        self.ask("hook", 0, 0)
        host = self.copy("three")
        host.send_signal(signal.SIGSTOP)
        self.goes_on(5)
        host.send_signal(signal.SIGCONT)
        self.assertEqual(self.paste(), "three")
        self.until((6, ftxt(b"three")), self.get)

    def test_a_late_answer(self):
        self.late_answer()

    def test_without_the_focus(self):
        self.start()
        self.put(ftxt(b"first", b" of all"))
        self.arrives("first of all")
        other = self.gtk_window()
        time.sleep(0.5)
        self.copy("meanwhile")
        time.sleep(0.5)                         # nobody tells lxa, though there is time to
        self.assertEqual(self.ids(), self.unfocused)
        other.kill()
        self.assertIsNone(self.wait_for(other))
        self.until((3, ftxt(b"meanwhile")), self.get)
        self.put(ftxt(b"last", b" of all"))
        self.arrives("last of all")
        other = self.gtk_window()
        other.kill()
        self.assertIsNone(self.wait_for(other))
        time.sleep(0.5)                         # the same clip is offered again
        self.assertEqual(self.get(), (4, ftxt(b"last", b" of all")))

    def test_a_picture_stays_on_the_amiga(self):
        """The host's text is offered again when lxa gets the focus back."""
        self.start()
        self.copy("host text")
        self.until((2, ftxt(b"host text")), self.get)
        self.assertEqual(self.put(PICTURE), 3)
        other = self.gtk_window()
        other.kill()
        self.assertIsNone(self.wait_for(other))
        time.sleep(0.5)
        self.assertEqual(self.get(), (3, PICTURE))
        self.assertEqual(self.paste(), "host text")
        self.copy("newer")
        self.until((4, ftxt(b"newer")), self.get)

    def held(self, *options, **env):
        """an lxa that gets nothing from the compositor while the file is there"""
        if not shutil.which("cc"):
            self.skipTest("needs cc")
        library, hold = os.path.join(self.dir, "hold.so"), os.path.join(self.dir, "hold")
        source = os.path.join(os.path.dirname(os.path.abspath(__file__)), "hold_wayland.c")
        subprocess.run(["cc", "-shared", "-fPIC", "-o", library, source], check=True)
        self.start(*options, LD_PRELOAD=library, HOLD_WAYLAND=hold, **env)
        return hold

    def older_host_clip(self, *options):
        """A host program copies, and an Amiga program does before lxa hears of it."""
        hold = self.held(*options)
        self.assertRegex(self.ask("write", 0, ftxt(b"amiga")), r"\A\d+ 0\Z")
        open(hold, "w").close()
        self.copy("host")
        self.lxa.stdin.write(b"update 0\n")
        in_time = bool(select.select([self.lxa.stdout], [], [], 5)[0])
        os.unlink(hold)
        self.assertTrue(select.select([self.lxa.stdout], [], [], 20)[0])
        clip = int(os.read(self.lxa.stdout.fileno(), 100).split()[0])
        self.until(b"amiga", self.paste_bytes)
        time.sleep(0.3)
        self.assertEqual(self.paste_bytes(), b"amiga")
        self.assertEqual(self.get(), (clip, ftxt(b"amiga")))
        self.assertTrue(in_time, "lxa waits for the compositor")
        self.copy("newer")
        self.until((clip + 1, ftxt(b"newer")), self.get)

    def test_an_older_host_clip(self):
        self.older_host_clip()

    def test_an_older_host_clip_rootless(self):
        self.older_host_clip("--rootless")

    def test_what_the_host_may_ask_for(self):
        self.start()
        self.put(ftxt(b"Gr\xfc\xdfe"))
        env = {**self.env, **self.host}
        listed = subprocess.run(["wl-paste", "-l"], env=env, capture_output=True, text=True, timeout=10).stdout.split("\n")
        types = ["STRING", "TEXT", "UTF8_STRING", "text/plain", "text/plain;charset=utf-8"]
        self.assertEqual(sorted(t for t in listed if t and not t.startswith("application/x-")), types)
        for kind in types:
            text = subprocess.run(["wl-paste", "-n", "-t", kind], env=env, capture_output=True, timeout=10).stdout
            self.assertEqual(text, "Gr\u00fc\u00dfe".encode("latin-1" if kind == "STRING" else "utf-8"), kind)

    def test_readers_that_stop_or_go(self):
        self.start()
        text = b"\xe4bcdefghijklmn\n" * 12000      # a pipe holds a third of it
        sent = ftxt(text)
        self.ask("write", 0, sent[:1900])
        for at in range(1900, len(sent), 1900):
            self.ask("more", 0, sent[at:at + 1900])
        self.ask("update", 0)
        readers = []
        for _ in range(2):
            r = subprocess.Popen(["wl-paste", "-n"], env={**self.env, **self.host}, stdout=subprocess.PIPE,
                                 stderr=subprocess.DEVNULL, bufsize=0)
            self.ends(r)
            readers.append(r)
            self.assertEqual(os.read(r.stdout.fileno(), 2), b"\xc3\xa4")   # it has begun, and its pipe is full soon
        time.sleep(0.5)
        gone, slow = readers
        gone.kill()
        gone.stdout.close()
        self.assertEqual(self.paste_bytes(), text.decode("latin-1").encode())
        self.put(ftxt(b"next"))                     # the slow one still gets the text it asked for
        self.assertEqual(self.paste_bytes(), b"next")
        rest = b""
        while data := os.read(slow.stdout.fileno(), 1 << 20):
            rest += data
        self.assertEqual(b"\xc3\xa4" + rest, text.decode("latin-1").encode())
        self.assertIsNone(self.lxa.poll())

    def focus_goes_and_comes(self):
        other = self.gtk_window()
        other.kill()
        self.assertIsNone(self.wait_for(other))
        time.sleep(0.5)

    def refused_clip(self, *options):
        """lxa loses the focus and does not know it yet when an Amiga program copies."""
        self.copy("host")
        hold = self.held(*options)
        self.until((2, ftxt(b"host")), self.get)
        for clips in (b"amiga",), (b"one", b"two"):
            open(hold, "w").close()
            other = self.gtk_window()
            for clip in clips:
                last = self.put(ftxt(clip))
            os.unlink(hold)
            time.sleep(0.5)
            self.assertEqual(self.paste(), "host")      # the compositor has refused it
            self.assertEqual(self.get(), (last, ftxt(clip)))
            other.kill()
            self.assertIsNone(self.wait_for(other))
            time.sleep(0.5)                             # it offers the old one again
            self.assertEqual(self.get(), (last, ftxt(clip)))
        self.copy("newer")
        self.until((last + 1, ftxt(b"newer")), self.get)
        self.put(ftxt(b"taken"))
        self.arrives("taken")
        self.copy("newer")                              # new, though it is the text from before
        self.until((last + 3, ftxt(b"newer")), self.get)

    def test_a_refused_clip(self):
        self.refused_clip()

    def test_a_refused_clip_rootless(self):
        self.refused_clip("--rootless")

    def test_a_compositor_that_refuses_all(self):
        self.copy("host")
        self.held(REFUSE_WAYLAND="1")
        self.until((2, ftxt(b"host")), self.get)
        for text in b"one", b"two":
            clip = self.put(ftxt(text))
            self.focus_goes_and_comes()
            self.assertEqual(self.get(), (clip, ftxt(text)))
            self.assertEqual(self.paste(), "host")
        self.copy("newer")
        self.until((clip + 1, ftxt(b"newer")), self.get)

    def test_readers_that_never_read(self):
        """lxa keeps 64 of them."""
        self.start()
        text = b"0123456789abcde\n" * 6000              # more than a pipe holds
        sent = ftxt(text)
        self.ask("write", 0, sent[:1900])
        for at in range(1900, len(sent), 1900):
            self.ask("more", 0, sent[at:at + 1900])
        self.ask("update", 0)
        reader = wlreader.Reader(os.path.join(self.host["XDG_RUNTIME_DIR"], self.host["WAYLAND_DISPLAY"]))
        self.addCleanup(reader.close)
        pipes = []
        for _ in range(66):
            pipes.append(reader.ask("text/plain"))
            self.addCleanup(pipes[-1].close)
            self.assertTrue(select.select([pipes[-1]], [], [], 10)[0])
        got = [len(pipe.read()) for pipe in pipes]
        self.assertTrue(all(n < len(text) for n in got[:2]), got)
        self.assertEqual(got[2:], [len(text)] * 64)
        self.assertEqual(self.paste_bytes(), text)

    unfocused = 2

    def gtk_window(self):
        script = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gtk_owner.py")
        p = subprocess.Popen([sys.executable, script, "window"], env={**self.env, **self.host,
                             "GDK_BACKEND": "wayland"}, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.DEVNULL)
        self.ends(p)
        if p.stdout.readline() != b"ok\n":
            self.skipTest("needs GTK 3 for Python")
        time.sleep(1)
        return p


class XwaylandTest(WaylandTest):
    """What SDL chooses on compositors without wp_fifo_manager_v1, niri for
    one: X11, and Xwayland passes the clipboard on."""

    driver = "x11"

    # these are for lxa on Wayland itself; ClipboardTest has them for X11
    test_an_older_host_clip = test_an_older_host_clip_rootless = None
    test_what_the_host_may_ask_for = test_readers_that_stop_or_go = test_readers_that_never_read = None
    test_a_refused_clip = test_a_refused_clip_rootless = test_a_compositor_that_refuses_all = None

    # xwayland-satellite does one thing at a time: while it waits for the data of a
    # stopped program, X knows nothing of the next clip.  When the program goes on, its
    # answer is there first, and up to a millisecond later X has the new owner.  In
    # between X's clipboard is still the old one, and lxa may take it.
    late_first = True

    def arrives(self, text):
        """lxa's clip is in Xwayland's clipboard at once; the program that
        passes it on to the compositor (niri: xwayland-satellite) does so when
        it gets to it.  Until then no test may copy on the host: the late Amiga clip
        would take the place of the new one, in the compositor, too."""
        self.until(text.encode(), self.there)

    def until(self, value, ask, seconds=30):
        """xwayland-satellite 0.8.3 on a busy machine sometimes leaves a request for the
        clip unanswered until something else happens on its display, half a minute and
        more.  So something does, after two seconds: another program asks."""
        asked = time.monotonic()

        def ask_twice():
            nonlocal asked
            if time.monotonic() - asked > 2 and shutil.which("xclip"):
                asked = time.monotonic()
                subprocess.run(["timeout", "5", "xclip", "-o", "-selection", "clipboard", "-t", "TARGETS"],
                               env={**self.env, "DISPLAY": self.shown["DISPLAY"]}, stdin=subprocess.DEVNULL,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            return ask()
        super().until(value, ask_twice, seconds)


if __name__ == "__main__":
    unittest.main()
