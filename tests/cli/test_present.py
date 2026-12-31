"""Amiga programs go on while the host does not take lxa's pictures, because the
compositor or the X server is busy: here it is stopped (SIGSTOP) or a long way
off, so nothing depends on how fast the machine is.  The real lxa on private
displays, as in test_clipboard."""

import collections
import ctypes
import ctypes.util
import os
import pty
import queue
import select
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
import unittest

import guard
import test_clipboard as clip

TOOL = os.path.join(clip.BUILD, "target", "samples", "Samples", "Tests", "Cli", "clitool")
READY = os.path.exists(clip.LXA) and os.path.exists(TOOL)
BLUE = bytes((102, 136, 187))           # pen 3 of the Workbench
FRAMES = [str(n) for n in range(10, 101, 10)]


class Stopped:
    """the tests; the classes below say on which display"""

    stopped = None                      # the name of the process

    def start(self, *options, deed="moving"):
        shutil.copy(TOOL, self.dir)
        self.terminal, inside = pty.openpty()       # so each line comes at once
        self.addCleanup(os.close, self.terminal)
        self.lxa = subprocess.Popen([clip.LXA, *options, "clitool", deed], cwd=self.dir, stdin=subprocess.DEVNULL,
                                    env={**self.env, **self.shown, "LXA_CLIPBOARD": "0"}, stdout=inside)
        os.close(inside)
        self.ends(self.lxa)
        self.unread = ""
        try:
            before = self.lines_to("ready")
        except OSError:                 # nobody has the other end of the terminal any more
            self.fail("lxa has ended before it was ready: %s, the terminal: %r" % (self.last_words(), self.unread))
        self.assertEqual(before, [])
        time.sleep(1)                   # for what comes with a new window

    def lines_to(self, last):
        """what the program prints before this line"""
        while last + "\n" not in self.unread:
            self.assertTrue(select.select([self.terminal], [], [], 20)[0],
                            "lxa stands still: no '%s' after %r" % (last, self.unread))
            self.unread += os.read(self.terminal, 65536).decode().replace("\r", "")
        lines, self.unread = self.unread.split(last + "\n", 1)
        return lines.split()

    def lxa_ends(self):
        self.lxa.send_signal(signal.SIGINT)
        self.assertIsNone(self.wait_for(self.lxa))
        self.assertEqual(self.lxa.returncode, 0)

    def stop(self):
        self.host_pid = next(p for p in guard.family(os.getpid()) if guard.name(p) == self.stopped)
        guard.watch(self.host_pid)
        self.addCleanup(os.kill, self.host_pid, signal.SIGCONT)
        os.kill(self.host_pid, signal.SIGSTOP)

    def screen(self):
        return subprocess.run(["import", "-silent", "-window", "root", "-depth", "8", "rgb:-"],
                              env={**self.env, "DISPLAY": self.display}, capture_output=True, check=True, timeout=20).stdout

    def shows_the_last_picture(self):
        screen = self.screen()
        return sum(screen[i:i + 3] == BLUE for i in range(0, len(screen), 3)) > 10000

    def goes_on(self, *options, moves_before=False):
        self.start(*options)
        if moves_before:
            self.lxa.send_signal(signal.SIGINT)
            self.assertEqual(self.lines_to("20"), ["10"])
            self.stop()
            self.assertEqual(self.lines_to("last"), FRAMES[2:])
        else:
            self.stop()
            self.lxa.send_signal(signal.SIGINT)
            self.assertEqual(self.lines_to("last"), FRAMES)
        os.kill(self.host_pid, signal.SIGCONT)
        self.until(True, self.shows_the_last_picture, 20)
        self.lxa_ends()

    def test_screen(self):
        self.goes_on()


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "import"))), "needs Xvfb and ImageMagick's import")
class X11Test(Stopped, clip.Base):
    """Only between two pictures: a server that stops while one is on its way
    still holds lxa up.  So not with --rootless, which shows its windows with
    every frame."""

    stopped = "Xvfb"


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "niri", "import"))), "needs Xvfb, niri and ImageMagick's import")
class WaylandTest(Stopped, clip.NiriBase):
    stopped = "niri"

    def test_rootless(self):
        self.goes_on("--rootless")

    def test_screen_while_it_changes(self):
        self.goes_on("--screen", moves_before=True)

    def test_rootless_while_it_changes(self):
        self.goes_on("--rootless", moves_before=True)


    def test_an_end_before_the_start_is_explained(self):
        with self.assertRaisesRegex(AssertionError, r"(?s)before it was ready: exit code 125.*niri's log:\n.*\w"):
            self.start("--no-such-option")


