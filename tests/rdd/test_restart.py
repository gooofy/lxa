"""Phase 280: the `restart` step and seeded files.

The programs are lxa's own C: commands and a test program, run from a
temporary manifest and app directory, so no user media are needed.  The
reference backend is driven against a fake agent.
"""
import contextlib
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOLS = os.path.join(ROOT, "tools")
BUILD = os.environ.get("LXA_BUILD", os.path.join(ROOT, "build"))
sys.path.insert(0, TOOLS)

from rdd import appfiles, backend_ref, bundle, scenario, tracediff  # noqa: E402
from rdd.scenario import Scenario, ScenarioError  # noqa: E402

SEED = "tests/scenarios/workflows/data/hallo.p"
with open(os.path.join(ROOT, SEED), "rb") as _f:
    SEED_DATA = _f.read()

C_DIR = os.path.join(BUILD, "target", "sys", "C")
TESTS_DIR = os.path.join(BUILD, "target", "samples", "Samples", "Tests")

# backend_lxa in its own process (liblxa), with the temporary manifest
CHILD = """
import sys
from rdd import backend_lxa, scenario
scenario.APPS_META, scenario.APPS_DIR = sys.argv[1], sys.argv[2]
if sys.argv[5] == "second-launch-fails":
    runs, closed = [], []
    real_run, real_close = backend_lxa.Lxa.run, backend_lxa.Lxa.close
    def run(self, *a, **k):
        runs.append(self)
        if len(runs) == 2:
            raise RuntimeError("cannot load it again")
        real_run(self, *a, **k)
    def close(self):
        closed.append(self)
        real_close(self)
    backend_lxa.Lxa.run, backend_lxa.Lxa.close = run, close
if sys.argv[5] == "second-trace-fails":
    starts = []
    real_start = backend_lxa.Lxa.trace_start
    def trace_start(self, spec, path):
        starts.append(path)
        return len(starts) != 2 and real_start(self, spec, path)
    backend_lxa.Lxa.trace_start = trace_start
backend_lxa.run(scenario.Scenario(sys.argv[3]), sys.argv[4])
if sys.argv[5] == "second-launch-fails":
    assert set(runs) <= set(closed), "an emulator was left open"
"""


def tree_hashes(root):
    out = {}
    for d, dirs, names in os.walk(root):
        for n in dirs:
            out[os.path.relpath(os.path.join(d, n), root)] = "dir"
        for n in names:
            with open(os.path.join(d, n), "rb") as f:
                out[os.path.relpath(os.path.join(d, n), root)] = hashlib.sha256(f.read()).hexdigest()
    return out


class Base(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.d)
        self.meta = os.path.join(self.d, "meta")
        self.apps = os.path.join(self.d, "apps")
        self.app = os.path.join(self.apps, "restartapp")
        os.makedirs(self.meta)
        os.makedirs(os.path.join(self.app, "bin"))
        for name, value in (("APPS_META", self.meta), ("APPS_DIR", self.apps)):
            p = mock.patch.object(scenario, name, value)
            p.start()
            self.addCleanup(p.stop)

    def scn(self, steps, program=None, args="", app_extra="", writable=True, name="r"):
        """A scenario of the temporary app running `program` as bin/<name>."""
        exe = "bin/nothing"
        if program:
            exe = "bin/" + os.path.basename(program)
            shutil.copy(program, os.path.join(self.app, exe))
        with open(os.path.join(self.meta, "restartapp.json"), "w") as f:
            json.dump({"dir": "restartapp", "executable": exe}, f)
        path = os.path.join(self.d, name + ".yaml")
        with open(path, "w") as f:
            f.write("app: {manifest: restartapp, args: %s, writable: %s%s}\nsteps: %s\n"
                    % (json.dumps(args), "true" if writable else "false",
                       ", " + app_extra if app_extra else "", steps))
        return Scenario(path)


