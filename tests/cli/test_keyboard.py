"""The host's keyboard with the Amiga keys chosen in config.ini [keyboard]: the
real lxa on private displays (as test_clipboard) whose keyboard has the xkb
options compose:ralt and ctrl:nocaps.  Keys are sent by keycode: given the name
of a right modifier key, xdotool presses the left one with it."""

import os
import shutil
import subprocess
import time
import unittest

import test_clipboard as clip

SAMPLES = os.path.join(clip.BUILD, "target", "samples", "Samples")
CAPS, LCTRL, RCTRL, RALT = 66, 37, 105, 108         # X keycodes
ESC, QUOTE, C, E, O, Q, S = "Escape", 48, 54, 26, 32, 24, 39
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
        return subprocess.run(["xdotool", *map(str, args)], env={**self.env, "DISPLAY": self.display}, check=True,
                              capture_output=True, text=True).stdout

    def press(self, *keys):
        """the first ones held while the last is pressed"""
        for key in keys:
            self.xdotool("keydown", key)
            time.sleep(0.05)
        for key in reversed(keys):
            self.xdotool("keyup", key)
            time.sleep(0.05)

    def play(self, program, *args, title, keys):
        """what the program prints; the last of the keys ends it"""
        shutil.copy(program, self.dir)
        lxa = subprocess.Popen([clip.LXA, os.path.basename(program), *args], cwd=self.dir, stdin=subprocess.DEVNULL,
                               env={**self.env, **self.shown, "LXA_CLIPBOARD": "0"}, stdout=subprocess.PIPE, text=True)
        self.addCleanup(lxa.communicate)
        self.addCleanup(lxa.kill)
        self.focus(title)
        for k in keys:
            k() if callable(k) else self.press(*k)
        return lxa.communicate(timeout=10)[0].splitlines()

    def focus(self, title):
        end = time.monotonic() + 15
        while time.monotonic() < end:
            windows = subprocess.run(["xdotool", "search", "--onlyvisible", "--name", title], capture_output=True, text=True,
                                     env={**self.env, "DISPLAY": self.display}).stdout.split()
            if windows:
                time.sleep(1)
                self.xdotool("windowfocus", windows[-1])
                time.sleep(0.5)
                return
            time.sleep(0.2)
        self.fail("no window")

    def test_menu_shortcut(self):
        out = self.play(os.path.join(SAMPLES, "MenuLayout"), title="Menu", keys=[(RCTRL, O), (RALT, S), (RALT, Q)])
        self.assertEqual([line.split("Selected ")[1] for line in out if "MENUPICK" in line], ["Save", "Quit"])

    def test_keys_the_host_has_other_plans_for(self):
        """A compose sequence is keys like any others, and Caps Lock is Ctrl."""
        out = self.play(TOOL, "keys", title="keys", keys=[(RALT,), (QUOTE,), (E,), (CAPS, C), (LCTRL, C), (ESC,)])
        self.assertEqual(out, ["67 80", "E7 00", "2A 00", "AA 00", "12 00", "92 00", "63 08", "33 08", "B3 08", "E3 00",
                               "63 08", "33 08", "B3 08", "E3 00", "45 00", "C5 00"])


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
        out = self.play(TOOL, "keys", title="keys", keys=[elsewhere, (C,), (ESC,)])
        self.assertEqual(out, ["67 80", "E7 00", "33 00", "B3 00", "45 00", "C5 00"])


@unittest.skipUnless(READY, "lxa is not built")
@unittest.skipUnless(all(map(shutil.which, ("Xvfb", "xdotool", "niri"))), "needs Xvfb, xdotool and niri")
class WaylandTest(Keys, clip.NiriBase):
    config = 'input {\n keyboard {\n xkb {\n layout "us"\n options "compose:ralt,ctrl:nocaps"\n }\n }\n}\n'

    def focus(self, title):
        time.sleep(3)
        super().focus("niri")


class XwaylandTest(WaylandTest):
    """What SDL chooses on niri, see test_clipboard."""

    driver = "x11"


if __name__ == "__main__":
    unittest.main()
