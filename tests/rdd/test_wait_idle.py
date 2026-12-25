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

    def __init__(self, busy, ends=None):
        self.busy, self.frame, self.ends, self.calls = busy, 0, ends, 0

    def lxa_run_frames(self, n):
        """1 and no time passes once the emulator has stopped"""
        self.calls += 1
        if self.calls > 5000:
            raise AssertionError("waits for ever")
        if self.ends is not None and self.frame >= self.ends:
            return 1
        self.frame += n
        return 0

    def lxa_is_idle(self):
        return self.frame not in self.busy

    def lxa_get_time_us(self):
        return self.frame * 20000


def frames(busy, ends=None, **kw):
    lxa = pylxa.Lxa.__new__(pylxa.Lxa)
    lxa.lib = Program(busy, ends)
    lxa.wait_settled(**kw)
    return lxa.lib.frame


class WaitIdleTest(unittest.TestCase):
    def test_a_short_pause_is_not_idle(self):
        self.assertEqual(frames({1, 2, 5, 8}), 13)

    def test_idle_at_once(self):
        self.assertEqual(frames(set()), 5)

    def test_timeout(self):
        self.assertEqual(frames(set(range(1000)), timeout_ms=400), 20)

    def test_the_program_ends_meanwhile(self):
        self.assertEqual(frames(set(range(1000)), ends=7), 7)


if __name__ == "__main__":
    unittest.main()