class Parse(Base):
    def test_restart_is_a_step(self):
        scn = self.scn("[launch, restart, {restart: {timeout: 100}}]")
        self.assertEqual(scn.steps[1:], [("restart", {}), ("restart", {"timeout": 100})])

    def test_seed_needs_a_writable_manifest_app(self):
        with self.assertRaisesRegex(ScenarioError, "writable"):
            self.scn("[launch]", app_extra="seed: {a: %s}" % SEED, writable=False)
        path = os.path.join(self.d, "s.yaml")
        with open(path, "w") as f:
            f.write("app: {sample: Tests/Dos/HelloWorld, writable: true, seed: {a: %s}}\nsteps: [launch]\n" % SEED)
        with self.assertRaisesRegex(ScenarioError, "writable"):
            Scenario(path)

    def test_bad_seeds_are_refused(self):
        outside = os.path.join(self.d, "outside")
        with open(outside, "w") as f:
            f.write("x")
        repo = os.path.join(self.d, "repo")
        os.makedirs(os.path.join(repo, "data"))
        os.symlink(outside, os.path.join(repo, "data", "link"))
        with open(os.path.join(repo, "data", "f"), "w") as f:
            f.write("x")
        bad = ["[a]", "a", "{}", "{/etc/a: data/f}", "{../a: data/f}", "{'RAM:a': data/f}", "{a//b: data/f}",
               "{a: 5}", "{a: %s}" % outside, "{a: ../outside}", "{a: data/link}", "{a: data/nothing}",
               "{a: data}", "{a: data/f, A: data/f}"]
        with mock.patch.object(scenario, "ROOT", repo):
            self.scn("[launch]", app_extra="seed: {a: data/f}")
            for seed in bad:
                with self.assertRaisesRegex(ScenarioError, "r.yaml.*seed", msg=seed):
                    self.scn("[launch]", app_extra="seed: " + seed)

    def test_seed_changes_cache_key(self):
        repo = os.path.join(self.d, "repo")
        os.makedirs(repo)
        keys = []
        with mock.patch.object(scenario, "ROOT", repo):
            for data in (b"one", b"two"):
                with open(os.path.join(repo, "f"), "wb") as f:
                    f.write(data)
                keys.append(self.scn("[launch]", app_extra="seed: {a: f}").cache_key(BUILD))
        self.assertNotEqual(*keys)

    def test_the_files_of_the_app_change_the_cache_key(self):
        """Another font in the app's directory: 3.1 has to run again."""
        def key():
            return self.scn("[launch]").cache_key(BUILD)
        first = key()
        self.assertEqual(key(), first)
        font = os.path.join(self.app, "bin", "font")
        with open(font, "wb") as f:
            f.write(b"one")
        with_font = key()
        self.assertNotEqual(with_font, first)
        with open(font, "wb") as f:
            f.write(b"three")
        self.assertNotEqual(key(), with_font)

    def test_needs_names_what_is_missing(self):
        with open(os.path.join(self.app, "bin", "Font"), "wb") as f:
            f.write(b"font")
        self.assertEqual(self.scn("[launch]").missing_needs(), [])
        scn = self.scn("[launch]", app_extra="needs: [BIN/font, bin/other]")
        self.assertEqual(scn.missing_needs(), ["bin/other"])

    def test_bad_needs_are_refused(self):
        for needs in ("a", "[]", "[5]", "[../a]", "['RAM:a']"):
            with self.assertRaisesRegex(ScenarioError, "r.yaml.*needs", msg=needs):
                self.scn("[launch]", app_extra="needs: " + needs)
        path = os.path.join(self.d, "n.yaml")
        with open(path, "w") as f:
            f.write("app: {sample: Tests/Dos/HelloWorld, needs: [a]}\nsteps: [launch]\n")
        with self.assertRaisesRegex(ScenarioError, "needs"):
            Scenario(path)

    def test_restart_step_changes_cache_key(self):
        self.assertNotEqual(self.scn("[launch]").cache_key(BUILD), self.scn("[launch, restart]").cache_key(BUILD))


