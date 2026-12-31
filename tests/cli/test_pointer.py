"""The Amiga's mouse pointer as the host's cursor: the real lxa on a private X server and
on a private niri with tests/cli/pointertool.c as the Amiga program.  What AmigaOS 3.1
shows is in the probes intuition/pointer*, what lxa makes of it in pointer_gtest."""

import ctypes
import io
import json
import os
import pty
import select
import shutil
import signal
import subprocess
import time
import unittest

from PIL import Image

import guard
import test_clipboard as clip

LXA = clip.LXA
TOOL = os.path.join(clip.BUILD, "target", "samples", "Samples", "Tests", "Cli", "pointertool")
READY = os.path.exists(LXA) and os.path.exists(TOOL)

RED, BLUE = (255, 0, 0), (0, 0, 255)


class CursorImage(ctypes.Structure):
    _fields_ = [("x", ctypes.c_short), ("y", ctypes.c_short), ("width", ctypes.c_ushort), ("height", ctypes.c_ushort),
                ("hot_x", ctypes.c_ushort), ("hot_y", ctypes.c_ushort), ("serial", ctypes.c_ulong),
                ("pixels", ctypes.POINTER(ctypes.c_ulong))]


class Cursor:
    """what the X server shows: the size, the hot spot and the pixels as rows of 0xAARRGGBB"""

    def __init__(self, display):
        x11, fixes = ctypes.CDLL("libX11.so.6"), ctypes.CDLL("libXfixes.so.3")
        x11.XOpenDisplay.restype = ctypes.c_void_p
        x11.XCloseDisplay.argtypes = x11.XFree.argtypes = [ctypes.c_void_p]
        fixes.XFixesQueryExtension.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int)]
        fixes.XFixesGetCursorImage.argtypes = [ctypes.c_void_p]
        fixes.XFixesGetCursorImage.restype = ctypes.POINTER(CursorImage)
        d = x11.XOpenDisplay(display.encode())
        try:
            fixes.XFixesQueryExtension(d, ctypes.byref(ctypes.c_int()), ctypes.byref(ctypes.c_int()))
            image = fixes.XFixesGetCursorImage(d)
            c = image.contents
            self.size, self.hot, self.serial = (c.width, c.height), (c.hot_x, c.hot_y), c.serial
            self.rows = [[c.pixels[y * c.width + x] & 0xffffffff for x in range(c.width)] for y in range(c.height)]
            x11.XFree(image)
        finally:
            x11.XCloseDisplay(d)

    def colors(self):
        return {p for row in self.rows for p in row}


