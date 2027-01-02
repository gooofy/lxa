"""Phase 230: app corpus manifests, compat-DB rating derivation, rating-drop
detection and the dashboard (synthetic data; no emulator, no reference)."""
import glob
import json
import os
import re
import shutil
import sys
import tempfile
import unittest
from unittest import mock

import yaml

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import compat, corpus, scenario  # noqa: E402
from rdd.scenario import normalise_step  # noqa: E402

OWN = "apps/examples/M2Amiga/Rosette.mod"      # a file of this repository
HUNK = b"\x00\x00\x03\xf3" + b"\x00" * 28


def manifest(**kw):
    m = {"dir": "Foo", "name": "Foo", "version": "1.0", "description": "test app", "executable": "bin/Foo",
         "assigns": {"LIBS": "Libs"}, "libraries": ["foo.library"], "env": {"WORKDIR": "bin"},
         "requirements": {"graphics": True, "intuition": True, "kickstart_version": 37, "profile": "aga"},
         "test": {"timeout": 10, "expected_returncode": 0, "args": ""}, "notes": []}
    m.update(kw)
    return m


class ManifestSchema(unittest.TestCase):
    def test_valid(self):
        self.assertEqual(corpus.validate(manifest(), "Foo"), [])

    def test_missing_and_unknown_keys(self):
        m = manifest(bogus=1)
        del m["executable"]
        errs = corpus.validate(m, "Foo")
        self.assertTrue(any("executable" in e for e in errs))
        self.assertTrue(any("bogus" in e for e in errs))

    def test_bad_values(self):
        for bad in (dict(executable="/abs/Foo"), dict(executable="APPS:Foo"), dict(assigns={"LIBS:": "Libs"}),
                    dict(assigns={"LIBS": "../x"}), dict(libraries=["foo.lib"]), dict(kind="tui"),
                    dict(requirements={"kickstart_version": "37"}), dict(requirements={"profile": "ocs"}),
                    dict(test={"timeout": True}), dict(dir="Foo Bar", assigns={"X": ""})):
            self.assertNotEqual(corpus.validate(manifest(**bad), "Foo"), [], bad)

    def test_no_place_on_somebodys_own_disk(self):
        for bad in ("system disk (~/media/hdd/Apps/Foo)", "/home/me/Foo", "from /mnt/data/Foo", "~me/Foo",
                    "$HOME/media/x", "${HOME}/media/x", "C:\\Users\\me", "user@host:/home/me/x", "file:///home/me/x",
                    "https://example.org/foo, unpacked in /home/me"):
            for m in (manifest(source=bad), manifest(notes=["fine", bad]), manifest(licence={"name": bad}),
                      {"dir": "FOO", "alias_of": "Foo", "notes": [bad]}):
                errs = corpus.validate(m, "Foo")
                self.assertTrue(any("own disk" in e for e in errs), (bad, m))
        for good in ("https://aminet.net/package/dev/basic/ace_final", "the user's own copy",
                     "https://example.org/home/foo", "HOME:mnt/x", "about ~20 minutes", "disks Fonts1 and Fonts2",
                     "http://www.example.fi/~name/asm.lha", "(ftp://example.org/home/x)", "Works under FS-UAE",
                     "needs the system disk of Workbench 1.3"):
            self.assertEqual(corpus.validate(manifest(source=good, notes=[good]), "Foo"), [], good)

    def test_start(self):
        for good in ({}, {"args": "-PED"}, {"stack": 65536}, {"fonts": "wb31", "fast": False},
                     {"before": ["Path M2: ADD"], "files": {"bin/a.mod": OWN}}):
            self.assertEqual(corpus.validate(manifest(start=good), "Foo"), [], good)
        for bad in ([], {"stack": "65536"}, {"stack": True}, {"stack": 0}, {"args": 1}, {"args": "a\nb"},
                    {"fonts": "none"}, {"fast": 0}, {"rtg": 1}, {"assigns": {}},
                    {"before": "Path"}, {"before": ["a\nb"]}, {"before": ["a;;b"]}, {"before": [""]},
                    {"before": ["Path"], "fast": False}, {"files": [OWN]}, {"files": {"a": 1}},
                    {"files": {"../a": OWN}}, {"files": {"a": "../a"}}, {"files": {"a": "apps/none"}},
                    {"files": {"a": "apps"}}):
            self.assertNotEqual(corpus.validate(manifest(start=bad), "Foo"), [], bad)

    def test_arguments_stand_in_one_place(self):
        errs = corpus.validate(manifest(test={"args": "-PED"}), "Foo")
        self.assertTrue(any("start.args" in e for e in errs), errs)

    def test_alias(self):
        ms = {"Foo": manifest(), "FOO_alias": {"dir": "FOO", "alias_of": "Foo"}, "Bad": {"dir": "B", "alias_of": "Nope"}}
        errs = corpus.check_schema(ms)
        self.assertEqual([e for e in errs if e.startswith("FOO")], [])
        self.assertTrue(any(e.startswith("Bad") for e in errs))

    def test_case_colliding_manifest_names(self):
        errs = corpus.check_schema({"Foo": manifest(), "FOO": {"dir": "FOO", "alias_of": "Foo"}})
        self.assertTrue(any("differs only in case" in e for e in errs))

    def test_duplicate_dir(self):
        errs = corpus.check_schema({"A": manifest(), "B": manifest()})
        self.assertTrue(any("already claimed" in e for e in errs))

    def test_checked_in_manifests_are_valid(self):
        ms = corpus.load()
        self.assertEqual(corpus.check_schema(ms), [])
        self.assertGreaterEqual(len(corpus.apps(ms)), 35)


