"""`suite-ref --lxa-check` says how a program's run died (Task S5): the return
code or signal of the child process and what it wrote to stderr."""
import contextlib
import io
import os
import signal
import subprocess
import tempfile
import types
import unittest
from unittest import mock

from rdd import suite_ref


def child(returncode, stderr="", result=None):
    """A stand-in for subprocess.run: the child process ends like this."""
    def run(cmd, **kw):
        if result is not None:
            with open(cmd[cmd.index("--result") + 1], "w") as f:
                f.write(result)
        return subprocess.CompletedProcess(cmd, returncode, "", stderr)
    return run


class DeadChildTest(unittest.TestCase):
    def one(self, **kw):
        with mock.patch.object(suite_ref.subprocess, "run", child(**kw)):
            return suite_ref.run_lxa([{"name": "Tests/X"}], "/nonexistent", 1, 1000)["Tests/X"]

    def test_signal_and_whole_stderr(self):
        text = "first line\n" + "x" * 2000 + "\nlast line\n"
        res = self.one(returncode=-signal.SIGSEGV, stderr=text)
        self.assertEqual(res["status"], "crash")
        self.assertIn("SIGSEGV", res["error"])
        self.assertIn("first line", res["error"])
        self.assertIn("last line", res["error"])

    def test_return_code(self):
        self.assertIn("return code 3", self.one(returncode=3)["error"])

    def test_an_end_without_a_result(self):
        """return code 0 and nothing written: say that too"""
        self.assertRegex(self.one(returncode=0)["error"], "return code 0.*no result")

    def test_a_death_after_the_result_was_written(self):
        res = self.one(returncode=-signal.SIGABRT, result='{"name": "Tests/X", "status": "exit", "rc": 0, "stdout": ""}')
        self.assertEqual(res["status"], "crash")
        self.assertIn("SIGABRT", res["error"])

    def test_the_check_prints_it(self):
        with tempfile.TemporaryDirectory() as tmp:
            want = os.path.join(tmp, "x.ref.out")
            with open(want, "w") as f:
                f.write("hello\n")
            prog = {"name": "Tests/X", "expected": want}
            args = types.SimpleNamespace(build=tmp, filter=None, shard=None, jobs=1, timeout=1000)
            out = io.StringIO()
            with mock.patch.object(suite_ref, "programs", lambda build: [prog]), \
                    mock.patch.object(suite_ref.subprocess, "run", child(-signal.SIGBUS, "why it died\n")), \
                    contextlib.redirect_stdout(out):
                self.assertEqual(suite_ref.lxa_check(args), 1)
        self.assertIn("SIGBUS", out.getvalue())
        self.assertIn("why it died", out.getvalue())


if __name__ == "__main__":
    unittest.main()