class PointerBase:
    """over the class of a display"""

    def start(self, *options, **env):
        self.lxa = subprocess.Popen([LXA, *options, "pointertool"], cwd=self.dir, bufsize=0,
                                    env={**self.env, "LXA_WORKBENCH": "640x256x4", **self.shown, **env},
                                    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.ends(self.lxa)

    def begin(self, *options, **env):
        """lxa has a window and the mouse is in it"""
        self.start(*options, **env)
        self.assertEqual(self.ask(""), "ready")
        self.mouse(400, 300)

    def mouse(self, x, y):
        """by two moves: a program hears of the second one in any case"""
        for at in ((x - 5, y), (x, y)):
            subprocess.run(["xdotool", "mousemove", *map(str, at)], env={**self.env, "DISPLAY": self.display}, check=True,
                           timeout=20)

    def do(self, *steps):
        for step in steps:
            self.assertEqual(self.ask(step), step)

    def setUp(self):
        super().setUp()
        shutil.copy(TOOL, self.dir)


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "xdotool"))), "needs Xvfb and xdotool")
class X11Test(PointerBase, clip.Base):
    def cursor(self):
        return Cursor(self.display)

    def shows(self, size, hot, colors=None):
        """in the end; the colors are those of its pixels"""
        def now():
            c = self.cursor()
            return (c.size, c.hot, c.colors()) if colors is not None else (c.size, c.hot)
        self.until((size, hot, colors) if colors is not None else (size, hot), now, 20)

    def test_pointers(self):
        """640x256 shown as 640x512: a pixel of the pointer is 2 x 2 pixels of the host"""
        self.begin()
        self.do("own", "colors")
        self.shows((32, 32), (16, 17), {0xffff0000, 0xff0000ff})
        c = self.cursor()
        self.assertEqual([c.rows[y][11:21] for y in (0, 31)], [[0xffff0000] + 8 * [0xff0000ff] + [0xffff0000]] * 2)
        self.do("data")                 # no call: the program writes into its image
        self.shows((32, 32), (16, 17), {0xff00ff00})
        self.do("object")
        self.shows((32, 40), (4, 5), {0xffff0000, 0xff00ff00, 0xff0000ff})
        self.do("hide")
        self.shows((1, 1), (0, 0), {0})
        self.do("own", "lores")         # the pointer of the window on the screen behind
        self.shows((32, 32), (17, 17))
        self.do("back", "second")
        self.shows((32, 32), (0, 1), {0xff00ff00})
        self.do("gone")
        self.shows((32, 32), (16, 17), {0xffff0000, 0xff0000ff})

    def test_only_what_changes(self):
        """a pointer set again and again is one cursor"""
        self.begin()
        self.do("own", "colors")
        self.shows((32, 32), (16, 17), {0xffff0000, 0xff0000ff})
        serial = self.cursor().serial
        self.do(*["own"] * 20)
        self.assertEqual(self.cursor().serial, serial)

    def test_far_away(self):
        """An image far from the mouse is another one each of 50 times, which take two seconds;
        it cannot be seen, but the program goes on.  Near by it has its full size."""
        self.begin()
        for offset in (4000, -4000, 32767, -32768):
            with self.subTest(offset=offset):
                since = time.monotonic()
                self.do("far%d" % offset)
                self.assertLess(time.monotonic() - since, 12)
                self.shows((1, 1), (0, 0), {0})
        self.do("colors", "far-100")            # 200 pixels of the host in x and in y
        self.shows((201, 202), (200, 201), {0, 0xff00ff00})

    def test_resize(self):
        """the pointer grows and shrinks with the picture, in between and at whole multiples"""
        self.begin()
        self.do("own", "colors")
        self.shows((32, 32), (16, 17))
        env = {**self.env, "DISPLAY": self.display}
        window = subprocess.run(["xdotool", "search", "--name", "Workbench"], env=env, capture_output=True, text=True,
                                timeout=20).stdout.split()[-1]
        for width, height, size in ((320, 256, 16), (800, 600, 38), (480, 384, 24), (640, 512, 32)):
            with self.subTest(width=width):
                subprocess.run(["xdotool", "windowsize", window, str(width), str(height)], env=env, check=True, timeout=20)
                place = min(width / 640, height / 512)
                self.assertEqual(round(32 * place), size)

                def near():
                    w, h = self.cursor().size
                    return abs(w - size) <= 1 and abs(h - size) <= 1
                self.until(True, near, 20)

    def test_host(self):
        """pointer = host: the setting, the variable and the option; a wrong value is told"""
        self.begin(LXA_POINTER="host")
        own = self.cursor()
        self.do("own", "colors", "hide")
        self.assertEqual(self.cursor().rows, own.rows)
        self.lxa.stdin.close()
        self.assertEqual(self.end(), b"")

    def test_the_option_goes_first(self):
        self.begin("--pointer", "host", LXA_POINTER="amiga")
        own = self.cursor()
        self.do("own", "colors")
        self.assertEqual(self.cursor().rows, own.rows)

    def test_a_wrong_value(self):
        self.begin("--pointer=mouse", LXA_POINTER="host")
        self.do("own", "colors")
        self.shows((32, 32), (16, 17))
        self.lxa.stdin.close()
        self.assertEqual(self.end(), b"lxa: the pointer is amiga or host, not mouse; the Amiga's is shown\n")

    def test_rootless(self):
        self.begin("--rootless")
        own = self.cursor()
        self.do("own", "colors")
        self.assertEqual(self.cursor().rows, own.rows)

    def hidden(self):
        """lxa has a window whose program shows no pointer, and another program runs, so lxa goes
        on without it"""
        self.begin()
        self.do("own", "colors", "hide", "beside")
        self.shows((1, 1), (0, 0), {0})

    def sees_one(self):
        """the program shows none, so it is the host's own"""
        self.until(True, lambda: self.cursor().colors() != {0}, 20)

    def test_a_crash(self):
        """The program hides its pointer and crashes.  Its window stays, and the user needs one."""
        self.hidden()
        self.lxa.stdin.write(b"crash\n")
        self.sees_one()
        self.assertIsNone(self.lxa.poll())

    def test_a_window_that_stays(self):
        """the same with a program that has ended"""
        self.hidden()
        self.lxa.stdin.write(b"leave\n")
        self.sees_one()
        self.assertIsNone(self.lxa.poll())

    def test_a_command_of_the_shell(self):
        """The same with one typed into lxa's shell, whose process goes on.  The next command,
        at the same place in memory, does not hide the pointer in the window of the first."""
        self.lxa = subprocess.Popen([LXA], cwd=self.dir, bufsize=0, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                    stderr=subprocess.PIPE, env={**self.env, "LXA_WORKBENCH": "640x256x4", **self.shown})
        self.ends(self.lxa)
        self.assertEqual(self.ask("pointertool"), "ready")
        self.mouse(400, 300)
        self.do("own", "colors", "hide")
        self.shows((1, 1), (0, 0), {0})
        self.lxa.stdin.write(b"leave\n")
        self.sees_one()
        self.assertEqual(self.ask("pointertool"), "ready")
        self.do("own", "colors", "hide")
        self.shows((1, 1), (0, 0), {0})
        self.do("behind")
        self.sees_one()
        self.do("first")
        self.shows((1, 1), (0, 0), {0})

    def test_the_debugger(self):
        """While it asks, nothing in the window moves: the host's pointer.  Then the program's again."""
        terminal, other = pty.openpty()
        for fd in terminal, other:
            self.addCleanup(os.close, fd)
        shown = b""

        def says(text):
            nonlocal shown
            while text not in shown:
                self.assertTrue(select.select([terminal], [], [], 20)[0], (text, shown))
                shown += os.read(terminal, 4096)
            shown = b""
        self.lxa = subprocess.Popen([LXA, "-b", "_debug_here", "pointertool"], cwd=self.dir, stdin=other, stdout=other, stderr=other,
                                    env={**self.env, "LXA_WORKBENCH": "640x256x4", **self.shown})
        self.ends(self.lxa)
        says(b"ready")
        self.mouse(400, 300)
        for step in b"own", b"hide":
            os.write(terminal, step + b"\n")
            says(step + b"\r\n" + step + b"\r\n")
        self.shows((1, 1), (0, 0), {0})
        os.write(terminal, b"debug\n")
        says(b">> ")
        self.sees_one()
        os.write(terminal, b"c\n")
        self.shows((1, 1), (0, 0), {0})

    def test_the_end(self):
        """outside of lxa's window and after its end the host has its own cursor"""
        before = self.cursor()
        self.begin()
        self.do("own", "colors")
        self.shows((32, 32), (16, 17))
        self.mouse(10, 10)
        self.until(before.rows, lambda: self.cursor().rows, 20)
        self.mouse(400, 300)
        self.shows((32, 32), (16, 17))
        self.lxa.stdin.close()
        self.end()
        self.until(before.rows, lambda: self.cursor().rows, 20)