class Launchers(unittest.TestCase):
    """.vscode/launch.json starts the apps with `rdd play`."""
    def test_every_graphical_app_has_one(self):
        with open(os.path.join(ROOT, ".vscode", "launch.json")) as f:
            doc = json.loads(re.sub(r"^\s*//.*$", "", f.read(), flags=re.M))
        started = [c["args"][3:] for c in doc["configurations"] if c.get("args", [])[:3] == ["-m", "rdd", "play"]]
        apps = corpus.apps(corpus.load())
        options = re.compile(r"(--rtg( --workbench \d+x\d+)?)?")
        self.assertEqual([a for a in started if a[0] not in apps or not options.fullmatch(" ".join(a[1:]))], [])
        self.assertEqual(sorted(a[0] for a in started if not a[1:]),
                         sorted(n for n, m in apps.items() if m.get("kind", "gui") == "gui"))
        names = [c["name"] for c in doc["configurations"]]
        self.assertEqual(sorted(set(names)), sorted(names))


class ScenarioStart(unittest.TestCase):
    """What an app needs to start comes from its manifest, unless the
    scenario says something else."""
    NEEDS = {"args": "-PED", "stack": 65536, "fonts": "wb31", "fast": False}

    def scenario(self, start=None, top="", app=""):
        with tempfile.TemporaryDirectory(prefix="test-start-") as d:
            with open(os.path.join(d, "Foo.json"), "w") as f:
                json.dump(manifest(**({"start": start} if start is not None else {})), f)
            path = os.path.join(d, "foo.yaml")
            with open(path, "w") as f:
                f.write("name: foo\n%sapp: {manifest: Foo%s}\nsteps: [launch]\n" % (top, app))
            with mock.patch.object(scenario, "APPS_META", d):
                scn = scenario.Scenario(path)
        return scn, {k: getattr(scn, k) for k in self.NEEDS}

    def test_from_the_manifest(self):
        self.assertEqual(self.scenario()[1], {"args": "", "stack": 0, "fonts": None, "fast": True})
        scn, got = self.scenario(self.NEEDS)
        self.assertEqual(got, self.NEEDS)
        self.assertTrue(scn.lxa_fonts_dir().endswith("/SYS-aga/Fonts"))

    def test_the_graphics_card(self):
        for start, top, profile in ({}, "", "aga"), ({"rtg": True}, "", "rtg"), ({"rtg": True}, "profile: aga\n", "aga"):
            self.assertEqual(self.scenario(start, top)[0].profile, profile)

    def test_the_scenario_overrides(self):
        scn, got = self.scenario(self.NEEDS, "fonts: none\n", ', args: "", stack: 0, fast: true')
        self.assertEqual(got, {"args": "", "stack": 0, "fonts": None, "fast": True})
        self.assertIsNone(scn.lxa_fonts_dir())
        self.assertEqual(self.scenario({}, "fonts: wb31\n", ', args: x, stack: 9, fast: false')[1],
                         {"args": "x", "stack": 9, "fonts": "wb31", "fast": False})

    def test_another_program_has_its_own_arguments(self):
        self.assertEqual(self.scenario(self.NEEDS, app=", program: bin/Bar")[1], {**self.NEEDS, "args": ""})

    def test_commands_before_and_own_files(self):
        start = {"before": ["Path M2: ADD"], "stack": 9000, "args": "a", "files": {"bin/a.mod": OWN}}
        scn, _ = self.scenario(start, app=", writable: true")
        self.assertEqual(scn.shell_commands("X:Foo/bin/Foo"), 'CD "X:Foo/bin";;Path M2: ADD;;Stack 9000;;"X:Foo/bin/Foo" a')
        self.assertEqual(scn.seed, {"bin/a.mod": os.path.join(ROOT, OWN)})
        scn, _ = self.scenario(start, app=", writable: true, before: [], seed: {b: %s}" % OWN)
        self.assertIsNone(scn.shell_commands("X:Foo/bin/Foo"))
        self.assertEqual(sorted(scn.seed), ["b", "bin/a.mod"])
        self.assertEqual(self.scenario(start, app=", writable: true, program: bin/Bar")[0].before, [])
        for start, app in ((start, ""), ({}, ", before: [a], fast: false"), ({}, ", before: a"), ({}, ", before: ['a;;b']")):
            with self.assertRaises(scenario.ScenarioError, msg=app):
                self.scenario(start, app=app)

    def test_the_manifests_are_the_place(self):
        """No scenario repeats what the manifest of its app says."""
        manifests = corpus.apps(corpus.load())
        for path in sorted(glob.glob(os.path.join(ROOT, "tests", "scenarios", "**", "*.yaml"), recursive=True)):
            with open(path) as f:
                doc = yaml.safe_load(f) or {}
            app = doc.get("app") or {}
            if "manifest" not in app:
                continue
            start = manifests[app["manifest"]].get("start", {})
            said = {**app, **{k: v for k, v in doc.items() if k == "fonts"}}
            self.assertEqual([k for k, v in start.items() if k in said and said[k] == v], [], path)

    def test_known_needs(self):
        m = corpus.load()
        self.assertEqual(m["AmiBlitz3"]["start"]["args"], "-PED")
        self.assertEqual(m["AmiBlitz3.15"]["start"], {"args": "-PED", "fonts": "wb31"})
        self.assertEqual(m["AQB"]["start"]["stack"], 65536)
        self.assertIs(m["AmigaBasic"]["start"]["fast"], False)
        for name in ("BTII", "MaxonBASIC", "ProWrite", "GFABasic", "FinalWriter_D"):
            self.assertEqual(m[name]["start"]["fonts"], "wb31", name)


