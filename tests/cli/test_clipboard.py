"""The clipboard Amiga programs share with the host (Phase 261): the real
lxa on a private X server, tests/cli/cliptool.c as the Amiga program, xclip as
the program on the host.  Never on the user's display: what is there is the
user's own."""

import os
import select
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import unittest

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


@unittest.skipUnless(os.path.exists(LXA) and os.path.exists(TOOL), "lxa is not built")
@unittest.skipUnless(shutil.which("Xvfb") and shutil.which("xclip"), "needs Xvfb and xclip")
class ClipboardTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.home = tempfile.mkdtemp(prefix="test-clip-home-")
        cls.addClassCleanup(shutil.rmtree, cls.home)
        cls.env = {k: v for k, v in os.environ.items()
                   if not k.startswith(("LXA_", "SDL_")) and k not in ("DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY")}
        cls.env.update(HOME=cls.home, LXA_AUDIO="0", SDL_VIDEODRIVER="x11")
        subprocess.run([LXA, "C:Version"], env=cls.env, cwd=cls.home, stdin=subprocess.DEVNULL, capture_output=True,
                       timeout=60)

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="test-clip-")
        self.addCleanup(shutil.rmtree, self.dir)
        shutil.copy(TOOL, self.dir)
        self.display = self.start_display()
        self.jobs = []

    def start_display(self):
        """an X server nobody else uses"""
        out, inp = os.pipe()
        server = subprocess.Popen(["Xvfb", "-displayfd", str(inp), "-nolisten", "tcp", "-screen", "0", "800x600x24"],
                                  env=self.env, pass_fds=[inp], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                  stderr=subprocess.DEVNULL)
        self.addCleanup(server.wait)
        self.addCleanup(server.terminate)
        os.close(inp)
        with os.fdopen(out) as f:
            display = ":" + f.readline().strip()
        self.assertRegex(display, r"\A:\d+\Z")
        self.assertNotEqual(display, os.environ.get("DISPLAY", "").split(".")[0])
        return display

    # -- the host --------------------------------------------------------------

    def xclip(self, *args, **kw):
        return subprocess.Popen(["xclip", "-display", self.display, "-selection", "clipboard", *args], env=self.env,
                                **kw)

    def copy(self, text):
        """on the host; waits until lxa may know"""
        p = self.xclip("-quiet", "-i", stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.addCleanup(p.wait)
        self.addCleanup(p.kill)
        p.stdin.write(text.encode() if isinstance(text, str) else text)
        p.stdin.close()
        end = time.monotonic() + 10
        while self.xclip("-o", "-target", "TARGETS", stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).wait():
            self.assertLess(time.monotonic(), end)
        time.sleep(0.3)
        return p

    def paste(self):
        p = self.xclip("-o", stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        return p.communicate(timeout=10)[0].decode()

    # -- the Amiga program ---------------------------------------------------------

    def start(self, *options, **env):
        self.lxa = subprocess.Popen([LXA, *options, "cliptool"], cwd=self.dir, bufsize=0,
                                    env={**self.env, "DISPLAY": self.display, **env}, stdin=subprocess.PIPE,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.addCleanup(self.lxa.communicate)
        self.addCleanup(self.lxa.kill)

    def ask(self, *command):
        line = " ".join(c.hex() if isinstance(c, bytes) else str(c) for c in command)
        self.lxa.stdin.write(line.encode() + b"\n")
        answer = b""
        while not answer.endswith(b"\n"):
            self.assertTrue(select.select([self.lxa.stdout], [], [], 20)[0], "no answer to " + line[:80])
            data = os.read(self.lxa.stdout.fileno(), 65536)
            self.assertTrue(data, "lxa has ended")
            answer += data
        return answer.decode().rstrip("\n").lower()

    def end(self):
        out, err = self.lxa.communicate(timeout=10)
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
        self.put(PICTURE)                   # at once: the echo of the text comes later
        time.sleep(0.3)
        self.assertEqual(self.get(), (6, PICTURE))

    def test_other_units_are_private(self):
        self.start()
        self.copy("host")
        self.assertEqual(self.ids(1), 1)
        self.put(ftxt(b"unit 1"), 1)
        self.assertEqual(self.paste(), "host")
        self.assertEqual(self.get(1), (2, ftxt(b"unit 1")))
        self.assertEqual(self.get(0), (2, ftxt(b"host")))

    # -- the rules of the device ---------------------------------------------------------

    def test_change_hooks(self):
        self.start()
        self.assertEqual(self.ask("hook", 0, 1), "ok")
        self.copy("one")
        self.assertEqual(self.ask("called"), "%d:2" % CMD_UPDATE)
        self.copy("two")
        self.assertEqual(self.ask("called"), "%d:3" % CMD_UPDATE)
        self.assertEqual(self.get(), (3, ftxt(b"two")))
        self.put(ftxt(b"amiga"))
        time.sleep(0.3)
        self.assertEqual(self.ask("called"), "%d:4" % CMD_UPDATE)
        self.ask("hook", 0, 0)
        self.copy("three")
        self.assertEqual(self.ask("called"), "")
        self.assertEqual(self.ids(), 5)
        self.ask("hook", 0, 1)
        self.copy("four")
        self.assertEqual(self.ask("called"), "%d:6" % CMD_UPDATE)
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
        time.sleep(0.3)
        self.assertEqual(self.ask("called"), "%d:3" % CMD_UPDATE)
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
        self.copy("small")
        self.assertEqual(self.get(), (3, ftxt(b"small")))
        self.assertRegex(self.end(), rb"\Alxa: [^\n]*too large[^\n]*\n\Z")

    def test_a_host_program_that_does_not_answer(self):
        self.start()
        self.put(ftxt(b"amiga"))
        self.copy("host").send_signal(signal.SIGSTOP)
        started = time.monotonic()
        for _ in range(5):
            self.assertEqual(self.ids(), 2)
        self.assertLess(time.monotonic() - started, 3)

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
        self.assertEqual(self.ids(), 1)
        clip = ftxt(b"amiga")
        self.put(clip)
        self.assertEqual(self.get(), (2, clip))
        self.assertEqual(self.ask("post", 0), "3 0")
        self.assertEqual(self.ask("asked"), "none")
        self.assertEqual(self.paste(), "host")
        self.assertEqual(self.ask("called"), "%d:2 %d:3" % (CMD_UPDATE, CBD_POST))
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


if __name__ == "__main__":
    unittest.main()
