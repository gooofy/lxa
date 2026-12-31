"""pylxa hands out the mouse pointer that lxa shows (pointer_gtest looks closer)."""
import os
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd.pylxa import POINTER_DEFAULT, POINTER_WINDOW, Lxa  # noqa: E402


class Pointer(unittest.TestCase):
    def test_a_program_sets_one(self):
        with Lxa() as lxa:
            self.assertIsNone(lxa.pointer())
            lxa.run("SYS:Tests/Cli/pointertool", "own")
            self.assertTrue(lxa.wait_windows(1, 10000))
            p = lxa.pointer()
            self.assertEqual((p.kind, p.width, p.height), (POINTER_DEFAULT, 16, 16))
            lxa.frames(40)
            p = lxa.pointer()
            self.assertEqual((p.kind, p.left, p.top, p.pixel_width, p.pixel_height), (POINTER_WINDOW, -16, -8, 2, 1))
            self.assertEqual((p.at(0, 0), p.at(8, 15)), (1, 3))
            self.assertEqual(p.colors[1], 0xee4444)


if __name__ == "__main__":
    unittest.main()