class StoppedBase(PointerBase):
    def test_nobody_waits(self):
        """While the host is stopped the program goes on setting pointers; the last one is
        seen when the host goes on."""
        self.begin()
        self.do("own", "colors")
        self.until(True, lambda: self.sees(RED), 20)
        host = next(p for p in guard.family(os.getpid()) if guard.name(p) == self.stopped)
        guard.watch(host)
        self.addCleanup(os.kill, host, signal.SIGCONT)
        os.kill(host, signal.SIGSTOP)
        for _ in range(30):
            self.do("data", "own", "object", "busy", "default")
        self.do("own")
        os.kill(host, signal.SIGCONT)
        self.until(True, lambda: self.sees(RED), 20)


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "xdotool"))), "needs Xvfb and xdotool")
class X11StoppedTest(StoppedBase, clip.Base):
    stopped = "Xvfb"

    def sees(self, color):
        return 0xff000000 | color[0] << 16 | color[1] << 8 | color[2] in Cursor(self.display).colors()


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "niri", "xdotool", "import"))),
                     "needs Xvfb, niri, xdotool and ImageMagick's import")
class WaylandTest(StoppedBase, clip.NiriBase):
    """The compositor draws the cursor into its picture, there it is measured."""

    stopped = "niri"
    scale = 1
    config = 'output "winit" {\n scale 1\n}\nhotkey-overlay {\n skip-at-startup\n}\n'

    def picture(self):
        png = subprocess.run(["import", "-silent", "-window", "root", "-depth", "8", "png:-"],
                             env={**self.env, "DISPLAY": self.display}, capture_output=True, check=True, timeout=20).stdout
        return Image.open(io.BytesIO(png)).convert("RGB")

    def box(self, *colors):
        """around all pixels with these colors"""
        im = self.picture()
        mask = Image.new("L", im.size)
        mask.putdata([255 * (p in colors) for p in im.get_flattened_data()])
        return mask.getbbox()

    def sees(self, color):
        return self.box(color) is not None

    def test_size(self):
        """as large as on the Amiga's screen, whatever the monitor's scale"""
        self.begin()
        self.do("own", "colors")
        self.until(True, lambda: self.sees(RED), 20)
        windows = json.loads(subprocess.run(["niri", "msg", "--json", "windows"], env={**self.env, **self.host},
                                            capture_output=True, check=True, timeout=20).stdout)
        w, h = (n * self.scale for n in windows[0]["layout"]["window_size"])
        size = 32 * min(w / 640, h / 512)

        def fits():
            box = self.box(RED, BLUE)
            return box is not None and all(abs(b - a - size) <= 2 for a, b in ((box[0], box[2]), (box[1], box[3])))
        self.until(True, fits, 20)
        # the hot spot is in the middle of it
        box = self.box(RED, BLUE)
        self.assertAlmostEqual((box[0] + box[2]) / 2, 400, delta=3)
        self.assertAlmostEqual((box[1] + box[3]) / 2, 300, delta=3)


class Wayland2Test(WaylandTest):
    scale = 2
    config = WaylandTest.config.replace("scale 1", "scale 2")
    test_nobody_waits = None


class WaylandFractionalTest(WaylandTest):
    scale = 1.5
    config = WaylandTest.config.replace("scale 1", "scale 1.5")
    test_nobody_waits = None


if __name__ == "__main__":
    unittest.main()
