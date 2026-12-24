"""Phase 280: compare the files an app saves."""
import json
import os
import shutil
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from rdd import appfiles, bundle, cluster, compare, report  # noqa: E402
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
        self.assertEqual((d[0]["kind"], d[0]["lxa"], d[0]["ref"]), ("size", 3, 4))

    def test_missing_on_lxa_is_a_difference_and_others_are_compared(self):
        d = self.diff_many({"b": b"1"}, {"a": b"1", "b": b"2"})
        self.assertEqual([(x["path"], x["kind"]) for x in d], [("a", "missing"), ("b", "content")])

    def test_missing_on_reference_raises(self):
        with self.assertRaises(FileNotFoundError):
            appfiles.collect(self.app, [appfiles.normalise("nope")], self.b, require=True)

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
            with self.assertRaisesRegex(appfiles.StaleSettings, "re-promote"):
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


if __name__ == "__main__":
    unittest.main()