class Seeding(Base):
    def test_seed_replaces_and_creates_without_regard_to_case(self):
        os.makedirs(os.path.join(self.app, "Data"))
        with open(os.path.join(self.app, "Data", "Doc"), "wb") as f:
            f.write(b"shipped")
        copy = os.path.join(self.d, "copy")
        shutil.copytree(self.app, copy)
        self.scn("[launch]", app_extra="seed: {data/doc: %s, data/new/x: %s}" % (SEED, SEED)).seed_into(copy)
        self.assertEqual(sorted(os.listdir(copy)), ["Data", "bin"])
        self.assertEqual(sorted(os.listdir(os.path.join(copy, "Data"))), ["Doc", "new"])
        for rel in ("Data/Doc", "Data/new/x"):
            with open(os.path.join(copy, rel), "rb") as f:
                self.assertEqual(f.read(), SEED_DATA)

    def test_seed_replaces_a_read_only_file(self):
        shipped = os.path.join(self.app, "doc")
        with open(shipped, "wb") as f:
            f.write(b"shipped")
        os.chmod(shipped, 0o444)
        copy = os.path.join(self.d, "copy")
        shutil.copytree(self.app, copy)
        self.scn("[launch]", app_extra="seed: {doc: %s}" % SEED).seed_into(copy)
        with open(os.path.join(copy, "doc"), "rb") as f:
            self.assertEqual(f.read(), SEED_DATA)
        self.assertTrue(os.access(os.path.join(copy, "doc"), os.W_OK), "the app can save over it")
        with open(shipped, "rb") as f:
            self.assertEqual(f.read(), b"shipped")
        self.assertEqual(os.stat(shipped).st_mode & 0o777, 0o444)

    def test_seed_does_not_write_through_links(self):
        outside = os.path.join(self.d, "outside")
        os.makedirs(outside)
        with open(os.path.join(outside, "f"), "w") as f:
            f.write("keep")
        os.symlink(outside, os.path.join(self.app, "linkdir"))
        os.symlink(os.path.join(outside, "f"), os.path.join(self.app, "linkfile"))
        before = tree_hashes(outside)
        for target in ("linkdir/f", "linkfile"):
            with self.assertRaisesRegex(ValueError, "symbolic link", msg=target):
                self.scn("[launch]", app_extra="seed: {%s: %s}" % (target, SEED)).seed_into(self.app)
        self.assertEqual(tree_hashes(outside), before)

    def test_the_seed_is_the_original_of_a_seeded_path(self):
        with open(os.path.join(self.app, "shipped"), "wb") as f:
            f.write(b"as delivered")
        scn = self.scn("[launch]", app_extra="seed: {data/Doc: %s}" % SEED)
        copy = os.path.join(self.d, "copy")
        shutil.copytree(self.app, copy)
        scn.seed_into(copy)
        entry = appfiles.normalise("DATA/doc")
        bdir = os.path.join(self.d, "b")
        with self.assertRaisesRegex(ValueError, "was not changed by the app"):
            appfiles.collect(copy, [entry], bdir, True, baseline=scn.original_file)
        with open(os.path.join(copy, "data", "Doc"), "ab") as f:
            f.write(b"saved")
        appfiles.collect(copy, [entry], bdir, True, baseline=scn.original_file)
        with self.assertRaisesRegex(ValueError, "was not changed by the app"):
            appfiles.collect(copy, [appfiles.normalise("shipped")], bdir, True, baseline=scn.original_file)


