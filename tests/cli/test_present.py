"""Amiga programs go on while the host does not take lxa's pictures, because the
compositor or the X server is busy: here it is stopped (SIGSTOP), so nothing
depends on how fast the machine is.  The real lxa on private displays, as in
test_clipboard."""

import os
import pty
import select
import shutil
import signal
import subprocess
import time
import unittest

import test_clipboard as clip

TOOL = os.path.join(clip.BUILD, "target", "samples", "Samples", "Tests", "Cli", "clitool")
READY = os.path.exists(clip.LXA) and os.path.exists(TOOL)
BLUE = bytes((102, 136, 187))           # pen 3 of the Workbench
FRAMES = [str(n) for n in range(10, 101, 10)]


def processes_below(pid):
    """the processes that this one has started, and theirs: name -> pid"""
    found = {}
    for child in subprocess.run(["pgrep", "-P", str(pid)], capture_output=True, text=True).stdout.split():
        with open("/proc/%s/comm" % child) as f:
            found[f.read().strip()] = int(child)
        found.update(processes_below(child))
    return found


class Stopped:
    """the tests; the classes below say on which display"""

    stopped = None                      # the name of the process

    def start(self, *options):
        shutil.copy(TOOL, self.dir)
        self.terminal, inside = pty.openpty()       # so each line comes at once
        self.addCleanup(os.close, self.terminal)
        self.lxa = subprocess.Popen([clip.LXA, *options, "clitool", "moving"], cwd=self.dir, stdin=subprocess.DEVNULL,
                                    env={**self.env, **self.shown, "LXA_CLIPBOARD": "0"}, stdout=inside)
        os.close(inside)
        self.addCleanup(self.lxa.wait)
        self.addCleanup(self.lxa.kill)
        self.unread = ""
        self.assertEqual(self.lines_to("ready"), [])
        time.sleep(1)                   # for what comes with a new window
        self.host_pid = processes_below(os.getpid())[self.stopped]

    def lines_to(self, last):
        """what the program prints before this line"""
        while last + "\n" not in self.unread:
            self.assertTrue(select.select([self.terminal], [], [], 20)[0],
                            "lxa stands still: no '%s' after %r" % (last, self.unread))
            self.unread += os.read(self.terminal, 65536).decode().replace("\r", "")
        lines, self.unread = self.unread.split(last + "\n", 1)
        return lines.split()

    def stop(self):
        self.addCleanup(os.kill, self.host_pid, signal.SIGCONT)
        os.kill(self.host_pid, signal.SIGSTOP)

    def shows_the_last_picture(self):
        screen = subprocess.run(["import", "-silent", "-window", "root", "-depth", "8", "rgb:-"],
                                env={**self.env, "DISPLAY": self.display}, capture_output=True, check=True, timeout=20).stdout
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
        self.lxa.send_signal(signal.SIGINT)
        self.assertEqual(self.lxa.wait(20), 0)

    def test_screen(self):
        self.goes_on("--screen")


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "import", "pgrep"))), "needs Xvfb, ImageMagick's import and pgrep")
class X11Test(Stopped, clip.Base):
    """Only between two pictures: a server that stops while one is on its way
    still holds lxa up.  So not with --rootless, which shows its windows with
    every frame."""

    stopped = "Xvfb"


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "niri", "import", "pgrep"))),
                     "needs Xvfb, niri, ImageMagick's import and pgrep")
class WaylandTest(Stopped, clip.NiriBase):
    stopped = "niri"

    def test_rootless(self):
        self.goes_on("--rootless")

    def test_screen_while_it_changes(self):
        self.goes_on("--screen", moves_before=True)

    def test_rootless_while_it_changes(self):
        self.goes_on("--rootless", moves_before=True)


class XwaylandTest(X11Test, clip.NiriBase):
    """What SDL chooses on niri, see test_clipboard."""

    driver = "x11"
    stopped = "Xwayland"


if __name__ == "__main__":
    unittest.main()
