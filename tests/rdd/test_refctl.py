"""refctl boot starts a machine again that hangs while it boots."""
import argparse
import contextlib
import importlib.machinery
import importlib.util
import io
import os
import unittest
from unittest import mock

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


def load_refctl():
    loader = importlib.machinery.SourceFileLoader("refctl", os.path.join(ROOT, "tools", "refsys", "refctl"))
    mod = importlib.util.module_from_spec(importlib.util.spec_from_loader("refctl", loader))
    loader.exec_module(mod)
    return mod


class Boot(unittest.TestCase):
    def boot(self, answers, timeout=90):
        """Boot with machines that do (True) or do not (False) report ready
        -> (return code, seconds given to each machine, machines ended)."""
        refctl = load_refctl()
        given, ended = [], []

        def start(a, seconds):
            given.append(seconds)
            return answers[len(given) - 1]
        with mock.patch.object(refctl, "load_state", lambda n: {}), \
                mock.patch.object(refctl, "start_machine", start), \
                mock.patch.object(refctl, "stop_machine", ended.append), \
                contextlib.redirect_stderr(io.StringIO()):
            rc = refctl.cmd_boot(argparse.Namespace(id=7, timeout=timeout))
        return rc, given, ended

    def test_ready_at_once(self):
        self.assertEqual(self.boot([True]), (0, [30], []))

    def test_hung_machine_is_started_again(self):
        self.assertEqual(self.boot([False, True]), (0, [30, 60], [7]))

    def test_two_hangs_are_a_failure(self):
        # the second stays, so that one can look at it
        self.assertEqual(self.boot([False, False]), (1, [30, 60], [7]))

    def test_short_timeout_is_one_try(self):
        self.assertEqual(self.boot([False], timeout=25), (1, [25], []))


if __name__ == "__main__":
    unittest.main()
