"""Phase 280: compatibility ratings state what they were measured on.

Scenarios, manifests, run directories and databases are temporary;
apps/compat.yaml is only read.
"""
import glob
import json
import os
import shutil
import sys
import tempfile
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import compat, scenario  # noqa: E402
from rdd.scenario import Scenario, ScenarioError  # noqa: E402

MANIFESTS = {"foo": {"name": "Foo", "version": "1"}, "bar": {"name": "Bar", "version": "2"}}
STEPS = "[launch, wait_window: W, type: x, snapshot: s]"


class Base(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.d)
        self.meta = os.path.join(self.d, "meta")
        self.apps = os.path.join(self.d, "scenarios", "apps")
        self.workflows = os.path.join(self.d, "scenarios", "workflows")
        self.run_dir = os.path.join(self.d, "run")
        for p in (self.meta, self.apps, self.workflows, self.run_dir):
            os.makedirs(p)
        for name in MANIFESTS:
            with open(os.path.join(self.meta, name + ".json"), "w") as f:
                json.dump({"dir": name, "executable": name}, f)
        for mod, name, value in ((scenario, "APPS_META", self.meta), (compat, "APP_SCENARIOS", self.apps),
                                 (compat, "WORKFLOW_SCENARIOS", self.workflows)):
            p = mock.patch.object(mod, name, value, create=True)
            p.start()
            self.addCleanup(p.stop)

    def scn(self, directory, name, coverage=None, app="foo"):
        path = os.path.join(directory, name + ".yaml")
        with open(path, "w") as f:
            if coverage:
                f.write("coverage: %s\n" % coverage)
            f.write("app: {manifest: %s}\nsteps: %s\n" % (app, STEPS))
        return path

    def both(self):
        self.scn(self.apps, "foo")
        self.scn(self.workflows, "workflow-foo", "workflow")

    def ran(self, name, lxa=4, ref=4, verdict="identical"):
        """A run of scenario `name`: the number of steps each backend passed."""
        for backend, n in (("lxa", lxa), ("ref", ref)):
            path = os.path.join(self.run_dir, name, backend)
            os.makedirs(path, exist_ok=True)
            steps = [{"step": "s", "ok": True}] * n + ([{"step": "s", "ok": False}] if n < 4 else [])
            with open(os.path.join(path, "result.json"), "w") as f:
                json.dump({"ok": n == 4, "steps": steps}, f)
        path = os.path.join(self.run_dir, name, "compare", "s")
        os.makedirs(path, exist_ok=True)
        with open(os.path.join(path, "compare.json"), "w") as f:
            json.dump({"verdict": verdict, "tree": [] if verdict != "tree" else [{}]}, f)

    def evaluate(self):
        return compat.evaluate_run(self.run_dir, compat.app_scenarios(), [])

    def db(self, old=None):
        return compat.merge(old or {}, self.evaluate(), MANIFESTS, "1.0", "2026-01-01")


class Scenarios(Base):
    def test_coverage_key(self):
        self.assertEqual(Scenario(self.scn(self.apps, "a")).coverage, "startup")
        for value in ("startup", "workflow"):
            self.assertEqual(Scenario(self.scn(self.apps, "a", value)).coverage, value)
        for value in ("full", "Workflow", "[workflow]", "null"):
            with open(os.path.join(self.apps, "a.yaml"), "w") as f:
                f.write("coverage: %s\napp: {manifest: foo}\nsteps: [launch]\n" % value)
            with self.assertRaisesRegex(ScenarioError, "coverage", msg=value):
                Scenario(os.path.join(self.apps, "a.yaml"))

    def test_workflow_directory_counts_only_workflow_coverage(self):
        startup = self.scn(self.apps, "foo")
        workflow = self.scn(self.workflows, "workflow-foo", "workflow")
        selftest = self.scn(self.workflows, "restart-selftest")
        rel = [os.path.relpath(p, scenario.ROOT) for p in (startup, workflow)]
        self.assertEqual(compat.app_scenarios(), {"foo": rel})
        self.assertEqual(compat.scenario_files(), [startup, workflow])     # what compat and loop run
        self.assertEqual(compat.app_scenarios([startup, workflow, selftest]), {"foo": rel})
        self.assertFalse(compat.rates(selftest))
        self.assertFalse(compat.rates(os.path.join(self.d, "scenarios", "other.yaml")))

    def test_a_broken_workflow_scenario_is_not_left_out_silently(self):
        self.scn(self.workflows, "workflow-foo", "worfklow")
        with self.assertRaises(ScenarioError):
            compat.scenario_files()


