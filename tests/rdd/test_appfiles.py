"""Phase 280: compare the files an app saves."""
import argparse
import contextlib
import hashlib
import importlib.machinery
import importlib.util
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from rdd import __main__ as cli, appfiles, bundle, captures, cluster, compare, compat, golden, report, rundir, sweep  # noqa: E402
from rdd.scenario import Scenario, ScenarioError  # noqa: E402
from test_compare import make_bundle  # noqa: E402


def write(root, rel, data):
    path = os.path.join(root, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def save_bundle(bdir, app_dir, entries, require):
    """A bundle directory holding only what the file comparison reads."""
    records = appfiles.collect(app_dir, entries, bdir, require)
    os.makedirs(bdir, exist_ok=True)
    with open(os.path.join(bdir, "meta.json"), "w") as f:
        json.dump({"app_files": records}, f)
    return bdir


class AppFiles(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp()
        self.app = os.path.join(self.d, "app")
        self.b = os.path.join(self.d, "bundle")
        os.makedirs(self.app)
        os.makedirs(self.b)

    def tearDown(self):
        shutil.rmtree(self.d)

    def diff_many(self, lxa, ref, **entry):
        """compare() of the files {name: content} saved on each side."""
        entries = [appfiles.normalise(dict(entry, path=n)) for n in sorted(set(lxa) | set(ref))]
        bundles = []
        for side, files, require in (("lxa", lxa, False), ("ref", ref, True)):
            app = tempfile.mkdtemp(dir=self.d)
            for name, data in files.items():
                write(app, name, data)
            bundles.append(save_bundle(os.path.join(self.d, "b-" + side), app, entries, require))
        return appfiles.compare(*bundles)

    def diff(self, lxa, ref, ignore=()):
        return self.diff_many({"f": lxa}, {"f": ref}, ignore=list(ignore))

    def test_locate_ignores_case(self):
        write(self.app, "Bin/Hallo.P", b"x")
        self.assertTrue(appfiles.locate(self.app, "bin/hallo.p").endswith("Bin/Hallo.P"))
        self.assertIsNone(appfiles.locate(self.app, "bin/other.p"))
        self.assertIsNone(appfiles.locate(self.app, "bin"), "a directory is not a saved file")

    def test_locate_finds_latin1_names(self):
        with open(os.path.join(os.fsencode(self.app), b"\xdcbung.p"), "wb") as f:
            f.write(b"x")
        self.assertIsNotNone(appfiles.locate(self.app, "\u00fcbung.p"))

    def test_locate_rejects_paths_outside_the_app(self):
        for bad in ("../other/file", "a/../../b", "/etc/passwd", "RAM:x", "a//b", "./a", ""):
            with self.assertRaises(ValueError, msg=bad):
                appfiles.normalise(bad)

    def test_normalise_fills_in_the_defaults(self):
        self.assertEqual(appfiles.normalise("a/b"), {"path": "a/b", "hash_only": False, "ignore": []})

    def test_normalise_rejects_bad_entries(self):
        for bad in (5, {}, {"path": "a", "hashonly": True}, {"path": "a", "hash_only": "yes"},
                    {"path": "a", "ignore": {"offset": 0, "length": 4, "why": "x"}},
                    {"path": "a", "ignore": [{"offset": -1, "length": 4, "why": "x"}]},
                    {"path": "a", "ignore": [{"offset": 0, "length": 0, "why": "x"}]}):
            with self.assertRaises(ValueError, msg=repr(bad)):
                appfiles.normalise(bad)

    def test_ignore_needs_a_reason(self):
        with self.assertRaises(ValueError):
            appfiles.normalise({"path": "a", "ignore": [{"offset": 0, "length": 4}]})

    def test_ignored_bytes_do_not_count_but_others_do(self):
        ign = [{"offset": 0, "length": 2, "why": "date"}]
        self.assertEqual(self.diff(b"AAxx", b"BBxx", ign), [])
        d = self.diff(b"AAxy", b"BBxx", ign)
        self.assertEqual((d[0]["kind"], d[0]["first_offset"]), ("content", 3))

    def test_ignore_past_the_end_is_clipped_and_size_still_counts(self):
        ign = [{"offset": 2, "length": 100, "why": "date"}]
        self.assertEqual(self.diff(b"xxAA", b"xxBB", ign), [])
        d = self.diff(b"xxA", b"xxBB", ign)
        self.assertEqual((d[0]["kind"], d[0]["lxa"]["size"], d[0]["ref"]["size"]), ("size", 3, 4))

    def test_missing_on_lxa_is_a_difference_and_others_are_compared(self):
        d = self.diff_many({"b": b"1"}, {"a": b"1", "b": b"2"})
        self.assertEqual([(x["path"], x["kind"]) for x in d], [("a", "missing"), ("b", "content")])

    def test_missing_on_reference_raises(self):
        with self.assertRaises(FileNotFoundError):
            appfiles.collect(self.app, [appfiles.normalise("nope")], self.b, require=True)

    def test_lxa_and_ref_values_are_hash_and_size(self):
        d = self.diff(b"ab", b"ac")[0]
        self.assertEqual(d["lxa"], {"size": 2, "sha256": hashlib.sha256(b"ab").hexdigest()})
        d = self.diff_many({}, {"f": b"x"})[0]
        self.assertIsNone(d["lxa"])

    def test_a_reference_record_marked_missing_is_never_equal(self):
        entries = [appfiles.normalise("gone")]
        a = save_bundle(os.path.join(self.d, "a"), self.app, entries, False)
        b = save_bundle(os.path.join(self.d, "b"), self.app, entries, False)
        with self.assertRaisesRegex(appfiles.CompareError, "reference.*gone"):
            appfiles.compare(a, b)

    def test_a_file_that_is_gone_and_a_new_drawer(self):
        entries = [appfiles.normalise({"path": "old", "is": "gone"}), appfiles.normalise({"path": "New", "is": "drawer"})]
        for bad in ({"path": "x", "is": "there"}, {"path": "x", "is": "gone", "hash_only": True}):
            with self.assertRaises(ValueError):
                appfiles.normalise(bad)
        os.makedirs(os.path.join(self.app, "new"))
        ref = save_bundle(os.path.join(self.d, "r"), self.app, entries, True)
        self.assertEqual(appfiles.compare(save_bundle(os.path.join(self.d, "a"), self.app, entries, False), ref), [])
        os.rmdir(os.path.join(self.app, "new"))
        write(self.app, "old", b"1")
        d = appfiles.compare(save_bundle(os.path.join(self.d, "b"), self.app, entries, False), ref)
        self.assertEqual([(x["path"], x["kind"], x["lxa"]) for x in d],
                         [("New", "missing", {"found": "gone"}), ("old", "left", {"found": "file"})])
        with self.assertRaisesRegex(ValueError, "old: is file, not gone"):
            save_bundle(os.path.join(self.d, "c"), self.app, entries, True)

    def test_unchanged_shipped_file_is_refused(self):
        shipped = os.path.join(self.d, "shipped")
        write(shipped, "Doc", b"as delivered")
        write(self.app, "doc", b"as delivered")
        entry = appfiles.normalise({"path": "doc", "ignore": [{"offset": 0, "length": 2, "why": "x"}]})
        baseline = lambda rel: appfiles.locate(shipped, rel)  # noqa: E731
        with self.assertRaisesRegex(ValueError, "doc was not changed by the app"):
            appfiles.collect(self.app, [entry], self.b, True, baseline=baseline)
        self.assertFalse(os.path.exists(os.path.join(self.b, "files")))
        write(self.app, "doc", b"As delivered")       # even an ignored byte is a write
        appfiles.collect(self.app, [entry], self.b, True, baseline=baseline)
        write(self.app, "new", b"x")                  # not shipped: nothing to compare with
        appfiles.collect(self.app, [appfiles.normalise("new")], self.b, True, baseline=baseline)

    def tree_json(self):
        tp = os.path.join(self.d, "tree.json")
        with open(tp, "w") as f:
            json.dump({"schema": "lxa-tree/1", "backend": "lxa", "screens": []}, f)
        return tp

    def test_a_snapshot_without_files_drops_old_content(self):
        write(self.b, "files/0.bin", b"compiled")
        bundle.write_bundle(self.b, "lxa", "s", "saved", None, self.tree_json())
        self.assertFalse(os.path.exists(os.path.join(self.b, "files")))

    def test_validate_rejects_content_no_record_allows(self):
        write(self.app, "prog", b"code")
        records = appfiles.collect(self.app, [appfiles.normalise({"path": "prog", "hash_only": True})],
                                   self.b, True)
        bundle.write_bundle(self.b, "lxa", "s", "saved", None, self.tree_json(), app_files=records)
        self.assertEqual(bundle.validate_bundle(self.b), [])
        write(self.b, "files/0.bin", b"code")
        self.assertEqual(bundle.validate_bundle(self.b), ["files/0.bin: content stored for a hash_only file"])
        os.rename(os.path.join(self.b, "files", "0.bin"), os.path.join(self.b, "files", "7.bin"))
        self.assertEqual(bundle.validate_bundle(self.b), ["files/7.bin: not listed in app_files"])

    def test_a_refused_entry_writes_and_deletes_nothing(self):
        write(self.app, "one", b"1")
        write(self.b, "files/0.bin", b"of an earlier run")
        entries = [appfiles.normalise("one"), appfiles.normalise("two")]
        with self.assertRaises(FileNotFoundError):
            appfiles.collect(self.app, entries, self.b, True)
        write(self.app, "two", b"2")
        shipped = os.path.join(self.d, "shipped")
        write(shipped, "two", b"2")
        with self.assertRaisesRegex(ValueError, "two was not changed"):
            appfiles.collect(self.app, entries, self.b, True,
                             baseline=lambda rel: appfiles.locate(shipped, rel))
        self.assertEqual(os.listdir(os.path.join(self.b, "files")), ["0.bin"])
        with open(os.path.join(self.b, "files", "0.bin"), "rb") as f:
            self.assertEqual(f.read(), b"of an earlier run")

    def test_hash_only_stores_no_content(self):
        write(self.app, "prog", b"\0\0\3\xf3")
        appfiles.collect(self.app, [appfiles.normalise({"path": "prog", "hash_only": True})], self.b, True)
        self.assertFalse(os.path.exists(os.path.join(self.b, "files")))

    def test_hash_only_still_compares_but_names_no_offset(self):
        self.assertEqual(self.diff_many({"p": b"ab"}, {"p": b"ab"}, hash_only=True), [])
        d = self.diff_many({"p": b"ab"}, {"p": b"ac"}, hash_only=True)
        self.assertEqual((d[0]["kind"], d[0]["first_offset"]), ("content", None))

    def test_stored_content_is_masked_and_a_new_collect_drops_old_content(self):
        write(self.app, "doc", b"ABCD")
        entry = appfiles.normalise({"path": "doc", "ignore": [{"offset": 1, "length": 2, "why": "date"}]})
        appfiles.collect(self.app, [entry], self.b, True)
        with open(os.path.join(self.b, "files", "0.bin"), "rb") as f:
            self.assertEqual(f.read(), b"A\0\0D")
        appfiles.collect(self.app, [dict(entry, hash_only=True)], self.b, True)
        self.assertFalse(os.path.exists(os.path.join(self.b, "files")))

    def test_different_settings_ask_to_re_promote(self):
        write(self.app, "f", b"x")
        a = save_bundle(os.path.join(self.d, "a"), self.app, [appfiles.normalise("f")], True)
        for i, other in enumerate(([appfiles.normalise({"path": "f", "hash_only": True})],
                                   [appfiles.normalise({"path": "f", "ignore": [
                                       {"offset": 0, "length": 1, "why": "x"}]})],
                                   [])):
            b = save_bundle(os.path.join(self.d, "b%d" % i), self.app, other, True)
            with self.assertRaisesRegex(appfiles.CompareError, "re-promote"):
                appfiles.compare(a, b)


class Consumers(unittest.TestCase):
    """compare_bundles, the bundle validator, report and cluster."""

    def setUp(self):
        self.d = tempfile.mkdtemp()
        self.app = os.path.join(self.d, "app")
        write(self.app, "f", b"lxa")

    def tearDown(self):
        shutil.rmtree(self.d)

    def bundle(self, backend, content=None, **kw):
        """test_compare's bundle, with a saved file unless content is None."""
        out = make_bundle(self.d, backend, bytes(32 * 16), **kw)
        if content is not None:
            write(self.app, "f", content)
            records = appfiles.collect(self.app, [appfiles.normalise("f")], out, True)
            with open(os.path.join(out, "meta.json")) as f:
                meta = json.load(f)
            meta["app_files"] = records
            with open(os.path.join(out, "meta.json"), "w") as f:
                json.dump(meta, f)
        return out

    def test_bundles_without_files_are_equal(self):
        res, _ = compare.compare_bundles(self.bundle("lxa"), self.bundle("ref"))
        self.assertEqual((res["files"], res["files_equal"], res["verdict"]), ([], True, "identical"))

    def test_verdict_order(self):
        a, b = self.bundle("lxa", b"1"), self.bundle("ref", b"2")
        res, _ = compare.compare_bundles(a, b)
        self.assertEqual((res["files_equal"], res["verdict"]), (False, "files"))
        res, _ = compare.compare_bundles(self.bundle("lxa", b"1", wbor_top=11), b)
        self.assertEqual(res["verdict"], "tree")

    def test_write_bundle_records_files_and_validates(self):
        records = appfiles.collect(self.app, [appfiles.normalise("f"), appfiles.normalise("gone")],
                                   os.path.join(self.d, "w"), False)
        tp = os.path.join(self.d, "tree.json")
        with open(tp, "w") as f:
            json.dump({"schema": "lxa-tree/1", "backend": "lxa", "screens": []}, f)
        out = os.path.join(self.d, "w")
        meta = bundle.write_bundle(out, "lxa", "s", "saved", None, tp, app_files=records)
        self.assertEqual(meta["app_files"], records)
        self.assertEqual(records[1], {"path": "gone", "missing": True})
        self.assertEqual(bundle.validate_bundle(out), [])
        os.unlink(os.path.join(out, "files", "0.bin"))
        self.assertEqual(bundle.validate_bundle(out), ["missing files/0.bin"])

    def test_report_and_cluster_name_the_file(self):
        self.bundle("lxa", b"1")
        self.bundle("ref", b"2")
        run = os.path.join(self.d, "run")
        rows = report.build(run)
        self.assertEqual((rows[0]["verdict"], rows[0]["files_equal"]), ("files", False))
        with open(os.path.join(run, "report.html")) as f:
            self.assertIn("<th>files</th>", f.read())
        with open(os.path.join(run, rows[0]["compare"])) as f:
            sigs = cluster.signatures("s", json.load(f))
        self.assertEqual([(s[0], s[1]) for s in sigs], [("s: saved file f content", ("dos", "file"))])


class StaleReport(unittest.TestCase):
    """One stale snapshot is an error row, the rest of the report survives."""

    def setUp(self):
        self.d = tempfile.mkdtemp()
        self.run_dir = os.path.join(self.d, "run")
        app = os.path.join(self.d, "app")
        write(app, "f", b"x")
        src = os.path.join(self.d, "src")
        os.makedirs(src)
        for scn, hash_only in (("a-stale", True), ("b-good", False)):
            for side in ("lxa", "ref"):
                out = os.path.join(self.run_dir, scn, side, "startup")
                shutil.copytree(make_bundle(src, side, bytes(32 * 16)), out, dirs_exist_ok=True)
                entry = appfiles.normalise({"path": "f", "hash_only": hash_only and side == "lxa"})
                records = appfiles.collect(app, [entry], out, True)
                with open(os.path.join(out, "meta.json")) as f:
                    meta = json.load(f)
                meta["app_files"] = records
                with open(os.path.join(out, "meta.json"), "w") as f:
                    json.dump(meta, f)
        self.cdir = os.path.join(self.run_dir, "a-stale", "compare", "startup")
        write(self.cdir, "compare.json", b'{"verdict": "identical", "tree": []}')
        write(self.cdir, "composite.png", b"old")

    def tearDown(self):
        shutil.rmtree(self.d)

    def error_compare(self):
        report.build(self.run_dir)
        with open(os.path.join(self.cdir, "compare.json")) as f:
            return json.load(f)

    def test_report_keeps_going_and_names_the_error(self):
        rows = report.build(self.run_dir)
        self.assertEqual([(r["scenario"], r["verdict"]) for r in rows],
                         [("a-stale", "error"), ("b-good", "identical")])
        self.assertIn("re-promote", rows[0]["error"])
        self.assertEqual((rows[0]["stdout_equal"], rows[0]["files_equal"]), (False, False))
        self.assertTrue(os.path.exists(os.path.join(self.run_dir, "compare-summary.json")))
        self.assertFalse(os.path.exists(os.path.join(self.cdir, "composite.png")))
        with open(os.path.join(self.run_dir, "report.html")) as f:
            self.assertIn("re-promote", f.read())
        self.assertEqual(self.error_compare()["verdict"], "error")

    def test_rating_cluster_and_sweep_do_not_take_it_for_equal(self):
        c = self.error_compare()
        ok = {"ok": True, "steps": [{"ok": True}, {"ok": True}]}
        steps = [("launch", {}), ("snapshot", {})]
        rating, ev = compat.rate_scenario(steps, ok, ok, {"startup": c}, None)
        self.assertEqual(rating, "silver")
        self.assertIn("re-promote", ev["reason"])
        self.assertEqual([s[0] for s in cluster.signatures("a-stale", c)], ["a-stale: comparison failed"])
        sdir = os.path.join(self.run_dir, "a-stale")
        for side in ("lxa", "ref"):
            write(sdir, side + "/result.json", json.dumps(dict(ok, snapshots=["startup"])).encode())
        self.assertEqual(sweep.app_severity(self.run_dir, "a-stale")[0], "error")

    def test_report_command_fails(self):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            rc = cli.cmd_report(argparse.Namespace(out=self.run_dir, html=None))
        self.assertEqual(rc, 1)
        self.assertIn("re-promote", out.getvalue())


OK_RESULT = {"ok": True, "steps": [{"ok": True}, {"ok": True}], "snapshots": ["startup"]}


class StaleResults(unittest.TestCase):
    """Nothing of an earlier run, and no half-written bundle, is reported."""

    def setUp(self):
        self.d = tempfile.mkdtemp()
        self.run_dir = os.path.join(self.d, "run")
        self.src = os.path.join(self.d, "src")
        os.makedirs(self.src)
        for scn in ("a", "b"):
            for side in ("lxa", "ref"):
                shutil.copytree(make_bundle(self.src, side, bytes(32 * 16)), self.snap(scn, side),
                                dirs_exist_ok=True)

    def tearDown(self):
        shutil.rmtree(self.d)

    def snap(self, scn, side, name="startup"):
        return os.path.join(self.run_dir, scn, side, name)

    def old_report(self, scn="a", name="startup"):
        cdir = os.path.join(self.run_dir, scn, "compare", name)
        write(cdir, "compare.json", b'{"verdict": "identical", "tree": []}')
        write(cdir, "composite.png", b"old")
        write(cdir, "findings.yaml", b"reviewed: by hand")
        return cdir

    def verdicts(self):
        return [(r["scenario"], r["snapshot"], r["verdict"]) for r in report.build(self.run_dir)]

    def check_a_is_an_error(self, message):
        rows = report.build(self.run_dir)
        self.assertEqual([(r["scenario"], r["verdict"]) for r in rows], [("a", "error"), ("b", "identical")])
        self.assertRegex(rows[0]["error"], message)
        with open(os.path.join(self.run_dir, "compare-summary.json")) as f:
            self.assertEqual(len(json.load(f)), 2)

    def test_refused_second_file_leaves_the_other_scenarios_reported(self):
        shutil.rmtree(self.snap("a", "ref"))
        app = os.path.join(self.d, "app")
        write(app, "one", b"1")
        with self.assertRaises(FileNotFoundError):
            appfiles.collect(app, [appfiles.normalise("one"), appfiles.normalise("two")],
                             self.snap("a", "ref"), True)
        self.check_a_is_an_error("no ref bundle")

    def test_half_written_reference_bundle(self):
        os.unlink(os.path.join(self.snap("a", "ref"), "meta.json"))
        self.check_a_is_an_error("ref bundle.*meta.json")

    def test_bundle_with_a_listed_file_gone(self):
        os.unlink(os.path.join(self.snap("a", "lxa"), "tree.json"))
        self.check_a_is_an_error("lxa bundle.*missing tree.json")

    def test_bundle_with_stored_content_gone(self):
        path = os.path.join(self.snap("a", "lxa"), "meta.json")
        with open(path) as f:
            meta = json.load(f)
        meta["app_files"] = [{"path": "f", "size": 1, "sha256": "0" * 64, "hash_only": False, "ignore": []}]
        with open(path, "w") as f:
            json.dump(meta, f)
        self.check_a_is_an_error("missing files/0.bin")

    def test_lxa_without_meta_replaces_the_old_result(self):
        cdir = self.old_report()
        os.unlink(os.path.join(self.snap("a", "lxa"), "meta.json"))
        self.check_a_is_an_error("lxa bundle.*meta.json")
        with open(os.path.join(cdir, "compare.json")) as f:
            self.assertEqual(json.load(f)["verdict"], "error")
        self.assertFalse(os.path.exists(os.path.join(cdir, "composite.png")))

    def test_results_of_snapshots_that_are_gone_are_removed(self):
        cdir = self.old_report("a", "menu3")
        self.verdicts()
        self.assertEqual(os.listdir(cdir), ["findings.yaml"])
        cdir = self.old_report()
        shutil.rmtree(os.path.join(self.run_dir, "a", "ref"))    # this run has one backend only
        self.verdicts()
        self.assertEqual(os.listdir(cdir), ["findings.yaml"])

    def test_sweep_sees_a_snapshot_only_the_reference_has(self):
        shutil.rmtree(self.snap("a", "lxa"))
        report.build(self.run_dir)
        sdir = os.path.join(self.run_dir, "a")
        write(sdir, "ref/result.json", json.dumps(OK_RESULT).encode())
        write(sdir, "lxa/result.json", json.dumps(dict(OK_RESULT, snapshots=[])).encode())
        self.assertEqual(sweep.app_severity(self.run_dir, "a")[0], "error")

    def test_a_backend_run_starts_from_nothing(self):
        scn = os.path.join(self.d, "a.yaml")
        with open(scn, "w") as f:
            f.write("app: {sample: Tests/Dos/HelloWorld}\nsteps: [launch]\n")
        cdir = self.old_report()
        rundir.create(os.path.join(self.run_dir, "a", "tmp"))
        os.rename(os.path.join(self.run_dir, "a", "tmp", rundir.MARKER),
                  os.path.join(self.run_dir, "a", "ref", rundir.MARKER))
        os.rmdir(os.path.join(self.run_dir, "a", "tmp"))
        for name in ("compare-summary.json", "report.html", "clusters/clusters.json"):
            write(self.run_dir, name, b"[]")
        write(self.run_dir, "a/ref/result.json", json.dumps(OK_RESULT).encode())
        args = argparse.Namespace(backend="ref", out=self.run_dir, scenarios=[scn], jobs=1, build=None,
                                  no_cache=False)
        with mock.patch.object(cli.subprocess, "run"), contextlib.redirect_stdout(io.StringIO()):
            cli.cmd_run(args)                       # the backend dies without writing anything
        self.assertEqual(os.listdir(os.path.join(self.run_dir, "a", "ref")), [rundir.MARKER])
        self.assertTrue(os.path.exists(self.snap("a", "lxa")), "the other backend's results stay")
        self.assertTrue(os.path.exists(self.snap("b", "ref")), "other scenarios stay")
        self.assertEqual(os.listdir(cdir), ["findings.yaml"])
        for name in ("compare-summary.json", "report.html", "clusters/clusters.json"):
            self.assertFalse(os.path.exists(os.path.join(self.run_dir, name)), name)

    def test_golden_check_in_a_kept_directory_ignores_the_earlier_run(self):
        gdir = os.path.join(self.d, "golden")
        os.makedirs(gdir)
        with open(os.path.join(gdir, "scenario.yaml"), "w") as f:
            f.write("app: {sample: Tests/Dos/HelloWorld}\nsteps: [launch, {snapshot: startup}]\n")
        shutil.copytree(self.snap("a", "ref"), os.path.join(gdir, "ref", "startup"))
        with open(os.path.join(gdir, "golden.json"), "w") as f:
            json.dump({"app": "x", "scenario": "x", "snapshots": {"startup": {}},
                       "ref_sha256": captures.checksum(os.path.join(gdir, "ref"))}, f)
        keep = os.path.join(self.d, "keep")
        rundir.create(keep)
        shutil.copytree(self.snap("a", "lxa"), os.path.join(keep, "startup"))
        write(keep, "result.json", json.dumps(OK_RESULT).encode())
        done = argparse.Namespace(stdout="crash")
        with mock.patch.object(golden.subprocess, "run", return_value=done), \
                contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(golden.check(gdir, keep=keep), 1)
        self.assertIn("no result", out.getvalue())
        self.assertFalse(os.path.exists(os.path.join(keep, "startup")))


class ScenarioFiles(unittest.TestCase):
    def load(self, app, files):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "saves.yaml")
            with open(p, "w") as f:
                f.write("app: %s\nsteps:\n  - launch\n  - snapshot: {name: saved, files: %s}\n" % (app, files))
            return Scenario(p)

    def test_entries_are_normalised(self):
        scn = self.load("{manifest: kickpascal2, writable: true}", "[bin/KP2/a.p]")
        self.assertEqual(scn.steps[1][1]["files"], [{"path": "bin/KP2/a.p", "hash_only": False, "ignore": []}])

    def test_files_need_a_writable_app(self):
        for app in ("{manifest: kickpascal2}", "{sample: Tests/Dos/HelloWorld, writable: true}"):
            with self.assertRaisesRegex(ScenarioError, "saves.yaml.*writable"):
                self.load(app, "[a]")

    def test_bad_entries_name_the_scenario(self):
        for files in ("[../a]", "a", "[a, a]"):
            with self.assertRaisesRegex(ScenarioError, "saves.yaml", msg=files):
                self.load("{manifest: kickpascal2, writable: true}", files)


class ScenarioKeys(unittest.TestCase):
    def test_hold_takes_only_keys_the_reference_can_press(self):
        for key, good in (("{rawkey: 0x45, hold: 5}", True), ("{rawkey: 0x20, qualifier: 1}", True),
                          ("{rawkey: 0x20, hold: 5}", False), ("{rawkey: 0x45, hold: 5, qualifier: 1}", False)):
            with tempfile.TemporaryDirectory() as d:
                p = os.path.join(d, "keys.yaml")
                with open(p, "w") as f:
                    f.write("app: {sample: X}\nsteps:\n  - launch\n  - key: %s\n" % key)
                if good:
                    self.assertEqual(Scenario(p).steps[1][0], "key")
                else:
                    with self.assertRaisesRegex(ScenarioError, "keys.yaml.*hold", msg=key):
                        Scenario(p)


class MachineOptions(unittest.TestCase):
    """what a scenario changes about the reference machine or the start"""

    def load(self, app="sample: X", top="", step="click: {xy: [1, 2]}"):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "machine.yaml")
            with open(p, "w") as f:
                f.write("%s\napp: {%s}\nsteps:\n  - launch\n  - %s\n" % (top, app, step))
            return Scenario(p)

    def test_defaults(self):
        s = self.load()
        self.assertEqual((s.priority, s.warp, s.cpu, s.holds_mouse()), (None, True, None, False))

    def test_priority(self):
        self.assertEqual(self.load("sample: X, priority: 0").priority, 0)
        for bad in ("5", "-129", "true", "high", "1.5"):
            with self.assertRaisesRegex(ScenarioError, "machine.yaml.*priority", msg=bad):
                self.load("sample: X, priority: %s" % bad)

    def test_real_time_needs_a_reason(self):
        self.assertFalse(self.load(top='reference: {warp: false, why: "it polls"}').warp)
        for bad in ("{warp: false}", '{warp: false, why: " "}', '{warp: 0, why: "x"}', '{warp: false, why: "x", cpu: 1}', "no"):
            with self.assertRaisesRegex(ScenarioError, "machine.yaml.*reference", msg=bad):
                self.load(top="reference: %s" % bad)

    def test_another_cpu_needs_a_reason(self):
        s = self.load(top='reference: {cpu: "68030", why: "it calculates"}')
        self.assertEqual((s.cpu, s.warp), ("68030", True))
        for bad in ('{cpu: "68030"}', '{cpu: "68060", why: "x"}', '{cpu: 68030, why: "x"}', '{why: "x"}'):
            with self.assertRaisesRegex(ScenarioError, "machine.yaml.*reference", msg=bad):
                self.load(top="reference: %s" % bad)

    def test_held_button(self):
        self.assertTrue(self.load(step="click: {xy: [1, 2], hold: 5, button: R}").holds_mouse())
        for bad in ("hold: 0", "hold: true", "button: R", "hold: 5, button: M", "hold: 5, double: true", "hold: 5, qualifier: 1"):
            with self.assertRaisesRegex(ScenarioError, "machine.yaml.*hold", msg=bad):
                self.load(step="click: {xy: [1, 2], %s}" % bad)

    def test_the_canonical_machine_stays(self):
        """without the options FS-UAE gets the configuration it always got"""
        loader = importlib.machinery.SourceFileLoader("refctl", os.path.join(ROOT, "tools", "refsys", "refctl"))
        refctl = importlib.util.module_from_spec(importlib.util.spec_from_loader("refctl", loader))
        loader.exec_module(refctl)
        with tempfile.TemporaryDirectory() as d, mock.patch.object(refctl, "inst_dir", lambda n: d):
            def config(**options):
                with open(refctl.render_config(1, "aga", **options)) as f:
                    return f.read()
            plain = config()
            self.assertIn("\nwarp_mode = 1\n", plain)
            self.assertIn("\njoystick_port_0 = none\n", plain)
            self.assertEqual(config(warp=False), plain.replace("warp_mode = 1", "warp_mode = 0"))
            self.assertEqual(config(cpu="68030"), plain.replace("cpu = 68040", "cpu = 68030").replace("fpu = 68040", "fpu = 68882"))
            self.assertEqual(config(mouse=True), plain.replace("joystick_port_0 = none", "joystick_port_0 = mouse"))


class ScenarioData(unittest.TestCase):
    def test_the_module_is_what_its_generator_writes(self):
        data = os.path.join(ROOT, "tests", "scenarios", "workflows", "data")
        with tempfile.TemporaryDirectory() as tmp:
            made = os.path.join(tmp, "scale.mod")
            subprocess.run([sys.executable, os.path.join(data, "make_module.py"), made], check=True)
            with open(made, "rb") as new, open(os.path.join(data, "scale.mod"), "rb") as old:
                self.assertEqual(new.read(), old.read())


if __name__ == "__main__":
    unittest.main()