class InstallCheck(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp()
        os.makedirs(os.path.join(self.d, "Foo", "bin"))
        os.makedirs(os.path.join(self.d, "Foo", "Libs"))
        with open(os.path.join(self.d, "Foo", "bin", "Foo"), "wb") as f:
            f.write(HUNK)
        os.symlink("Foo", os.path.join(self.d, "FOO"))

    def tearDown(self):
        shutil.rmtree(self.d)

    def test_ok(self):
        ms = {"Foo": manifest(), "FOO": {"dir": "FOO", "alias_of": "Foo"}}
        self.assertEqual(corpus.check_install(ms, self.d), [])

    def test_unmanifested_dir_and_missing_files(self):
        os.makedirs(os.path.join(self.d, "Orphan"))
        with open(os.path.join(self.d, "Foo", "bin", "Foo"), "wb") as f:
            f.write(b"not a hunk file")
        ms = {"Foo": manifest(assigns={"FONTS": "fonts"}), "Gone": manifest(dir="Gone")}
        errs = "\n".join(corpus.check_install(ms, self.d))
        self.assertIn("Orphan", errs)
        self.assertIn("FOO", errs)                 # symlink without alias manifest
        self.assertIn("not an AmigaOS hunk", errs)
        self.assertIn("FONTS", errs)
        self.assertIn("Gone", errs)

    def test_case_collision(self):
        os.makedirs(os.path.join(self.d, "Foo", "libs"))
        ms = {"Foo": manifest(), "FOO": {"dir": "FOO", "alias_of": "Foo"}}
        self.assertTrue(any("differ only in case" in e for e in corpus.check_install(ms, self.d)))

    def test_cli_exit_codes(self):
        old = os.environ.get("LXA_APPS")
        try:
            os.environ["LXA_APPS"] = os.path.join(self.d, "missing")
            self.assertEqual(corpus.main(["--check"]), 77)
        finally:
            if old is None:
                os.environ.pop("LXA_APPS", None)
            else:
                os.environ["LXA_APPS"] = old


STEPS = [normalise_step(s) for s in ["launch", {"wait_window": "Foo"}, "wait_idle", {"snapshot": "s"}, "quit"]]


def result(fail_at=None, n=len(STEPS)):
    steps = [{"step": STEPS[i][0], "ok": True} for i in range(n)]
    if fail_at is not None:
        steps = steps[:fail_at + 1]
        steps[fail_at] = {"step": STEPS[fail_at][0], "ok": False, "error": "boom"}
    return {"ok": fail_at is None, "steps": steps}


def cmp(verdict="identical", tree=(), diff_pixels=0, stdout_equal=True, **pixels):
    return {"verdict": verdict, "tree": list(tree),
            "pixels": dict({"diff_pixels": diff_pixels, "width": 640, "height": 256}, **pixels),
            "stdout_equal": stdout_equal}


class Rating(unittest.TestCase):
    def rate(self, lres, rres, compares, golden=None):
        return compat.rate_scenario(STEPS, lres, rres, compares, golden)[0]

    def test_a_file_that_was_not_saved_is_a_failed_step(self):
        c = dict(cmp("files"), files=[{"path": "Docs/hallo", "kind": "missing"}], files_equal=False)
        rating, ev = compat.rate_scenario(STEPS, result(), result(), {"s": c})
        self.assertEqual(rating, "bronze")
        self.assertIn("Docs/hallo", ev["reason"])
        c["files"][0]["kind"] = "content"
        self.assertEqual(self.rate(result(), result(), {"s": c}), "silver")

    def test_typed_text_that_did_not_arrive_is_a_failed_step(self):
        """Sending keys always succeeds; what counts is that they are shown."""
        rating, ev = compat.rate_scenario(STEPS, result(), result(), {"s": cmp()}, lost=["hello"])
        self.assertEqual(rating, "bronze")
        self.assertIn("'hello'", ev["reason"])

    def test_lost_text(self):
        steps = [normalise_step(s) for s in ("launch", {"type": "\b\bhello you\nx\nnowhere\n"}, {"snapshot": "s"})]
        with tempfile.TemporaryDirectory() as d:
            for side, texts in (("lxa", ["Title"]), ("ref", ["Title", "hel", "lo you"])):
                os.makedirs(os.path.join(d, side, "s"))
                with open(os.path.join(d, side, "s", "text.jsonl"), "w") as f:
                    for i, t in enumerate(texts):
                        f.write(json.dumps({"text": t, "x": 8 * i, "y": 9 if t == "Title" else 20}) + "\n")
            # "x" is too short to tell, "nowhere" is not shown on the reference either
            self.assertEqual(compat.lost_text(steps, d), ["hello you"])
            shutil.copy(os.path.join(d, "ref", "s", "text.jsonl"), os.path.join(d, "lxa", "s", "text.jsonl"))
            self.assertEqual(compat.lost_text(steps, d), [])

    def test_platinum(self):
        self.assertEqual(self.rate(result(), result(), {"s": cmp()}), "platinum")

    def test_gold_pixels_only(self):
        self.assertEqual(self.rate(result(), result(), {"s": cmp("pixels", diff_pixels=40)}), "gold")

    def test_gold_needs_golden_budget(self):
        g = {"snapshots": {"s": {"pixel_budget": 10}}}
        self.assertEqual(self.rate(result(), result(), {"s": cmp("pixels", diff_pixels=40)}, g), "silver")
        g["snapshots"]["s"]["pixel_budget"] = 50
        self.assertEqual(self.rate(result(), result(), {"s": cmp("pixels", diff_pixels=40)}, g), "gold")

    def test_gold_differs_in_little_only(self):
        """Without a golden's budget: at most 1 pixel in 200 (819 of 640x256).
        A requester without its text has all its gadgets, and is not gold."""
        self.assertEqual(self.rate(result(), result(), {"s": cmp("pixels", diff_pixels=819)}), "gold")
        self.assertEqual(self.rate(result(), result(), {"s": cmp("pixels", diff_pixels=820)}), "silver")
        self.assertEqual(self.rate(result(), result(), {"s": cmp(), "t": cmp("pixels", diff_pixels=820)}), "silver")
        g = {"snapshots": {"s": {"pixel_budget": 2000}}}
        self.assertEqual(self.rate(result(), result(), {"s": cmp("pixels", diff_pixels=820)}, g), "gold")

    def test_desktop_icons_do_not_count(self):
        self.assertEqual(self.rate(result(), result(), {"s": cmp("pixels", diff_pixels=3427, desktop_pixels=3427)}),
                         "platinum")
        self.assertEqual(self.rate(result(), result(), {"s": cmp("pixels", diff_pixels=3428, desktop_pixels=3427)}),
                         "gold")

    def test_a_wrong_colour_in_the_picture_is_not_platinum(self):
        wrong = {"pen": 1, "lxa": [9, 9, 9], "ref": [1, 1, 1], "shown": True}
        known = {"snapshots": {"s": {"known_palette_diffs": [dict(wrong, phase=286)]}}}
        icons = dict(cmp("pixels", diff_pixels=10, desktop_pixels=10), palette=[wrong])
        for c in (dict(cmp("colours"), palette=[wrong]), icons):
            self.assertEqual(self.rate(result(), result(), {"s": c}), "silver")
            self.assertEqual(self.rate(result(), result(), {"s": c}, known), "gold")
        unseen = dict(cmp(), palette=[dict(wrong, shown=False)])
        self.assertEqual(self.rate(result(), result(), {"s": unseen}), "platinum")

    def test_a_picture_without_content_rates_nothing(self):
        self.assertEqual(self.rate(result(), result(), {"s": cmp(blank=True)}), compat.UNTESTED)
        self.assertEqual(self.rate(result(), result(), {"s": cmp(blank=True), "t": cmp(blank=False)}), "platinum")
        # but a program that fails on lxa has failed
        self.assertEqual(self.rate(result(fail_at=1), result(), {"s": cmp(blank=True)}), "garbage")

    def test_silver_tree_diff(self):
        d = {"kind": "window", "where": "w", "field": "flags", "lxa": 1, "ref": 2}
        self.assertEqual(self.rate(result(), result(), {"s": cmp("tree", tree=[d])}), "silver")
        self.assertEqual(self.rate(result(), result(), {"s": cmp("output", stdout_equal=False)}), "silver")
        self.assertEqual(self.rate(result(), result(), {"s": dict(cmp("files"), files_equal=False)}), "silver")

    def test_bronze_later_step(self):
        self.assertEqual(self.rate(result(fail_at=3), result(), {}), "bronze")

    def test_garbage_no_window_or_crash(self):
        self.assertEqual(self.rate(result(fail_at=1), result(), {}), "garbage")
        self.assertEqual(self.rate(None, result(), {}), "garbage")

    def test_untested_without_oracle(self):
        self.assertEqual(self.rate(result(), result(fail_at=1), {}), compat.UNTESTED)
        self.assertEqual(self.rate(result(), None, {}), compat.UNTESTED)

    def test_ref_fails_late_caps_at_silver(self):
        self.assertEqual(self.rate(result(), result(fail_at=3), {}), "silver")

    def test_cli_window_step_is_launch(self):
        steps = [normalise_step(s) for s in ["launch", {"frames": 10}, {"snapshot": "s"}]]
        self.assertEqual(compat.window_step(steps), 0)

    def test_app_rating_is_worst_tested(self):
        self.assertEqual(compat.rate_app(["gold", "untested", "silver"]), "silver")
        self.assertEqual(compat.rate_app(["untested"]), "untested")
        self.assertEqual(compat.rate_app([]), "untested")


class Database(unittest.TestCase):
    MANIFESTS = {"Foo": {"name": "Foo", "version": "1"}, "Bar": {"name": "Bar", "version": "2"},
                 "Baz": {"name": "Baz", "version": "3"}}

    def evaluated(self, foo="gold"):
        return {"Foo": {"rating": foo, "scenarios": {"tests/scenarios/apps/foo.yaml": {"rating": foo}},
                        "divergences": [{"signature": "window.flags: lxa 1, reference 2", "phase": 222,
                                         "owned": True}]}}

    def test_merge_keeps_unrun_apps(self):
        old = compat.merge({}, {"Bar": {"rating": "silver", "scenarios": {}, "divergences": []}},
                           self.MANIFESTS, "0.1.0", "2026-01-01")
        new = compat.merge(old, self.evaluated(), self.MANIFESTS, "0.2.0", "2026-02-01")
        self.assertEqual(new["apps"]["Foo"]["rating"], "gold")
        self.assertEqual(new["apps"]["Foo"]["last_tested"], "0.2.0")
        self.assertEqual(new["apps"]["Bar"]["last_tested"], "0.1.0")      # not re-run: kept
        self.assertEqual(new["apps"]["Baz"]["rating"], "untested")
        self.assertNotIn("lxa_version", new)            # no version holds for all of them
        self.assertEqual(compat.rated_with(new["apps"].values()), "rated with lxa 0.1.0 to 0.2.0")
        self.assertEqual(compat.rated_with([new["apps"]["Baz"]]), "not rated yet")
        self.assertEqual(new["ratings"]["gold"], 1)
        self.assertEqual(sum(new["ratings"].values()), 3)

    def test_relabel_changes_names_and_versions_only(self):
        old = compat.merge({}, self.evaluated(), self.MANIFESTS, "0.1.0", "2026-01-01")
        m = {n: dict(v, version="7.7", name="New " + n) for n, v in self.MANIFESTS.items()}
        new, changed = compat.relabel(old, m)
        self.assertEqual(sorted(changed), sorted(self.MANIFESTS))
        for n, entry in new["apps"].items():
            self.assertEqual((entry["name"], entry["version"]), ("New " + n, "7.7"))
            self.assertEqual(dict(entry, name=0, version=0), dict(old["apps"][n], name=0, version=0))
        self.assertEqual(dict(new, apps=0), dict(old, apps=0))
        self.assertEqual(compat.relabel(new, m), (new, []))

    def test_checked_in_labels_are_those_of_the_manifests(self):
        self.assertEqual(compat.relabel(compat.load_db(), corpus.apps(corpus.load()))[1], [],
                         "run: cd tools && python3 -m rdd compat --relabel")

    def test_drop_detection(self):
        old = compat.merge({}, self.evaluated("gold"), self.MANIFESTS, "0.1.0")
        self.assertEqual(compat.drops(old, compat.merge(old, self.evaluated("platinum"), self.MANIFESTS, "x")), [])
        self.assertEqual(compat.drops(old, compat.merge(old, self.evaluated("silver"), self.MANIFESTS, "x")),
                         [("Foo [tests/scenarios/apps/foo.yaml]", "gold", "silver")])
        self.assertEqual(compat.drops(old, compat.merge(old, self.evaluated("untested"), self.MANIFESTS, "x")),
                         [("Foo [tests/scenarios/apps/foo.yaml]", "gold", "untested")])
        # an app that was never rated cannot drop
        self.assertEqual(compat.drops({}, old), [])

    def test_divergences_carry_phases(self):
        clusters = [{"signature": "a", "apps": ["s1", "s2"], "phases": [223]},
                    {"signature": "b", "apps": ["s1"], "phases": []},
                    {"signature": "c", "apps": ["s3"], "phases": [224]}]
        d = compat.divergences_for("s1", clusters)
        self.assertEqual([(x["signature"], x["phase"], x["owned"]) for x in d],
                         [("a", 223, True), ("b", compat.TRIAGE_PHASE, False)])

    def test_write_and_dashboard(self):
        d = tempfile.mkdtemp()
        try:
            db = compat.merge({}, self.evaluated(), self.MANIFESTS, "0.2.0", "2026-02-01")
            path = os.path.join(d, "compat.yaml")
            compat.write_db(db, path)
            with open(path) as f:
                text = f.read()
            self.assertTrue(text.startswith("# lxa compatibility database"))
            self.assertEqual(yaml.safe_load(text)["apps"]["Foo"]["rating"], "gold")
            with open(compat.render_dashboard(compat.load_db(path), os.path.join(d, "x", "d.html"))) as f:
                html = f.read()
            self.assertIn("<title>lxa Compatibility</title>", html)
            self.assertIn("Phase 222", html)
            self.assertIn("prefers-color-scheme:dark", html)
            for name in self.MANIFESTS:
                self.assertIn(">%s<" % name, html)
        finally:
            shutil.rmtree(d)


class EvaluateRun(unittest.TestCase):
    """evaluate_run on a synthetic run directory using a real app scenario."""

    def test_run_dir(self):
        scen = compat.app_scenarios()
        self.assertGreaterEqual(len(scen), 35)
        app, paths = "DirectoryOpus", compat.app_scenarios()["DirectoryOpus"]
        from rdd.scenario import Scenario
        scn = Scenario(os.path.join(ROOT, paths[0]))
        d = tempfile.mkdtemp()
        try:
            n = len(scn.steps)
            for b in ("lxa", "ref"):
                os.makedirs(os.path.join(d, scn.name, b))
                with open(os.path.join(d, scn.name, b, "result.json"), "w") as f:
                    json.dump({"ok": True, "steps": [{"step": k, "ok": True} for k, _ in scn.steps[:n]]}, f)
            os.makedirs(os.path.join(d, scn.name, "compare", "startup"))
            with open(os.path.join(d, scn.name, "compare", "startup", "compare.json"), "w") as f:
                json.dump(cmp("pixels", diff_pixels=3), f)
            ev = compat.evaluate_run(d, {app: paths}, [])
            self.assertEqual(ev[app]["rating"], "gold")
            self.assertEqual(list(ev[app]["scenarios"]), paths)
        finally:
            shutil.rmtree(d)


if __name__ == "__main__":
    unittest.main()
