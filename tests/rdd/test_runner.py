"""Phase 213 gate: the starter scenarios produce bundles on both backends.

The reference half runs only when the user's AmigaOS media are installed
(results are cached by tools/rdd/backend_ref.py).
"""
import glob
import json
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
sys.path.insert(0, os.path.join(TOOLS, "refsys"))

from rdd import bundle  # noqa: E402

SCENARIOS = sorted(glob.glob(os.path.join(ROOT, "tests", "scenarios", "*.yaml")))


def ref_available():
    import importlib.util
    spec = importlib.util.spec_from_file_location("selftest", os.path.join(TOOLS, "refsys", "selftest.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.media_available()


class StarterScenarios(unittest.TestCase):
    def run_rdd(self, backend, out):
        env = dict(os.environ, PYTHONPATH=TOOLS)
        r = subprocess.run([sys.executable, "-m", "rdd", "run", "--backend", backend, "--out", out] + SCENARIOS,
                           cwd=TOOLS, env=env, capture_output=True, text=True, timeout=900)
        summary = json.load(open(os.path.join(out, "summary.json")))
        return r, summary

    def check(self, backend):
        with tempfile.TemporaryDirectory() as out:
            r, summary = self.run_rdd(backend, out)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertEqual(len(summary), len(SCENARIOS))
            for res in summary:
                self.assertTrue(res["ok"], res)
                for snap in res["snapshots"]:
                    path = os.path.join(out, res["scenario"], backend, snap)
                    self.assertEqual(bundle.validate_bundle(path), [], path)

    def test_lxa_backend(self):
        self.check("lxa")

    def test_ref_backend(self):
        if not ref_available():
            self.skipTest("AmigaOS reference media not installed")
        self.check("ref")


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
