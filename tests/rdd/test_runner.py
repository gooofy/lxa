"""tools/rdd: what a scenario run leaves behind."""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOLS = os.path.join(ROOT, "tools")
BUILD = os.environ.get("LXA_BUILD", os.path.join(ROOT, "build"))
sys.path.insert(0, TOOLS)


class TemporaryFiles(unittest.TestCase):
    """A run leaves nothing in the temporary directory, also after an error."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="test-runner-")
        self.addCleanup(shutil.rmtree, self.tmp)
        self.used = os.path.join(self.tmp, "tmp")
        os.mkdir(self.used)

    def scenario(self, steps, app="sample: Tests/Dos/HelloWorld"):
        path = os.path.join(self.tmp, "s.yaml")
        with open(path, "w") as f:
            f.write("name: s\napp: {%s}\nsteps: %s\n" % (app, steps))
        return path

    def rdd(self, *args, **env):
        return subprocess.run([sys.executable, "-m", *args], cwd=TOOLS, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, timeout=120,
                              env=dict(os.environ, PYTHONPATH=TOOLS, TMPDIR=self.used, **env))

    def run_lxa(self, scn, **env):
        return self.rdd("rdd.backend_lxa", scn, os.path.join(self.tmp, "out"), "--build", BUILD, **env)

    def test_a_run(self):
        r = self.run_lxa(self.scenario("[launch, {snapshot: {name: s, screen: false}}]"))
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertEqual(os.listdir(self.used), [])

    def test_a_step_that_fails(self):
        r = self.run_lxa(self.scenario("[launch, {wait_window: {title: none, timeout: 100}}]"))
        self.assertEqual(r.returncode, 1, r.stdout)
        self.assertEqual(os.listdir(self.used), [])

    def test_an_emulator_that_does_not_start(self):
        broken = os.path.join(self.tmp, "nobuild")
        r = self.rdd("rdd.backend_lxa", self.scenario("[launch]"), os.path.join(self.tmp, "out"), "--build", broken)
        self.assertIn(b"Traceback", r.stdout)
        self.assertEqual(os.listdir(self.used), [])

    def test_kept_on_request(self):
        self.run_lxa(self.scenario("[launch]"), LXA_RDD_KEEP="1")
        self.assertEqual([n[:8] for n in os.listdir(self.used)], ["rdd-lxa-"])

    def test_a_golden_without_a_result(self):
        golden = os.path.join(TOOLS, "..", "tests", "golden", "HelloWorld", "cli-helloworld")
        r = self.rdd("rdd", "golden", golden, "--build", os.path.join(self.tmp, "nobuild"))
        self.assertIn(b"no result", r.stdout)
        self.assertEqual(os.listdir(self.used), [])


if __name__ == "__main__":
    unittest.main()
