"""The screen mode of the Workbench of the lxa program: its default, the option,
the configuration and the preferences of the Amiga side."""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tests", "cli"))
import hostenv  # noqa: E402

BUILD = os.environ.get("LXA_BUILD", os.path.join(ROOT, "build"))
LXA = os.path.join(BUILD, "host", "bin", "lxa")
ROM = os.path.join(BUILD, "target", "rom", "lxa.rom")
SYS = os.path.join(BUILD, "target", "sys")
# prints the Workbench's size, mode and depth, and those of a screen like it
SHOW = os.path.join(BUILD, "target", "samples", "Samples", "Tests", "Intuition", "WBMode")

LACED = "640x512x3 0x00029004"
# opens no screen and no window
QUIET = os.path.join(SYS, "C", "Version")

OLD = "640x256x2 0x00029000"


def screenmode_prefs(display_id, width, height, depth):
    data = bytes(16) + struct.pack(">IhhHH", display_id, width, height, depth, 1)
    body = b"PREFPRHD" + struct.pack(">I", 6) + bytes(6) + b"SCRM" + struct.pack(">I", len(data)) + data
    return b"FORM" + struct.pack(">I", len(body)) + body


@unittest.skipUnless(os.path.exists(LXA) and os.path.exists(SHOW), "lxa is not built")
class WorkbenchModeTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="test-workbench-")
        self.addCleanup(shutil.rmtree, self.tmp)
        self.env_drawer = os.path.join(self.tmp, "env")
        os.makedirs(os.path.join(self.env_drawer, "Sys"))

    def run_lxa(self, *options, display=None, env=None, program=SHOW):
        config = os.path.join(self.tmp, "config.ini")
        with open(config, "w") as f:
            f.write("[drives]\nSYS = %s\n[assigns]\nENV = %s\n" % (SYS, self.env_drawer))
            if display:
                f.write("[display]\n%s\n" % display)
        environment = hostenv.private(self.tmp, LXA_PREFIX=self.tmp, LXA_AUDIO="0", LXA_CLIPBOARD="0",
                           SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
        environment.update(env or {})
        r = subprocess.run([LXA, "-c", config, "-r", ROM, "--deterministic", *options, program], cwd=self.tmp,
                           env=environment, stdin=subprocess.DEVNULL, capture_output=True, text=True,
                           errors="replace", timeout=60)
        self.assertEqual(r.returncode, 0, r.stdout[-500:] + r.stderr[-500:])
        return r.stdout, r.stderr

    def check(self, mode, *options, message=None, **more):
        out, err = self.run_lxa(*options, **more)
        self.assertEqual(out, "Workbench %s\nlike it %s\n" % (mode, mode), (options, more))
        if message:
            self.assertIn(message, err)
        else:
            self.assertEqual(err, "")

    def prefs(self, *mode):
        with open(os.path.join(self.env_drawer, "Sys", "screenmode.prefs"), "wb") as f:
            f.write(screenmode_prefs(*mode))

    def test_the_default_is_laced(self):
        self.check(LACED)
        self.check(LACED, display="rootless_mode = false")
        self.check(LACED, "--rtg")

    def test_option_configuration_and_environment(self):
        self.check(OLD, "--workbench", "640x256x4")
        self.check(OLD, "--workbench=640x256x4", display="workbench = 640x512x16")
        self.check("640x512x4 0x00029004", display="workbench = 640x512x16")
        self.check(OLD, env={"LXA_WORKBENCH": "640x256x4"})

    def test_a_mode_of_the_graphics_board(self):
        self.check("800x600x8 0x50041000", "--rtg", "--workbench", "800x600")
        self.check("1024x768x8 0x50051000", "--rtg", display="workbench = 1024x768x256")

    def test_nonsense_leaves_the_default(self):
        self.check(LACED, "--workbench", "large", message="--workbench: 'large' is not WIDTHxHEIGHT")
        self.check(LACED, display="workbench = 640x512x7",
                   message="config.ini [display] workbench: '640x512x7' has a number of colours")
        self.check(LACED, display="workbench = 800x600", message="needs --rtg")

    def test_a_setting_for_the_board_is_reported_when_the_workbench_opens(self):
        """programs without a window, such as compilers, have nothing to do with it"""
        for more in ({"display": "workbench = 800x600"}, {"env": {"LXA_WORKBENCH": "800x600"}}):
            self.assertEqual(self.run_lxa(program=QUIET, **more)[1], "")
            out, err = self.run_lxa(**more)
            self.assertEqual(err.count("needs --rtg"), 1, err)
        self.assertIn("needs --rtg", self.run_lxa("--workbench", "800x600", program=QUIET)[1])

    def test_the_amiga_preferences_go_before_the_default_only(self):
        self.prefs(0x29000, 640, 256, 2)
        self.check(OLD)
        self.check("640x512x4 0x00029004", "--workbench", "640x512x16")
        self.check("640x512x4 0x00029004", display="workbench = 640x512x16")
        self.check(OLD, "--workbench", "large", message="is ignored")


if __name__ == "__main__":
    unittest.main()