class XwaylandTest(X11Test, clip.NiriBase):
    """What SDL chooses on niri, see test_clipboard."""

    driver = "x11"
    stopped = "Xwayland"


class XEvent(ctypes.Union):
    """of CreateNotify, DestroyNotify and MapNotify what all three have, and the
    size, which only the first has"""

    class Window(ctypes.Structure):
        _fields_ = [("type", ctypes.c_int), ("serial", ctypes.c_ulong), ("sent", ctypes.c_int),
                    ("display", ctypes.c_void_p), ("parent", ctypes.c_ulong), ("window", ctypes.c_ulong),
                    ("x", ctypes.c_int), ("y", ctypes.c_int), ("width", ctypes.c_int), ("height", ctypes.c_int)]
    _fields_ = [("window", Window), ("room", ctypes.c_long * 24)]


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "import"))) and ctypes.util.find_library("X11"),
                     "needs Xvfb, libX11 and ImageMagick's import")
class NewWindowTest(clip.Base):
    """SDL makes a window a second time for a renderer that uses OpenGL.  The
    first one must never be seen: it flickers, and who has found it by its title
    has a window that is gone.  Where SDL makes only one (no OpenGL,
    SDL_FRAMEBUFFER_ACCELERATION=0), there is nothing to test."""

    start, lines_to, screen = Stopped.start, Stopped.lines_to, Stopped.screen

    def shown_once(self, *options, deed):
        x = ctypes.CDLL(ctypes.util.find_library("X11"))
        x.XOpenDisplay.restype = ctypes.c_void_p
        x.XDefaultRootWindow.restype = ctypes.c_ulong
        display = ctypes.c_void_p(x.XOpenDisplay(self.display.encode()))
        self.assertTrue(display)
        self.addCleanup(x.XCloseDisplay, display)
        x.XSelectInput(display, ctypes.c_ulong(x.XDefaultRootWindow(display)), ctypes.c_long(1 << 19))    # SubstructureNotify
        x.XSync(display, 0)
        self.start(*options, deed=deed)
        made, shown, gone, event = [], [], [], XEvent()

        def look():
            x.XSync(display, 0)
            while x.XPending(display):
                x.XNextEvent(display, ctypes.byref(event))
                window = event.window
                if window.type == 16 and window.width > 100:    # CreateNotify; SDL tries OpenGL with a small one
                    made.append(window.window)
                elif window.type == 17:                         # DestroyNotify
                    self.assertNotIn(window.window, shown, "a window was shown and went away")
                    gone.append(window.window)
                elif window.type == 19:                         # MapNotify
                    shown.append(window.window)
        # Only the renderer that stays draws a picture, on a screen that is
        # black before: then SDL makes no other window, however long it took.
        end = time.monotonic() + 60
        while not any(self.screen()) and time.monotonic() < end:
            look()
            time.sleep(0.05)
        self.assertTrue(any(self.screen()), "no picture")
        look()
        self.assertEqual(len(shown), 1)
        if not set(made) & set(gone):
            self.skipTest("SDL makes a window only once here: no OpenGL renderer")

    def test_window(self):
        self.shown_once("--rootless", deed="moving")

    def test_own_screen(self):
        self.shown_once("--rootless", deed="screen")

    def test_one_window_for_all(self):
        self.shown_once(deed="moving")          # the default