class CheckedIn(unittest.TestCase):
    def test_scenarios_parse_and_their_run_names_are_unique(self):
        # a run directory is named after the scenario: two of a name would mix
        files = glob.glob(os.path.join(compat.APP_SCENARIOS, "*.yaml")) + \
            glob.glob(os.path.join(ROOT, "tests", "scenarios", "workflows", "*.yaml"))
        names = [Scenario(p).name for p in files]
        self.assertEqual(sorted(n for n in set(names) if names.count(n) > 1), [])

    def test_restart_selftest_is_not_rated(self):
        self.assertNotIn(os.path.join(ROOT, "tests", "scenarios", "workflows", "restart-selftest.yaml"),
                         compat.scenario_files())


class Coverage(Base):
    def test_tested_workflow_scenario(self):
        self.both()
        self.ran("foo")
        self.ran("workflow-foo")
        db = self.db()
        foo = db["apps"]["foo"]
        self.assertEqual((foo["rating"], foo["coverage"]), ("platinum", "workflow"))
        self.assertEqual({os.path.basename(k): v["coverage"] for k, v in foo["scenarios"].items()},
                         {"foo.yaml": "startup", "workflow-foo.yaml": "workflow"})
        self.assertEqual(db["apps"]["bar"]["coverage"], "startup")           # never run
        self.assertEqual(list(db["workflow_ratings"]), list(db["ratings"]))
        self.assertEqual(db["workflow_ratings"]["platinum"], 1)
        self.assertEqual(sum(db["workflow_ratings"].values()), 1)
        self.assertEqual(sum(db["ratings"].values()), 2)

    def test_untested_workflow_scenario(self):
        self.both()
        self.ran("foo", verdict="pixels")
        self.ran("workflow-foo", ref=1)               # the reference stops at wait_window
        db = self.db()
        foo = db["apps"]["foo"]
        self.assertEqual((foo["rating"], foo["coverage"]), ("gold", "startup"))
        self.assertEqual(sum(db["workflow_ratings"].values()), 0)

    def test_workflow_the_reference_did_not_finish_is_untested(self):
        self.both()
        self.ran("foo", verdict="pixels")
        for lxa in (4, 3, 2):                         # the reference stops at the snapshot
            self.ran("workflow-foo", lxa=lxa, ref=3)
            db = self.db()
            foo = db["apps"]["foo"]
            self.assertEqual((foo["rating"], foo["coverage"]), ("gold", "startup"), lxa)
            entry = [v for k, v in foo["scenarios"].items() if k.endswith("workflow-foo.yaml")][0]
            self.assertEqual(entry["rating"], "untested")
            self.assertEqual(entry["reason"], "reference stopped at step 3 (snapshot): the workflow is not complete")
            self.assertEqual(sum(db["workflow_ratings"].values()), 0)

    def test_startup_scenario_the_reference_did_not_finish_stays_rated(self):
        self.scn(self.apps, "foo")
        self.ran("foo", ref=3)
        self.assertEqual(self.db()["apps"]["foo"]["rating"], "gold")          # not platinum

    def test_a_step_only_lxa_fails_is_never_gold(self):
        self.both()
        self.ran("foo")
        for lxa, rating in ((0, "garbage"), (1, "garbage"), (2, "bronze"), (3, "bronze")):
            for verdict in ("identical", "pixels"):
                self.ran("workflow-foo", lxa=lxa, verdict=verdict)
                foo = self.db()["apps"]["foo"]
                self.assertEqual((foo["rating"], foo["coverage"]), (rating, "workflow"), (lxa, verdict))

    def test_rating_is_the_worst_of_both(self):
        for startup, workflow, worst in ((4, 2, "bronze"), (2, 4, "bronze")):
            self.both()
            self.ran("foo", lxa=startup)
            self.ran("workflow-foo", lxa=workflow)
            self.assertEqual(self.db()["apps"]["foo"]["rating"], worst)


