"""The host's keyboard with the Amiga keys chosen in config.ini [keyboard]: the
real lxa on private displays (as test_clipboard) whose keyboard has the xkb
options compose:ralt and ctrl:nocaps.  Keys are sent by keycode: given the name
of a right modifier key, xdotool presses the left one with it."""

import json
import os
import pty
import select
import shutil
import subprocess
import time
import unittest

import test_clipboard as clip

SAMPLES = os.path.join(clip.BUILD, "target", "samples", "Samples")
CAPS, LCTRL, RCTRL, RALT = 66, 37, 105, 108         # X keycodes
ESC, QUOTE, C, E, O, Q, S, F5, BACKSLASH = "Escape", 48, 54, 26, 32, 24, 39, 71, 51
READY_MENU = "Select Quit from the Project menu to exit."
TOOL = os.path.join(SAMPLES, "Tests", "Cli", "clitool")
READY = all(map(os.path.exists, (clip.LXA, clip.TOOL, TOOL)))


class Keys:
    """the tests; the classes below say on which display"""

    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        with open(os.path.join(cls.home, ".lxa", "config.ini"), "a") as f:
            f.write("\n[keyboard]\nright_amiga = ralt\n")

    def xdotool(self, *args):
        p = subprocess.run(["xdotool", *map(str, args)], env={**self.env, "DISPLAY": self.display}, capture_output=True, text=True)
        if p.returncode:
            code = self.lxa.poll()
            self.fail("xdotool %s: %s\nlxa %s" % (" ".join(map(str, args)), p.stderr.strip(),
                                                 "is running" if code is None else "has ended with %d" % code))
        return p.stdout

    def press(self, *keys):
        """the first ones held while the last is pressed"""
        for key in keys:
            self.xdotool("keydown", key)
            time.sleep(0.05)
        for key in reversed(keys):
            self.xdotool("keyup", key)
            time.sleep(0.05)

    def play(self, program, *args, title, ready, keys):
        """what the program prints after the line that says it is ready; the last
        of the keys ends it.  Its output is a terminal: so each line comes at once."""
        shutil.copy(program, self.dir)
        terminal, inside = pty.openpty()
        self.addCleanup(os.close, terminal)
        self.lxa = subprocess.Popen([clip.LXA, os.path.basename(program), *args], cwd=self.dir, stdin=subprocess.DEVNULL,
                                    env={**self.env, **self.shown, "LXA_CLIPBOARD": "0"}, stdout=inside)
        os.close(inside)
        self.ends(self.lxa)
        started = time.monotonic()
        starting = self.focus(title) - started
        out = self.read(terminal, 15, ready)
        for k in keys:
            k() if callable(k) else self.press(*k)
        # how long lxa needed for its window tells how busy the machine is
        out += self.read(terminal, max(10, 10 * starting))
        return out.partition(ready + "\n")[2].splitlines()

    def read(self, terminal, seconds, last=None):
        """what comes up to the line `last`, or up to the end"""
        end = time.monotonic() + seconds
        out = ""
        while last is None or last + "\n" not in out:
            if not select.select([terminal], [], [], max(0, end - time.monotonic()))[0]:
                self.fail("%s did not come within %.0f s, only %r" % (last or "the end", seconds, out))
            try:
                out += os.read(terminal, 65536).decode().replace("\r", "")
            except OSError:             # lxa has ended
                self.assertIsNone(last, out)
                break
        return out

    def focus(self, title):
        """gives the window with this title the keyboard; when it was there"""
        end = time.monotonic() + 15
        while time.monotonic() < end:
            windows = subprocess.run(["xdotool", "search", "--onlyvisible", "--name", title], capture_output=True, text=True,
                                     env={**self.env, "DISPLAY": self.display}).stdout.split()
            if windows:
                seen = time.monotonic()
                time.sleep(1)
                self.xdotool("windowfocus", windows[-1])
                time.sleep(0.5)
                return seen
            time.sleep(0.2)
        self.fail("no window")

    def test_menu_shortcut(self):
        out = self.play(os.path.join(SAMPLES, "MenuLayout"), title="Menu", ready=READY_MENU, keys=[(RCTRL, O), (RALT, S), (RALT, Q)])
        self.assertEqual([line.split("Selected ")[1] for line in out if "MENUPICK" in line], ["Save", "Quit"])

    def test_keys_the_host_has_other_plans_for(self):
        """A compose sequence is keys like any others, and Caps Lock is Ctrl."""
        out = self.play(TOOL, "keys", title="keys", ready="ready", keys=[(RALT,), (QUOTE,), (E,), (CAPS, C), (LCTRL, C), (ESC,)])
        self.assertEqual(out, ["67 80", "E7 00", "2A 00", "AA 00", "12 00", "92 00", "63 08", "33 08", "B3 08", "E3 00",
                               "63 08", "33 08", "B3 08", "E3 00", "45 00", "C5 00"])

    def test_the_end_of_a_console_window_that_waits(self):
        """CON:.../WAIT: Ctrl-\\ closes it, and lxa ends with the last program's code"""
        def goes_on():
            time.sleep(1.5)
            self.assertIsNone(self.lxa.poll())

        self.play(TOOL, "window-stays", title="stays", ready="ready", keys=[goes_on, (C,), goes_on, (LCTRL, BACKSLASH)])
        self.assertEqual(self.lxa.wait(10), 3)

    def test_hotkey_of_a_commodity_left_running(self):
        """started with Run from a script that has ended since"""
        shutil.copy(TOOL, self.dir)
        with open(os.path.join(self.dir, "script"), "w") as f:
            f.write("Run >NIL: clitool hotkey screen >CWD:out\n")
        self.lxa = subprocess.Popen([clip.LXA, "--screen", "C:Execute", "script"], cwd=self.dir, stdin=subprocess.DEVNULL,
                                    env={**self.env, **self.shown, "LXA_CLIPBOARD": "0"})
        self.ends(self.lxa)
        self.focus("Workbench")
        time.sleep(1.5)
        self.assertIsNone(self.lxa.poll())
        self.press(F5)
        self.assertEqual(self.lxa.wait(20), 0)
        with open(os.path.join(self.dir, "out")) as f:
            self.assertEqual(f.read(), "ready\nhotkey\n")


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "xdotool", "setxkbmap", "xkbcomp"))), "needs Xvfb, xdotool and xkbcomp")
class X11Test(Keys, clip.Base):
    def start_display(self):
        super().start_display()
        env = {**self.env, "DISPLAY": self.display}
        keymap = subprocess.run(["setxkbmap", "-rules", "evdev", "-model", "pc105", "-layout", "us", "-option", "compose:ralt",
                                 "-option", "ctrl:nocaps", "-print"], env=env, check=True, capture_output=True).stdout
        for keyboard in ([], ["-i", "5"]):              # 5: the one XTEST types on
            subprocess.run(["xkbcomp", "-w0", *keyboard, "-", self.display], input=keymap, env=env, check=True)

    def test_released_in_another_window(self):
        def elsewhere():
            window = self.xdotool("getwindowfocus").strip()
            self.xdotool("keydown", RALT)
            time.sleep(0.2)
            self.xdotool("windowfocus", self.xdotool("search", "--maxdepth", 0, "").split()[0])     # the root window
            time.sleep(0.2)
            self.xdotool("keyup", RALT)
            self.xdotool("windowfocus", window)
            time.sleep(0.2)
        out = self.play(TOOL, "keys", title="keys", ready="ready", keys=[elsewhere, (C,), (ESC,)])
        self.assertEqual(out, ["67 80", "E7 00", "33 00", "B3 00", "45 00", "C5 00"])


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "xdotool", "niri"))), "needs Xvfb, xdotool and niri")
class WaylandTest(Keys, clip.NiriBase):
    config = 'input {\n keyboard {\n xkb {\n layout "us"\n options "compose:ralt,ctrl:nocaps"\n }\n }\n}\n'

    def focus(self, title):
        """niri's window gets the keyboard from the X server, and lxa's from niri:
        keys that are typed before that are lost"""
        super().focus("niri")
        end = time.monotonic() + 15
        while time.monotonic() < end:
            window = json.loads(subprocess.run(["niri", "msg", "--json", "focused-window"], env={**self.env, **self.host},
                                               check=True, capture_output=True, timeout=10).stdout)
            if window and title in (window["title"] or ""):
                seen = time.monotonic()
                time.sleep(0.5)
                return seen
            time.sleep(0.2)
        self.fail("lxa's window does not get the keyboard")


class XwaylandTest(WaylandTest):
    """What SDL chooses on niri, see test_clipboard."""

    driver = "x11"


if __name__ == "__main__":
    unittest.main()
