"""lxa on the wall clock in a real host window (Phase 281): what the program
draws is on the host's screen soon after, also when nothing happens next.  The
test drivers cannot see this: they run on the virtual clock and have a main
loop of their own.  Needs Xvfb; opens nothing on the user's display."""
import ctypes
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tests", "cli"))
import hostenv  # noqa: E402

BUILD = os.environ.get("LXA_BUILD", os.path.join(ROOT, "build"))
LXA = os.path.join(BUILD, "host", "bin", "lxa")
ROM = os.path.join(BUILD, "target", "rom", "lxa.rom")
SAMPLES = os.path.join(BUILD, "target", "samples", "Samples")

SOON = 0.15     # seconds; three times what it takes


class Host:
    """An X server without a screen, its pixels and its right mouse button.
    The test is skipped where there is none."""

    def __init__(self):
        try:
            self.x, self.t = ctypes.CDLL("libX11.so.6"), ctypes.CDLL("libXtst.so.6")
        except OSError as e:
            raise unittest.SkipTest(str(e))
        r, w = os.pipe()
        self.server = subprocess.Popen(["Xvfb", "-displayfd", str(w), "-screen", "0", "800x600x24"],
                                       pass_fds=[w], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        os.close(w)
        with os.fdopen(r) as f:
            number = f.readline().strip()       # nothing when it ends
        if not number:
            self.stop()
            raise unittest.SkipTest("Xvfb does not start")
        self.name = ":" + number
        p, ulong = ctypes.c_void_p, ctypes.c_ulong
        self.x.XOpenDisplay.restype = self.x.XGetImage.restype = p
        self.x.XDefaultRootWindow.restype = ulong
        self.x.XDefaultRootWindow.argtypes = self.x.XFlush.argtypes = self.x.XCloseDisplay.argtypes = [p]
        self.x.XGetImage.argtypes = [p, ulong] + [ctypes.c_int] * 2 + [ctypes.c_uint] * 2 + [ulong, ctypes.c_int]
        self.t.XTestFakeMotionEvent.argtypes = [p] + [ctypes.c_int] * 3 + [ulong]
        self.x.XKeysymToKeycode.argtypes = [p, ulong]
        self.t.XTestFakeKeyEvent.argtypes = [p, ctypes.c_uint, ctypes.c_int, ulong]
        self.t.XTestFakeButtonEvent.argtypes = [p, ctypes.c_uint, ctypes.c_int, ulong]
        self.d = self.x.XOpenDisplay(self.name.encode())
        if not self.d:
            self.stop()
            raise unittest.SkipTest("no connection to Xvfb")
        self.root = self.x.XDefaultRootWindow(self.d)

    def close(self):
        self.x.XCloseDisplay(self.d)
        self.stop()

    def stop(self):
        self.server.terminate()
        self.server.wait()

    def pixels(self):
        image = self.x.XGetImage(self.d, self.root, 0, 0, 800, 600, 0xffffffff, 2)
        data = ctypes.c_void_p.from_address(image + 16).value      # XImage.data
        found = ctypes.string_at(data, 800 * 600 * 4)
        self.x.XFree(ctypes.c_void_p(data))
        self.x.XFree(ctypes.c_void_p(image))
        return found

    def move(self, x, y):
        self.t.XTestFakeMotionEvent(self.d, 0, x, y, 0)
        self.x.XFlush(self.d)

    def tap(self, keysym):
        """as short as it can be: pressed and let go at once"""
        code = self.x.XKeysymToKeycode(self.d, keysym)
        self.t.XTestFakeKeyEvent(self.d, code, 1, 0)
        self.t.XTestFakeKeyEvent(self.d, code, 0, 0)
        self.x.XFlush(self.d)

    def right_button(self, down):
        self.button(3, down)

    def button(self, which, down):
        self.t.XTestFakeButtonEvent(self.d, which, down, 0)
        self.x.XFlush(self.d)

    def wait(self, done, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if done(self.pixels()):
                return True
            time.sleep(0.01)
        return False


@unittest.skipUnless(shutil.which("Xvfb") and os.path.exists(LXA) and os.path.exists(os.path.join(SAMPLES, "SimpleMenu")),
                     "needs Xvfb and a built lxa")
class InteractiveTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="test-interactive-")
        self.addCleanup(shutil.rmtree, self.tmp)
        self.host = Host()
        self.addCleanup(self.host.close)

    def start(self, program, workbench="640x256x4", **popen):
        config = os.path.join(self.tmp, "config.ini")
        with open(config, "w") as f:
            f.write("[drives]\nSYS = %s\n" % SAMPLES)
        env = hostenv.private(self.tmp, LXA_PREFIX=self.tmp, LXA_AUDIO="0", LXA_CLIPBOARD="0",
                   LXA_WORKBENCH=workbench, SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="x11", DISPLAY=self.host.name)
        lxa = subprocess.Popen([LXA, "-c", config, "-r", ROM, "--screen", program], cwd=self.tmp, env=env,
                               stdin=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                               **{"stdout": subprocess.DEVNULL, **popen})
        self.addCleanup(lxa.wait)
        self.addCleanup(lxa.terminate)
        return lxa

    def test_a_program_that_polls_the_keyboard_sees_short_taps(self):
        empty = self.host.pixels()
        with open(os.path.join(self.tmp, "out"), "w+b") as out:
            lxa = self.start("SYS:Tests/Devices/KeyReg", stdout=out)
            self.assertTrue(self.host.wait(lambda p: p != empty, 20), "no window")
            self.host.move(300, 300)
            time.sleep(1.5)
            for i in range(10):
                self.host.tap(0xff52)       # cursor up
                time.sleep(0.2)
            self.host.tap(0xff1b)           # Escape
            time.sleep(1.5)
            self.host.tap(0xff1b)
            lxa.wait(timeout=20)
            out.seek(0)
            seen = [line for line in out.read().decode().splitlines() if line.startswith("seen")]
        self.assertEqual(seen, ["seen:" + 10 * " 67 66" + " 75 74", "seen: 75 74"])

    def test_the_picture_follows_when_the_program_waits(self):
        empty = self.host.pixels()
        self.start("SYS:SimpleMenu")
        self.assertTrue(self.host.wait(lambda p: p != empty, 20), "no window")
        time.sleep(1.5)
        # 640x512 in the middle of 800x600: the screen's title bar
        self.host.move(100, 50)
        time.sleep(0.5)
        closed = self.host.pixels()
        delays = []
        for i in range(12):
            for down in (1, 0):
                self.host.right_button(down)
                start = time.monotonic()
                shown = self.host.wait(lambda p: (p == closed) != down, 5)
                delays.append(time.monotonic() - start if shown else 5)
                time.sleep(0.3)
        # on a busy machine a few may take longer
        slow = [round(d, 2) for d in delays if d > SOON]
        self.assertLessEqual(len(slow), 3, "slow: %s of %d" % (slow, len(delays)))

    def test_the_pointer_on_a_laced_workbench(self):
        """The window follows the pointer line by line, and the menu item under
        the pointer is the one that is chosen: the default Workbench, 640x512
        pixels, is as large as its picture in the middle of 800x600."""
        left, top = 80, 44
        empty = self.host.pixels()
        lxa = self.start("SYS:SimpleMenu", workbench="")
        self.assertTrue(self.host.wait(lambda p: p != empty, 20), "no window")
        time.sleep(1.5)

        def area(pixels, x, y, w, h):
            return [pixels[4 * (800 * (top + y + i) + left + x):][:4 * w] for i in range(h)]

        window = area(self.host.pixels(), 40, 40, 300, 100)
        self.host.move(left + 200, top + 45)
        time.sleep(0.2)
        self.host.button(1, 1)
        for step in range(1, 12):
            self.host.move(left + 200 + 3 * step, top + 45 + 17 * step)
            time.sleep(0.05)
        self.host.button(1, 0)
        self.assertTrue(self.host.wait(lambda p: area(p, 40 + 33, 40 + 187, 300, 100) == window, 5), "not moved with it")

        self.host.move(left + 20, top + 5)
        self.host.right_button(1)
        time.sleep(0.5)
        self.host.move(left + 20, top + 11 + 3 * 10 + 5)       # the fourth item
        time.sleep(0.5)
        self.host.right_button(0)
        self.assertEqual(lxa.wait(timeout=10), 0)


if __name__ == "__main__":
    unittest.main()