def entry(rating, coverage=None, app="foo", startup=None, workflow=None):
    """A database of one app; `startup` / `workflow` are its scenario ratings."""
    e = {"rating": rating, "scenarios": {}, "divergences": []}
    if coverage:
        e["coverage"] = coverage
    for kind, r in (("startup", startup), ("workflow", workflow)):
        if r:
            e["scenarios"]["%s.yaml" % kind] = {"rating": r}
            if coverage:                                     # old databases have none
                e["scenarios"]["%s.yaml" % kind]["coverage"] = kind
    return {"apps": {app: e}}


class Drops(unittest.TestCase):
    def test_lower_rating_from_the_first_workflow_is_not_a_drop(self):
        for coverage in (None, "startup"):                      # None: also an old database
            old = entry("platinum", coverage, startup="platinum")
            self.assertEqual(compat.drops(old, entry("bronze", "workflow", startup="platinum",
                                                     workflow="bronze")), [])
        self.assertEqual(compat.drops(entry("gold"), entry("bronze", "workflow", startup="gold",
                                                           workflow="bronze")), [])

    def test_worse_startup_scenario_is_a_drop_on_the_first_workflow(self):
        for new in ("silver", "untested"):
            self.assertEqual(compat.drops(entry("gold", "startup", startup="gold"),
                                          entry("bronze", "workflow", startup=new, workflow="bronze")),
                             [("foo", "gold (startup)", "%s (startup)" % new)])

    def test_without_an_old_scenario_entry_the_app_rating_is_compared(self):
        self.assertEqual(compat.drops(entry("gold"), entry("bronze", "workflow", startup="silver",
                                                           workflow="bronze")),
                         [("foo", "gold (startup)", "silver (startup)")])
        # nothing shows that the workflow caused it: the startup scenario is gone
        self.assertEqual(compat.drops(entry("gold"), entry("bronze", "workflow", workflow="bronze")),
                         [("foo", "gold (startup)", "untested (startup)")])

    def test_lower_rating_at_the_same_coverage_is_a_drop(self):
        for coverage in ("startup", "workflow"):
            self.assertEqual(compat.drops(entry("gold", coverage), entry("silver", coverage)),
                             [("foo", "gold", "silver")])
            self.assertEqual(compat.drops(entry("gold", coverage), entry("gold", coverage)), [])
        self.assertEqual(compat.drops(entry("gold"), entry("silver", "startup")), [("foo", "gold", "silver")])

    def test_losing_workflow_coverage_is_a_drop_whatever_the_rating(self):
        for rating in ("bronze", "gold", "platinum", "untested"):
            self.assertEqual(compat.drops(entry("gold", "workflow"), entry(rating, "startup")),
                             [("foo", "gold (workflow)", "%s (startup)" % rating)])


class Database(Base):
    def test_entries_without_coverage_read_as_startup(self):
        old = entry("gold", app="bar")
        old["apps"]["bar"]["scenarios"] = {"tests/scenarios/apps/bar.yaml": {"rating": "gold"}}
        bar = self.db(old)["apps"]["bar"]                    # not in this run: kept
        self.assertEqual(bar["coverage"], "startup")
        self.assertEqual([v["coverage"] for v in bar["scenarios"].values()], ["startup"])

    def test_checked_in_database_reads(self):
        db = compat.load_db()
        self.assertEqual(compat.drops(db, db), [])
        with open(compat.render_dashboard(db, os.path.join(self.d, "d.html"))) as f:
            self.assertIn("gold <span class=ph>startup</span>", f.read())

    def test_dashboard_shows_coverage_next_to_the_rating(self):
        self.both()
        self.ran("foo")
        self.ran("workflow-foo")
        db = self.db()
        with open(compat.render_dashboard(db, os.path.join(self.d, "d.html"))) as f:
            html = f.read()
        self.assertIn("platinum <span class=ph>workflow</span></span>", html)
        self.assertIn("untested <span class=ph>startup</span></span>", html)
        self.assertIn("<code>workflow-foo.yaml</code> platinum (workflow)", html)


if __name__ == "__main__":
    unittest.main()