class Restart(Base):
    def run_lxa(self, scn, mode="-"):
        out = os.path.join(self.d, "out-" + scn.name)
        r = subprocess.run([sys.executable, "-c", CHILD, self.meta, self.apps, scn.path, out, mode],
                           env=dict(os.environ, PYTHONPATH=TOOLS, LXA_APPS=self.apps), capture_output=True,
                           timeout=120)
        self.assertEqual(r.returncode, 0, r.stderr.decode("latin-1")[-3000:])
        with open(os.path.join(out, "result.json")) as f:
            return json.load(f), out

    def read(self, out, rel):
        with open(os.path.join(out, rel), encoding="latin-1") as f:
            return f.read()

    def assert_ok(self, result):
        self.assertTrue(result["ok"], result["steps"])

    def test_restart_keeps_saved_files(self):
        # the first run renames the seeded file; the second cannot, and says so
        scn = self.scn("[launch, restart, {wait_output: \"Can't rename\"}, "
                       "{snapshot: {name: after, screen: false, files: [bin/kept.p]}}]",
                       program=os.path.join(C_DIR, "Rename"), args="data.p TO kept.p",
                       app_extra="seed: {bin/data.p: %s}" % SEED)
        result, out = self.run_lxa(scn)
        self.assert_ok(result)
        records = json.loads(self.read(out, "after/meta.json"))["app_files"]
        self.assertEqual(records[0]["sha256"], hashlib.sha256(SEED_DATA).hexdigest())

    def test_restart_keeps_sys_and_ram(self):
        # the reference goes on running: what the first run left in S:,
        # ENVARC:, LIBS:, ENV:, T: and RAM: is there for the second
        for d in ("S:", "ENVARC:", "LIBS:", "ENV:", "T:", "RAM:"):
            with self.subTest(d):
                # MakeDir says nothing when it made the drawer
                scn = self.scn("[launch, restart, {wait_output: already exists}, {frames: 25}, "
                               "{snapshot: {name: s, screen: false}}]",
                               program=os.path.join(C_DIR, "MakeDir"), args=d + "kept")
                # the second scenario run is a first start again
                for _ in range(2):
                    result, out = self.run_lxa(scn)
                    self.assert_ok(result)
                    self.assertEqual(self.read(out, "s/stdout.txt"), d + "kept already exists\n")

    def test_restart_does_not_put_the_prefs_back(self):
        # `prefs:` are installed once, before the first run
        scn = self.scn("[launch, {wait_output: Deleted}, restart, {wait_output: No file}]",
                       program=os.path.join(C_DIR, "Delete"), args="ENV:Sys/#?.prefs")
        with open(scn.path, "a") as f:
            f.write("prefs: tests/prefs/fontpal\n")
        result, _ = self.run_lxa(Scenario(scn.path))
        self.assert_ok(result)

    def test_the_clock_goes_on_over_a_restart(self):
        # the first run ends at 00:01; for the second that is tomorrow
        scn = self.scn("[launch, {frames: 3500}, restart, {frames: 3500}]",
                       program=os.path.join(C_DIR, "Wait"), args="UNTIL 00:01")
        result, _ = self.run_lxa(scn)
        self.assert_ok(result)
        self.assertIsNone(result["exit_code"], "it is 00:01 again")

    def test_no_fast_memory(self):
        for extra, some in (("", True), ("fast: false", False)):
            scn = self.scn("[launch, {frames: 100}, {snapshot: {name: s, screen: false}}]", app_extra=extra,
                           program=os.path.join(C_DIR, "Avail"), args="FAST")
            result, out = self.run_lxa(scn)
            self.assert_ok(result)
            with open(os.path.join(out, "s", "stdout.txt")) as f:
                free = int(f.read())
            self.assertEqual(free > 1 << 20, some, free)

    def test_commands_before_the_program(self):
        """They run in the shell the program starts from, in its drawer; the
        exit code is the program's."""
        scn = self.scn("[launch, {wait_output: Deleted}, {frames: 50}, {snapshot: {name: s, screen: false}}]",
                       app_extra="before: ['Echo >made one', 'Type made', 'Alias', 'Stack'], stack: 20000",
                       program=os.path.join(C_DIR, "Delete"), args="made")
        result, out = self.run_lxa(scn)
        self.assert_ok(result)
        text = self.read(out, "s/stdout.txt")
        self.assertRegex(text, r"(?s)one\n.*made +Deleted")
        self.assertEqual(result["exit_code"], 0)

    def test_menu_of_the_active_window(self):
        scn = self.scn("[launch, {wait_window: Second}, {frames: 10}, {menu: Second/Pick}, {wait_output: picked in the second}]",
                       program=os.path.join(BUILD, "target", "samples", "Samples", "Tests", "Intuition", "MenuActive"))
        result, _ = self.run_lxa(scn)
        self.assert_ok(result)
        self.assertEqual(result["exit_code"], 0)

    def test_the_app_has_the_reference_s_path_names(self):
        # Assign prints what NameFromLock() gives
        scn = self.scn("[launch, {frames: 100}, {snapshot: {name: s, screen: false}}]",
                       program=os.path.join(C_DIR, "Assign"))
        result, out = self.run_lxa(scn)
        self.assert_ok(result)
        self.assertRegex(self.read(out, "s/stdout.txt"), r"(?m)^RDDAPP +LXAREF:rddapp$")

    def test_the_app_sees_the_reference_s_drives(self):
        """LXAREF is the volume in DH2, no drive of its own; HOME: and CWD: are lxa's."""
        scn = self.scn("[launch, {frames: 100}, {snapshot: {name: s, screen: false}}]", args="all",
                       program=os.path.join(TESTS_DIR, "Probes", "dos", "devlist"))
        result, out = self.run_lxa(scn)
        self.assert_ok(result)
        entries = re.findall(r"(?m)^type (\d+) task \w+ name (.*)$", self.read(out, "s/stdout.txt"))
        drives = {name for kind, name in entries if kind == "0"}        # DLT_DEVICE
        volumes = {name for kind, name in entries if kind == "2"}       # DLT_VOLUME
        # DH1 is there where the applications are installed
        self.assertEqual({d for d in drives if d[:2] in ("DH", "HO", "CW", "LX", "RA")} - {"DH1"}, {"DH2", "RAM"})
        self.assertEqual(volumes - {"APPS"}, {"System", "Ram Disk", "LXAREF"})

    def test_when_pixel_outside_of_the_window(self):
        steps = "[launch, {wait_window: Second}, {frames: 10}, " \
                "{snapshot: {name: s, window: Second, when_pixel: {xy: [%d, %d], pen: 0}}}]"
        program = os.path.join(TESTS_DIR, "Intuition", "MenuActive")
        result, _ = self.run_lxa(self.scn(steps % (639, 255), program=program))
        self.assertIn("outside", result["steps"][-1]["error"])

    def test_another_program_of_the_app(self):
        scn = self.scn("[launch, {frames: 100}]", app_extra="program: bin/Other", args="FAST")
        shutil.copy(os.path.join(C_DIR, "Avail"), os.path.join(self.app, "bin", "Other"))
        result, _ = self.run_lxa(Scenario(scn.path))
        self.assert_ok(result)
        for bad in ("/up", "SYS:C/Avail"):
            with self.assertRaises(ScenarioError):
                self.scn("[launch]", app_extra="program: '%s'" % bad)

    def test_output_and_exit_status_across_restart(self):
        scn = self.scn("[launch, {wait_output: Deleted}, restart, {wait_output: No file}, {frames: 25}, "
                       "{snapshot: {name: after, screen: false}}]",
                       program=os.path.join(C_DIR, "Delete"), args="data.p",
                       app_extra="seed: {bin/data.p: %s}" % SEED)
        result, out = self.run_lxa(scn)
        self.assert_ok(result)
        self.assertRegex(self.read(out, "after/stdout.txt"), r"(?s)^data.p +Deleted\nNo file to delete\n$")
        self.assertEqual(result["exit_code"], 5, "the status of the second run")

    def test_wait_output_after_restart_sees_the_new_run_only(self):
        scn = self.scn("[launch, {wait_output: Deleted}, restart, {wait_output: {text: Deleted, timeout: 1000}}]",
                       program=os.path.join(C_DIR, "Delete"), args="data.p",
                       app_extra="seed: {bin/data.p: %s}" % SEED)
        result, _ = self.run_lxa(scn)
        self.assertEqual([s["ok"] for s in result["steps"]], [True, True, True, False])

    def test_trace_covers_both_runs(self):
        scn = self.scn("[{trace: 'dos.library:Write'}, launch, {wait_output: Hello}, restart, "
                       "{wait_output: Hello}, {frames: 25}]",
                       program=os.path.join(TESTS_DIR, "Dos", "HelloWorld"))
        result, out = self.run_lxa(scn)
        self.assert_ok(result)
        calls = tracediff.reduce_calls(tracediff.load(os.path.join(out, "trace.jsonl")))
        self.assertEqual([c["name"] for c in calls], ["Write", "Write"])

    def test_a_trace_step_after_restart_keeps_the_earlier_run(self):
        scn = self.scn("[{trace: 'dos.library:Write'}, launch, {wait_output: Hello}, restart, "
                       "{trace: 'dos.library:Write'}, {frames: 25}]",
                       program=os.path.join(TESTS_DIR, "Dos", "HelloWorld"))
        result, out = self.run_lxa(scn)
        self.assert_ok(result)
        recs = tracediff.load(os.path.join(out, "trace.jsonl"))
        marks = [i for i, r in enumerate(recs) if r.get("restart")]
        self.assertEqual(len(marks), 1, recs)
        self.assertEqual([c["name"] for c in tracediff.reduce_calls(recs[:marks[0]])], ["Write"])

    def test_failed_trace_start_after_restart_is_a_failed_step(self):
        scn = self.scn("[{trace: 'dos.library:Write'}, launch, {wait_output: Hello}, restart]",
                       program=os.path.join(TESTS_DIR, "Dos", "HelloWorld"))
        result, out = self.run_lxa(scn, "second-trace-fails")
        self.assertFalse(result["ok"])
        self.assertIn("cannot start the relay trace", result["steps"][-1]["error"])
        calls = tracediff.reduce_calls(tracediff.load(os.path.join(out, "trace.jsonl")))
        self.assertEqual([c["name"] for c in calls], ["Write"])

    def test_survivor_fails_the_step(self):
        scn = self.scn("[launch, {wait_output: running}, restart, {frames: 1}]",
                       program=os.path.join(TESTS_DIR, "Dos", "Stubborn"))
        t0 = time.time()
        result, _ = self.run_lxa(scn)
        self.assertLess(time.time() - t0, 30)
        self.assertFalse(result["ok"])
        self.assertEqual(len(result["steps"]), 3, "the scenario ends there")
        self.assertIn("program did not exit", result["steps"][-1]["error"])

    def test_failed_second_launch_fails_the_step_and_closes(self):
        scn = self.scn("[launch, restart, {frames: 1}]", program=os.path.join(C_DIR, "Delete"), args="x")
        result, _ = self.run_lxa(scn, "second-launch-fails")
        self.assertFalse(result["ok"])
        self.assertEqual(len(result["steps"]), 2)
        self.assertIn("cannot load it again", result["steps"][-1]["error"])

    def test_seed_reaches_the_app(self):
        scn = self.scn("[launch, {wait_output: end.}, {snapshot: {name: s, screen: false}}]",
                       program=os.path.join(C_DIR, "Type"), args="data/seeded.p",
                       app_extra="seed: {bin/data/seeded.p: %s}" % SEED)
        result, out = self.run_lxa(scn)
        self.assert_ok(result)
        self.assertIn(SEED_DATA.decode(), self.read(out, "s/stdout.txt"))

    def test_original_app_dir_is_untouched(self):
        with open(os.path.join(self.app, "bin", "data.p"), "wb") as f:
            f.write(b"shipped")
        scn = self.scn("[launch, {wait_output: Deleted}, restart, {wait_output: No file}]",
                       program=os.path.join(C_DIR, "Delete"), args="data.p",
                       app_extra="seed: {bin/data.p: %s, bin/new/x: %s}" % (SEED, SEED))
        before = tree_hashes(self.app)
        result, _ = self.run_lxa(scn)
        self.assert_ok(result)
        self.assertEqual(tree_hashes(self.app), before)


