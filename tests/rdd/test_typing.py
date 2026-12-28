"""The scenario step `type` (Task S15): a key every 5 frames on both sides;
`burst` types on lxa as fast as the program takes the keys."""
import os
import re
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import backend_lxa, scenario  # noqa: E402

TEXT = "Hallo lxa\\nWelt\\n"
KEYS = 15


class TypingTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="lxa-typing-")
        self.addCleanup(tmp.cleanup)
        self.dir = tmp.name

    def scenario(self, step):
        path = os.path.join(self.dir, "t.yaml")
        with open(path, "w") as f:
            f.write("app: {sample: Tests/Console/typing, args: ms}\nsteps:\n  - launch\n"
                    "  - wait_output: Waiting for keys\n  - type: %s\n  - frames: 50\n"
                    "  - snapshot: {name: end, screen: false}\n" % step)
        return scenario.Scenario(path)

    def keys(self, step):
        """[(ms since the key before, ms held)]"""
        out = os.path.join(self.dir, "out")
        result = backend_lxa.run(self.scenario(step), out)
        self.assertTrue(result["ok"], result)
        with open(os.path.join(out, "end", "stdout.txt"), encoding="latin-1") as f:
            times = re.findall(r"after (\d+) ms, held (\d+) ms", f.read())
        self.assertEqual(len(times), KEYS)
        return [(int(a), int(b)) for a, b in times]

    def test_five_frames_a_key(self):
        for after, held in self.keys('"%s"' % TEXT)[1:]:
            self.assertAlmostEqual(after, 100, delta=2)
            self.assertAlmostEqual(held, 40, delta=2)

    def test_burst(self):
        for after, _ in self.keys('{text: "%s", burst: "tests fast typing"}' % TEXT)[1:]:
            self.assertLessEqual(after, 20)

    def test_burst_says_why(self):
        for bad in ("true", '""', "1"):
            with self.subTest(bad), self.assertRaises(scenario.ScenarioError):
                self.scenario('{text: x, burst: %s}' % bad)

    def test_unknown_option(self):
        with self.assertRaises(scenario.ScenarioError):
            self.scenario("{text: x, bursts: why}")


if __name__ == "__main__":
    unittest.main()
