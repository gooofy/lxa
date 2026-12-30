"""The lxa program's display options and its log (Phase 281)."""
import os
import shutil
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
SAMPLES = os.path.join(BUILD, "target", "samples", "Samples")

ONE_WINDOW = "host window for the screen"
ROOTLESS = "Rootless mode enabled"


@unittest.skipUnless(os.path.exists(LXA) and os.path.exists(os.path.join(SAMPLES, "CloneScreen")), "lxa is not built")
class OptionsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="test-options-")
        self.addCleanup(shutil.rmtree, self.tmp)

    def run_lxa(self, *options, rootless_mode=None):
        """lxa.log of a run of CloneScreen: a screen with a title, for a few seconds"""
        config = os.path.join(self.tmp, "config.ini")
        with open(config, "w") as f:
            f.write("[drives]\nSYS = %s\n[display]\n" % SAMPLES)
            if rootless_mode:
                f.write("rootless_mode = %s\n" % rootless_mode)
        env = hostenv.private(self.tmp, LXA_PREFIX=self.tmp, LXA_AUDIO="0", LXA_CLIPBOARD="0",
                   LXA_WORKBENCH="640x256x4", SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
        r = subprocess.run([LXA, "-c", config, "-r", ROM, "--deterministic", *options, "SYS:CloneScreen"],
                           cwd=self.tmp, env=env, stdin=subprocess.DEVNULL, capture_output=True, text=True,
                           errors="replace", timeout=60)
        self.assertEqual(r.returncode, 0, r.stdout[-500:] + r.stderr[-500:])
        with open(os.path.join(self.tmp, "lxa.log"), errors="replace") as f:
            return f.read()

    def test_display_options_go_before_the_config_file(self):
        for options, mode, one in (((), None, True), ((), "true", False), ((), "false", True),
                                   (("--screen",), "true", True), (("--rootless",), None, False),
                                   (("--rootless",), "false", False), (("--rootless", "--screen"), "true", True)):
            log = self.run_lxa(*options, rootless_mode=mode)
            self.assertEqual((ONE_WINDOW in log, ROOTLESS in log), (one, not one), (options, mode))

    def test_help_names_them(self):
        text = subprocess.run([LXA, "--help"], capture_output=True, text=True, timeout=60).stdout
        self.assertIn("--screen ", text)
        self.assertIn("--rootless ", text)

    def test_text_output_is_not_logged(self):
        log = self.run_lxa("--screen")
        self.assertNotIn("OpenFont()", log)
        self.assertNotIn("TEXT_HOOK", log)


if __name__ == "__main__":
    unittest.main()