class FakeAgent:
    """What backend_ref needs of lxaprobe: RUN writes the program's output,
    QUIT answers as `quits` says (a reply list or an error)."""

    def __init__(self, exch, quits=(), fail_run=0, pens=(), window=None):
        self.pens = list(pens)
        self.screens = [{"windows": [window]}] if window else []
        self.exch, self.quits, self.fail_run = exch, list(quits), fail_run
        self.cmds, self.runs, self.closed, self.traced = [], 0, False, []

    def write(self, name, text):
        with open(os.path.join(self.exch, name), "w") as f:
            f.write(text)

    def cmd(self, line, timeout=60):
        self.cmds.append(line)
        verb = line.split()[0]
        if verb == "RUN":
            self.runs += 1
            if self.runs == self.fail_run:
                raise backend_ref.AgentError("RUN -> ERR cannot load")
            self.write("rdd-stdout.txt", "run %d\n" % self.runs)
            self.traced.append(json.dumps({"lib": "dos.library", "lvo": -48, "task": "p", "ret": self.runs}))
        elif verb == "QUIT":
            reply = self.quits.pop(0)
            if isinstance(reply, str):
                raise backend_ref.AgentError("%s -> ERR %s" % (line, reply))
            return reply
        elif verb == "WAIT_PIXEL":      # a cursor that is off again when the pixels are read
            with open(os.path.join(self.exch, "rdd-snap.bin"), "wb") as f:
                f.write(b"LXASNAP1 2 1 1 2\n" + bytes(6) + bytes([0, self.pens.pop(0)]))
        elif verb == "DUMP_TREE":
            self.write("rdd-tree.json", json.dumps({"schema": "lxa-tree/1", "backend": "ref", "screens": self.screens}))
        elif verb == "TEXT_DUMP":
            self.write("rdd-text.jsonl", "")
        elif verb == "TRACE":
            self.traced = []
        elif verb == "TRACE_DUMP":
            self.write("rdd-trace.jsonl", "".join(ln + "\n" for ln in self.traced))
        return []

    def close(self):
        self.closed = True


