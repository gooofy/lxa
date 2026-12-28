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

from rdd import bundle, golden, scenario  # noqa: E402

SCENARIOS = sorted(glob.glob(os.path.join(ROOT, "tests", "scenarios", "*.yaml")))


def ref_available():
    import importlib.util
    spec = importlib.util.spec_from_file_location("selftest", os.path.join(TOOLS, "refsys", "selftest.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.media_available()


class StarterScenarios(unittest.TestCase):
    def setUp(self):
        if os.environ.get("RDD_STARTER_APART"):
            self.skipTest("ctest runs them as rdd_starter_lxa and rdd_starter_ref")

    def run_rdd(self, backend, out, scenarios):
        env = dict(os.environ, PYTHONPATH=TOOLS)
        r = subprocess.run([sys.executable, "-m", "rdd", "run", "--backend", backend, "--out", out] + scenarios,
                           cwd=TOOLS, env=env, capture_output=True, text=True, timeout=900)
        summary = json.load(open(os.path.join(out, "summary.json")))
        return r, summary

    def check(self, backend, scenarios):
        with tempfile.TemporaryDirectory() as out:
            r, summary = self.run_rdd(backend, out, scenarios)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertEqual(len(summary), len(scenarios))
            for res in summary:
                self.assertTrue(res["ok"], res)
                for snap in res["snapshots"]:
                    path = os.path.join(out, res["scenario"], backend, snap)
                    self.assertEqual(bundle.validate_bundle(path), [], path)

    def test_lxa_backend(self):
        scenarios = []
        for path in SCENARIOS:
            lacks = golden.not_installed(scenario.Scenario(path))
            if lacks:
                with self.subTest(os.path.basename(path)):
                    self.skipTest("%s: %s" % (os.path.basename(path), lacks))
            else:
                scenarios.append(path)
        self.assertTrue(scenarios)
        self.check("lxa", scenarios)

    def test_ref_backend(self):
        if not ref_available():
            self.skipTest("AmigaOS reference media not installed")
        self.check("ref", SCENARIOS)


if __name__ == "__main__":
    unittest.main()
