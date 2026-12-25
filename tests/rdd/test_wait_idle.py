"""The scenario step `wait_idle` on lxa (Phase 281): the rule of lxaprobe's
WAIT_IDLE, five idle frames in a row."""
import os
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import pylxa  # noqa: E402


class Program:
    """liblxa with a program that is busy in some frames."""

    def __init__(self, busy):
        self.busy, self.frame = busy, 0

    def lxa_run_frames(self, n):
        self.frame += n

    def lxa_is_idle(self):
        return self.frame not in self.busy

    def lxa_get_time_us(self):
        return self.frame * 20000


def frames(busy, **kw):
    lxa = pylxa.Lxa.__new__(pylxa.Lxa)
    lxa.lib = Program(busy)
    lxa.wait_settled(**kw)
    return lxa.lib.frame


class WaitIdleTest(unittest.TestCase):
    def test_a_short_pause_is_not_idle(self):
        self.assertEqual(frames({1, 2, 5, 8}), 13)

    def test_idle_at_once(self):
        self.assertEqual(frames(set()), 5)

    def test_timeout(self):
        self.assertEqual(frames(set(range(1000)), timeout_ms=400), 20)


if __name__ == "__main__":
    unittest.main()