class Reference(Base):
    def run_ref(self, steps, app_extra="", **agent_args):
        refsys = os.path.join(self.d, "refsys")
        exch = os.path.join(refsys, "inst", "99", "exchange")
        self.agent = FakeAgent(exch, **agent_args)
        scn = self.scn(steps, app_extra=app_extra)
        out = os.path.join(self.d, "ref-out")
        done = subprocess.CompletedProcess([], 0, "", "")
        with mock.patch.object(backend_ref, "REFSYS", refsys), \
                mock.patch.object(backend_ref, "take_instance", return_value=(99, io.StringIO())), \
                mock.patch.object(backend_ref, "Agent", return_value=self.agent), \
                mock.patch.object(backend_ref, "refsys_fingerprint", return_value="fake"), \
                mock.patch.object(backend_ref.subprocess, "run", return_value=done), \
                contextlib.redirect_stdout(io.StringIO()):
            return backend_ref.run(scn, out, build=BUILD, use_cache=False), out

    def verbs(self):
        return [c.split()[0] for c in self.agent.cmds if c.split()[0] in ("RUN", "QUIT", "ASSIGN", "TEXT_START")]

    def test_restart_quits_and_runs_again(self):
        result, out = self.run_ref("[{trace: 'dos.library:Write'}, launch, restart, {wait_output: run 2}, "
                                   "{snapshot: {name: s, screen: false}}]", quits=[["SURVIVOR no"]])
        self.assertTrue(result["ok"], result)
        self.assertEqual(self.verbs(), ["ASSIGN", "TEXT_START", "RUN", "QUIT", "TEXT_START", "RUN"])
        with open(os.path.join(out, "s", "stdout.txt")) as f:
            self.assertEqual(f.read(), "run 1\nrun 2\n")
        recs = tracediff.load(os.path.join(out, "trace.jsonl"))
        self.assertEqual([r.get("ret", "restart") for r in recs], [1, "restart", 2])

    def test_a_cursor_that_blinks_too_early_is_taken_again(self):
        steps = "[launch, {snapshot: {name: s, when_pixel: {xy: [1, 0], pen: 1}}}]"
        result, out = self.run_ref(steps, pens=[0, 0, 1])
        self.assertTrue(result["ok"], result)
        self.assertEqual(self.agent.pens, [])
        self.assertEqual(bundle.read_palette_png(os.path.join(out, "s", "screen.png"))[2], bytes([0, 1]))
        result, _ = self.run_ref(steps, pens=[0] * backend_ref.WHEN_PIXEL_TRIES)
        self.assertIn("was gone", result["steps"][-1]["error"])

    def test_a_blinking_cursor_in_a_window_snapshot(self):
        """when_pixel counts in the screen, the pixels of a window in the window."""
        steps = "[launch, {snapshot: {name: s, window: w, when_pixel: {xy: [%d, 20], pen: 1}}}]"
        window = {"title": "w", "left": 10, "top": 20, "width": 2, "height": 1}
        result, out = self.run_ref(steps % 11, pens=[0, 1], window=window)
        self.assertTrue(result["ok"], result)
        self.assertEqual(self.agent.pens, [])
        self.assertEqual(bundle.read_palette_png(os.path.join(out, "s", "screen.png"))[2], bytes([0, 1]))
        result, _ = self.run_ref(steps % 1, pens=[1], window=window)
        self.assertIn("outside", result["steps"][-1]["error"])

    def test_hidden_area(self):
        step = "[launch, {snapshot: {name: s, when_pixel: {xy: [1, 0], pen: 1}, hide: %s}}]"
        result, out = self.run_ref(step % "[{xy: [1, 0], size: [1, 1], why: clock}]", pens=[1])
        self.assertTrue(result["ok"], result)
        self.assertEqual(bundle.read_palette_png(os.path.join(out, "s", "screen.png"))[2], bytes([0, 0]))
        result, _ = self.run_ref(step % "[{xy: [1, 0], size: [2, 1], why: clock}]", pens=[1])
        self.assertIn("outside", result["steps"][-1]["error"])
        with open(os.path.join(out, "s", "meta.json")) as f:
            self.assertEqual(json.load(f)["hide"], [{"xy": [1, 0], "size": [1, 1], "why": "clock"}])
        with self.assertRaisesRegex(ScenarioError, "screen: false"):
            self.scn("[launch, {snapshot: {name: s, screen: false, hide: [{xy: [1, 0], size: [1, 1], why: clock}]}}]")
        for bad in ("[{xy: [1, 0], size: [1, 1]}]", "[{xy: [1, 0], size: [0, 1], why: clock}]", "clock"):
            with self.assertRaises(ScenarioError):
                self.scn(step % bad)

    def test_ignore_tick(self):
        step = "[launch, {snapshot: {name: s, when_pixel: {xy: [1, 0], pen: 1}, ignore_tick: %s}}]"
        result, out = self.run_ref(step % "sometimes set", pens=[1])
        self.assertTrue(result["ok"], result)
        with open(os.path.join(out, "s", "meta.json")) as f:
            self.assertEqual(json.load(f)["ignore_tick"], "sometimes set")
        for bad in ("true", '""', "[why]"):
            with self.assertRaisesRegex(ScenarioError, "ignore_tick"):
                self.scn(step % bad)

    def test_by_colour(self):
        step = "[launch, {snapshot: {name: s, when_pixel: {xy: [1, 0], pen: 1}, by_colour: %s}}]"
        result, out = self.run_ref(step % "the order differs", pens=[1])
        self.assertTrue(result["ok"], result)
        with open(os.path.join(out, "s", "meta.json")) as f:
            self.assertEqual(json.load(f)["by_colour"], "the order differs")
        for bad in ("true", '""'):
            with self.assertRaisesRegex(ScenarioError, "by_colour"):
                self.scn(step % bad)

    def test_no_fast_memory(self):
        """`fast: false`: the helper runs once, before the first launch, and
        keeps the memory over a restart."""
        result, _ = self.run_ref("[launch, restart]", quits=[["SURVIVOR no"]], app_extra="fast: false")
        self.assertTrue(result["ok"], result)
        runs = [c for c in self.agent.cmds if c.startswith("RUN")]
        self.assertEqual([c.startswith("RUN SYS:System/NoFastMem") for c in runs], [True, False, False])

    def test_commands_before_the_program(self):
        result, _ = self.run_ref("[launch]", app_extra="before: ['Path M2: ADD']")
        self.assertTrue(result["ok"], result)
        self.assertIn('LXAREF:bin/RunScript CD "RDDAPP:restartapp/bin";;Path M2: ADD;;'
                      '"RDDAPP:restartapp/bin/nothing"', "\n".join(self.agent.cmds))
        self.assertTrue(os.path.isfile(os.path.join(self.agent.exch, "bin", "RunScript")))

    def test_nothing_running_means_it_exited(self):
        result, _ = self.run_ref("[launch, quit, restart]", quits=[["SURVIVOR no"], "nothing running"])
        self.assertTrue(result["ok"], result)
        self.assertEqual(self.agent.runs, 2)

    def test_survivor_fails_the_step(self):
        result, _ = self.run_ref("[launch, restart, restart]", quits=[["SURVIVOR yes"]])
        self.assertIn("program did not exit", result["steps"][-1]["error"])
        self.assertEqual((len(result["steps"]), self.agent.runs, self.agent.closed), (2, 1, True))

    def test_other_quit_errors_fail_the_step(self):
        result, _ = self.run_ref("[launch, restart]", quits=["timeout"])
        self.assertFalse(result["ok"])
        self.assertEqual(self.agent.runs, 1)

    def test_failed_second_launch(self):
        result, _ = self.run_ref("[launch, restart, {frames: 1}]", quits=[["SURVIVOR no"]], fail_run=2)
        self.assertEqual((result["ok"], len(result["steps"]), self.agent.closed), (False, 2, True))


if __name__ == "__main__":
    unittest.main()