def extension(server, name):
    """The number of an extension's requests on the X server at the socket `server`"""
    with socket.socket(socket.AF_UNIX) as x, x.makefile("rb") as answers:
        x.connect(server)
        x.sendall(struct.pack("<BxHHHHxx", ord("l"), 11, 0, 0, 0))
        head = answers.read(8)
        answers.read(4 * int.from_bytes(head[6:8], "little"))
        x.sendall(struct.pack("<BxHHxx", 98, 2 + (len(name) + 3) // 4, len(name)) + name.ljust(len(name) + 3 & ~3, b"\0"))
        return answers.read(32)[9]


class Detour(threading.Thread):
    """A way to the X server `display` on which an answer takes 2 * delay, from the
    first thing that a client sends after the answer before.  What the server and this
    program need is part of that time, so a machine that is a little busy changes
    nothing.  `busy` is for how long lxa was at its pictures: for each one it asks
    ANSWERS times, the last time with the picture.  From the first question to the last
    answer it is what lxa counts itself, also when it had to wait for a processor.
    Should it ask more often, the rest does not count.
    A second limit: time that lxa itself wastes between that question and that answer
    counts, too, because from here it looks as if it waited for a processor."""

    ANSWERS = 3

    def __init__(self, display, delay):
        super().__init__(daemon=True)
        self.server = "/tmp/.X11-unix/X" + display[1:]
        self.delay = delay
        self.passed = 0                 # bytes
        self.pictures = 0               # that the clients have sent
        self.busy = 0                   # seconds
        self.shm = extension(self.server, b"MIT-SHM")
        self.listener = socket.socket()
        for n in range(200, 1000):
            try:
                self.listener.bind(("127.0.0.1", 6000 + n))
                break
            except OSError:
                pass
        self.listener.listen()
        self.display = "127.0.0.1:%d" % n
        self.start()

    def run(self):
        while True:
            try:
                client = self.listener.accept()[0]
            except OSError:             # closed
                return
            client.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            server = socket.socket(socket.AF_UNIX)
            server.connect(self.server)
            asked = [None, 0]           # since when an answer is awaited, and how many pictures there were then
            questions = collections.deque(maxlen=self.ANSWERS)  # when the last ones were asked
            for ends in ((client, server), (server, client)):
                on_the_way = queue.SimpleQueue()
                threading.Thread(target=self.take, args=(ends[0], on_the_way, ends[0] is client, asked, questions), daemon=True).start()
                threading.Thread(target=self.bring, args=(on_the_way, ends[1]), daemon=True).start()

    def count(self, data, begun):
        """Counts the requests with a picture in what a client sends -> (the
        rest, a request that is not complete, and whether the connection's
        greeting is over)"""
        while len(data) >= 12 or begun and len(data) >= 8:
            if begun:
                size = 4 * (int.from_bytes(data[2:4], "little") or int.from_bytes(data[4:8], "little"))
            else:
                size = 12 + sum(int.from_bytes(data[n:n + 2], "little") + 3 & ~3 for n in (6, 8))
            if len(data) < size:
                break
            # PutImage, or ShmPutImage of the extension MIT-SHM
            self.pictures += begun and (data[0] == 72 or data[0] == self.shm and data[1] == 3)
            data, begun = data[size:], True
        return data, begun

    def take(self, source, on_the_way, client, asked, questions):
        rest, begun, data = b"", False, True
        while data:
            try:
                data = source.recv(1 << 20)
            except OSError:
                data = b""
            self.passed += len(data)
            begin = picture_since = None
            if client:
                if not asked[0]:
                    asked[:] = time.monotonic(), self.pictures
                    questions.append(asked[0])
                rest, begun = self.count(rest + data, begun)
            elif asked[0]:
                begin, asked[0] = asked[0], None
                if self.pictures > asked[1]:
                    picture_since = questions[0]
            on_the_way.put((begin, picture_since, data))

    def bring(self, on_the_way, target):
        data = True
        while data:
            begin, picture_since, data = on_the_way.get()
            if begin:
                time.sleep(max(0, begin + 2 * self.delay - time.monotonic()))
            try:
                target.sendall(data) if data else target.shutdown(socket.SHUT_WR)
            except OSError:
                return
            if picture_since:
                self.busy += time.monotonic() - picture_since


@unittest.skipIf(os.environ.get("PRESENT_APART"), "runs apart, as cli_present_slow")
class SlowServerTest(X11Test):
    """An answer takes 18 ms unless the test says otherwise: longer than lxa
    waits, shorter than a frame.  With test_screen() the last one is old when
    the server stops."""

    def start_display(self):
        super().start_display()
        self.way = Detour(self.display, 0.009)
        self.addCleanup(self.way.listener.close)
        self.shown = {"DISPLAY": self.way.display}

    def stop(self):
        """not while lxa still opens its window, which takes many answers"""
        end = time.monotonic() + 30
        before = None
        while before != self.way.passed and time.monotonic() < end:
            before = self.way.passed
            time.sleep(1)
        super().stop()

    def look(self):
        """What the two windows show.  The host's window of an Amiga window
        begins at the top of the screen, so the lower one is behind the upper."""
        screen = self.screen()
        width = len(screen) // 3 // 600
        return [screen[(y * width + 100) * 3:][:3] for y in (45, 165)]

    def test_every_window_gets_its_pictures(self):
        self.start("--rootless", deed="moving2")
        seen = self.look()
        changes = [0, 0]
        end = time.monotonic() + 60
        while max(changes) < 40 and time.monotonic() < end:
            now = self.look()
            changes = [n + (a != b) for n, a, b in zip(changes, seen, now)]
            seen = now
        self.assertGreaterEqual(min(changes), 15, changes)
        self.lxa_ends()

    def shows_everything(self, deed, delay):
        """Both windows get a picture in every frame, first without a delay on
        the way, then with it.  The program tells when it has drawn 50 times.
        On a busy machine that may take longer than 50 frames, and lxa shows both
        windows in each of them, whether they have changed or not: so what counts
        is the share of the pictures for that time, not how many there are.
        A busy machine also makes the pictures take longer, and lxa leaves some out
        then, as it should, and for up to 20 s more.  So three good seconds in a row
        are enough: an lxa that goes back and forth has no more than two.  It is lxa's
        fault when pictures are missing
        - although the others did not take the half of the time that is theirs then
          (0.43 and more of it was measured), three seconds in a row, on whatever machine; or
        - in 25 s in which all pictures of a frame would have taken less than 0.7 of it.
        Otherwise the machine is too busy to say anything."""
        self.way.delay = 0
        self.start("--rootless", deed=deed)
        lines = 0

        def second():
            """the share of the pictures, and the part of the time that they took"""
            nonlocal lines
            pictures, busy, since = self.way.pictures, self.way.busy, time.monotonic()
            lines += 50
            self.lines_to(str(lines))
            took = time.monotonic() - since
            return (self.way.pictures - pictures) / (2 * max(50, took * 50)), (self.way.busy - busy) / max(1, took)

        def shows_all(seconds):
            second()                    # the one that has begun already
            good = idle = 0
            calm_since = None
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                begin = time.monotonic()
                share, spent = second()
                good = good + 1 if share >= 0.9 else 0
                if good == 3:
                    return
                idle = idle + 1 if not good and spent < 0.35 else 0
                calm_since = (calm_since or begin) if spent < 0.7 * share else None
                if idle == 3 or calm_since and time.monotonic() - calm_since > 25:
                    self.fail("%.2f of the pictures, which took %.2f of the time" % (share, spent))
            self.skipTest("the machine is too busy: %.2f of the pictures took %.2f of the time" % (share, spent))
        shows_all(30)
        self.way.delay = delay
        shows_all(45)
        self.lxa_ends()

    def test_a_short_way_costs_no_picture(self):
        """An answer takes 1.3 ms, the pictures of both windows about half a frame."""
        self.shows_everything("moving2", 0.00065)

    def test_a_program_that_never_waits_loses_no_picture(self):
        """An answer takes 1.5 ms, the pictures of both windows more than half a frame."""
        self.shows_everything("polling2", 0.00075)


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(shutil.which("Xvfb"), "needs Xvfb")
class AbandonedTest(clip.Base):
    def test_nothing_stays(self):
        """when the test's Python is killed while the server is stopped"""
        run = ("import os, time, unittest, guard, test_present\n"
               "class Test(test_present.X11Test):\n"
               "    def test_screen(self):\n"
               "        self.start('--screen')\n"
               "        self.stop()\n"
               "        print(self.home, self.dir, self.host_pid, self.lxa.pid, flush=True)\n"
               "        time.sleep(1000)\n"
               "unittest.main(argv=['', 'Test.test_screen'])\n")
        python = subprocess.Popen([sys.executable, "-c", run], cwd=os.path.dirname(os.path.abspath(__file__)),
                                  env={**self.env, "LXA_BUILD": clip.BUILD}, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE)
        self.ends(python)
        self.assertTrue(select.select([python.stdout], [], [], 60)[0])
        home, folder, server, lxa = python.stdout.readline().decode().split()
        # SIGSTOP is sent, but the process may be about to stop still
        self.until("T", lambda: guard.stat(int(server))[0], 20)
        python.kill()
        self.until([], lambda: [p for p in (home, folder, "/proc/" + server, "/proc/" + lxa) if os.path.exists(p)], 20)


if __name__ == "__main__":
    unittest.main()
