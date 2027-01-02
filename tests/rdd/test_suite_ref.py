"""`suite-ref --lxa-check` says how a program's run died (Task S5): the return
code or signal of the child process and what it wrote to stderr."""
import contextlib
import io
import json
import os
import signal
import subprocess
import tempfile
import types
import unittest
from unittest import mock

from rdd import captures, suite_ref
from test_compare import UNUSABLE

BUILD = os.path.abspath(os.environ.get("LXA_BUILD", os.path.join(suite_ref.ROOT, "build")))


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
            args = types.SimpleNamespace(build=tmp, filter=None, shard=None, pixels=False, jobs=1, timeout=1000)
            out = io.StringIO()
            with mock.patch.object(suite_ref, "programs", lambda build: [prog]), \
                    mock.patch.object(suite_ref.subprocess, "run", child(-signal.SIGBUS, "why it died\n")), \
                    contextlib.redirect_stdout(out):
                self.assertEqual(suite_ref.lxa_check(args), 1)
        self.assertIn("SIGBUS", out.getvalue())
        self.assertIn("why it died", out.getvalue())


class ThirdPartyLibraryTest(unittest.TestCase):
    """Probes of third-party libraries (Task S14): lxa ships some of them, an
    installed application has others."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="rdd-suite-ref-")
        self.addCleanup(tmp.cleanup)
        self.tmp = tmp.name
        p = mock.patch.object(suite_ref, "APPS_DIR", self.tmp)
        p.start()
        self.addCleanup(p.stop)

    def file(self, name, text=""):
        path = os.path.join(self.tmp, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(text)
        return path

    def program(self, name, **kw):
        return dict({"name": name, "host": self.file(name), "expected": "", "src": ""}, **kw)

    def test_the_markers_of_a_probe(self):
        src = self.file("p.c", "/* rdd: app library App/libs/b.library */\n")
        self.assertEqual(suite_ref.probe_libs(src), [os.path.join(self.tmp, "App/libs/b.library")])
        self.assertEqual(suite_ref.probe_libs(self.file("q.c", "/* nothing */")), [])

    def test_without_the_apps_library_the_probe_is_skipped_and_named(self):
        lib = os.path.join(self.tmp, "App/libs/b.library")
        progs = [self.program("one", libs=[lib]), self.program("two")]
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual([p["name"] for p in suite_ref._runnable(progs)], ["two"])
        self.assertRegex(out.getvalue(), r"^SKIP one: \S+App/libs/b\.library missing")
        self.file("App/libs/b.library")
        self.assertEqual(suite_ref._runnable(progs), progs)

    def test_without_the_app_its_test_is_skipped_and_named(self):
        src = self.file("t/main.c", "/* rdd: needs app App/Prog */\n")
        self.assertEqual(suite_ref.program_app(src), os.path.join(self.tmp, "App/Prog"))
        self.assertIsNone(suite_ref.program_app(self.file("u/main.c", "/* nothing */")))
        progs = [self.program("one", app=suite_ref.program_app(src)), self.program("two", app=None)]
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual([p["name"] for p in suite_ref._runnable(progs)], ["two"])
        self.assertRegex(out.getvalue(), r"^SKIP one: \S+App/Prog missing")
        self.file("App/Prog")
        self.assertEqual(suite_ref._runnable(progs), progs)

    def test_another_library_is_another_capture(self):
        lib = self.file("App/libs/b.library", "old")
        p = self.program("one", libs=[lib])
        before = suite_ref._key(p)
        self.file("App/libs/b.library", "new")
        self.assertNotEqual(suite_ref._key(p), before)

    def test_the_reference_runs_such_a_probe_alone(self):
        lib = self.file("App/libs/b.library")
        progs = [self.program("one"), self.program("two", libs=[lib]), self.program("three")]
        chunks = []

        def chunk(part, _timeout, _profile="aga"):
            chunks.append([p["name"] for p in part])
            return {p["name"]: {"name": p["name"], "status": "exit", "rc": 0, "stdout": ""} for p in part}
        with mock.patch.object(suite_ref, "run_ref_chunk", chunk), \
                mock.patch.object(suite_ref, "CACHE", os.path.join(self.tmp, "cache")), \
                mock.patch.object(suite_ref, "refsys_fingerprint", lambda _profile: "fp"), \
                mock.patch.object(suite_ref.subprocess, "run"):     # builds the reference system
            suite_ref.run_ref(progs, 1, 1000, use_cache=False)
        self.assertEqual(sorted(chunks), [["one", "three"], ["two"]])


class WaitExitTest(unittest.TestCase):
    """A program that waits for the host directory's answer goes on with the next
    access to that directory; only one that does not is hung."""

    def agent(self, answers):
        class Agent:
            log = []

            def cmd(self, line, timeout=0):
                self.log.append(line)
                if line.startswith("WAIT_EXIT"):
                    a = answers.pop(0)
                    if isinstance(a, str):
                        raise suite_ref.AgentError("%s -> ERR %s" % (line, a))
                    return ["RC %d" % a, "OK"]
                return ["OK"]
        return Agent()

    def test_the_usual_end(self):
        agent = self.agent([5])
        self.assertEqual(suite_ref.wait_exit(agent, 20000), (5, False))
        self.assertEqual(agent.log, ["WAIT_EXIT 20000"])

    def test_a_lost_answer(self):
        agent = self.agent(["timeout", 0])
        # told, and with little time for the rest: a slow program does not pass
        self.assertEqual(suite_ref.wait_exit(agent, 20000), (0, True))
        self.assertEqual(agent.log, ["WAIT_EXIT 20000", "TEXT_DUMP out/wake.txt", "WAIT_EXIT 3000"])

    def test_a_hang(self):
        with self.assertRaisesRegex(suite_ref.AgentError, "timeout"):
            suite_ref.wait_exit(self.agent(["timeout", "timeout"]), 1000)

    def test_a_crash_is_told_at_once(self):
        agent = self.agent(["held"])
        with self.assertRaisesRegex(suite_ref.AgentError, "held"):
            suite_ref.wait_exit(agent, 1000)
        self.assertEqual(agent.log, ["WAIT_EXIT 1000"])


class OriginalLookTest(unittest.TestCase):
    """A probe that prints what the fonts and images of AmigaOS 3.1 look like."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="rdd-suite-ref-")
        self.addCleanup(tmp.cleanup)
        self.tmp = tmp.name
        self.look = os.path.join(self.tmp, "look", "original.look")
        os.mkdir(os.path.dirname(self.look))
        env = mock.patch.dict(os.environ, LXA_PRIVATE_GOLDENS=self.tmp)
        env.start()
        self.addCleanup(env.stop)
        root = mock.patch.object(captures, "ROOT", os.path.join(self.tmp, "repo"))
        root.start()
        self.addCleanup(root.stop)
        self.expected = os.path.join(self.tmp, "repo", "tests", "probes", "x", "p.ref.out")
        self.whole = os.path.join(self.tmp, "probes", "x", "p.ref.out")
        self.host = os.path.join(self.tmp, "p")
        open(self.host, "w").close()

    def outputs(self, text, *parts, whole=None):
        """A program with these parts and the expected output `text`; `whole`: with this one in the private captures"""
        for path, t in ((self.expected, text), (self.whole, whole)):
            os.makedirs(os.path.dirname(path), exist_ok=True)
            if t is not None:
                with open(path, "w") as f:
                    f.write(t)
        marker = "/*\n * rdd: original look (x)\n%s */" % "".join(" * rdd: the look is in %s\n" % p for p in parts)
        return {"name": "Tests/Probes/x/p", "host": self.host, "probe": True, "expected": self.expected,
                "look": suite_ref.original_look(self.source(marker))}

    def source(self, text):
        src = os.path.join(self.tmp, "p.c")
        with open(src, "w") as f:
            f.write(text)
        return src

    def test_the_marker(self):
        for text, want in (("/*\n * rdd: original look (prints glyphs)\n * rdd: the look is in hash=\\w+\n"
                            " * rdd: the look is in ^  [01]+$ under ^text\n */", [("hash=\\w+", None), ("^  [01]+$", "^text")]),
                           ("/* the original look */", None)):
            got = suite_ref.original_look(self.source(text))
            self.assertEqual(got and [(p.pattern, under and under.pattern) for p, under in got], want)

    def test_reads_pixels(self):
        for text, want in (("x = ReadPixel(rp, 1, 2);", True), ("p = bm->Planes[0];", True), ("Text(rp, s, 1);", False),
                           ('#include "q.h"\n', True), ('#include "none.h"\n', False), ('#include "colorfont.h"\n', True)):
            with open(os.path.join(self.tmp, "q.h"), "w") as f:
                f.write('#include "p.c"\n#define DOT(x) ReadPixelLine8(x)\n')
            self.assertEqual(suite_ref.reads_pixels(self.source(text)), want, text)

    def test_a_marker_that_says_nothing_or_too_much(self):
        for text in ("/* rdd: original look (prints glyphs)\n */", "/*\n * rdd: the look is in x\n */",
                     "/*\n * rdd: original look (x)\n * rdd: the look is in (\n */",
                     "/*\n * rdd: original look (x)\n * rdd: the look is in x*\n */"):
            with self.assertRaisesRegex(ValueError, "p.c: "):
                suite_ref.original_look(self.source(text))

    def check(self, stdout, rc=0):
        """lxa_check() of a marked probe that prints `stdout` on lxa -> (exit code, output, --original-look?)"""
        prog = self.outputs("size 8\n******\nother\n  0110\nhash * at 3\n", "^  [01]+$ under ^size", "(?<=^hash )\\d+")
        result = json.dumps({"name": prog["name"], "status": "exit", "rc": rc, "stdout": stdout})
        a = mock.Mock(build="/nonexistent", filter=None, shard=None, pixels=False, jobs=1, timeout=1000)
        with mock.patch.object(suite_ref, "programs", return_value=[prog]), \
                mock.patch.object(suite_ref.subprocess, "run", side_effect=child(0, result=result)) as run, \
                contextlib.redirect_stdout(io.StringIO()) as out:
            rc = suite_ref.lxa_check(a)
        return rc, out.getvalue(), "--original-look" in run.call_args[0][0]

    def test_without_that_look_the_rest_is_compared(self):
        same = "size 8\n  0110\nother\n  0110\nhash 12 at 3\n"
        own = "size 8\n  1001\nother\n  0110\nhash 777 at 3\n"
        rc, out, original = self.check(own)
        self.assertEqual((rc, original), (0, False), out)
        self.assertIn("PART Tests/Probes/x/p: no look/original.look", out)
        self.assertIn("not compared, or only in part: 2 of 5 lines (2, 5)\n", out)
        for wrong in (own.replace("size 8", "size 9"), own.replace("at 3", "at 4"), own.replace("other\n  0110", "other\n  0111"),
                      own.replace("  1001\n", ""), own.replace("  1001\n", "  1001\n  1001\n"), own.replace("1001", "10011"),
                      own + "more\n"):
            self.assertEqual(self.check(wrong)[0], 1, wrong)
        self.assertEqual(self.check(own, rc=5)[0], 1)
        open(self.look, "w").close()
        rc, out, original = self.check(own)
        self.assertEqual((rc, original), (0, False), out)
        self.assertIn("PART Tests/Probes/x/p: no %s; " % self.whole, out)
        self.outputs(None, "x", whole=same)
        rc, out, original = self.check(own)
        self.assertEqual((rc, original), (1, True), "with the look of 3.1 every line counts")
        self.assertNotIn("PART", out)
        self.assertEqual(self.check(same)[:2], (0, "1 programs checked against expected.ref.out, 0 failed\n"))

    def test_a_number_that_may_be_0(self):
        """A probe that draws nothing must not pass because its numbers are not compared."""
        for part, hidden, n in (("pixels \\d+", "* 0x00000012\n********\n", 1), ("pixels [1-9]\\d*", "* 0x00000012\npixels 0\n", 0),
                                ("0x[0-9a-f]+", "pixels 12 *\npixels 0\n", 0)):
            prog = self.outputs(hidden, part, whole="pixels 12 0x00000012\npixels 0\n")
            self.assertEqual(len(suite_ref.lint_looks([prog])), n, part)

    def test_a_part_that_the_output_does_not_have(self):
        for pattern, hidden, n in (("[1-9][0-9]*$", "hash *\n", 0), ("pixels", "hash 12\n", 1)):
            self.assertEqual(len(suite_ref.lint_looks([self.outputs(hidden, pattern, whole="hash 12\n")])), n)

    def test_only_the_private_captures_have_the_look(self):
        text, parts = "size 8\n  0110\n  0110\nother\n  0110\n", ("^  [01]+$ under ^size",)
        prog = self.outputs(text, *parts)
        self.assertRegex(" ".join(suite_ref.lint_looks([prog])), "shows the look of AmigaOS 3.1, which only .*/probes/x/p.ref.out may")
        suite_ref.write_expected(prog, text)
        self.assertEqual(suite_ref._read(self.expected), "size 8\n******\n******\nother\n  0110\n")
        self.assertEqual(suite_ref._read(self.whole), text)
        self.assertEqual(suite_ref.lint_looks([prog]), [])
        prog = self.outputs(None, *parts, whole=text.replace("other", "others"))
        self.assertRegex(" ".join(suite_ref.lint_looks([prog])), "not of the same run")
        os.unlink(self.whole)
        self.assertEqual(suite_ref.lint_looks([prog]), [], "without private captures")
        open(self.look, "w").close()
        self.assertRegex(" ".join(suite_ref.lint_looks([prog])), "no .*/probes/x/p.ref.out, but the look")

    def test_a_twin_run_needs_that_look(self):
        """What it prints would only differ from the reference's."""
        progs = [{"name": n, "host": self.host, "look": look} for n, look in (("one", [()]), ("two", None))]
        for here, names in ((False, ["two"]), (True, ["one", "two"])):
            if here:
                open(self.look, "w").close()
            with contextlib.redirect_stdout(io.StringIO()) as out:
                self.assertEqual([p["name"] for p in suite_ref._runnable(progs, twin=True)], names)
                self.assertEqual([p["name"] for p in suite_ref._runnable(progs)], ["one", "two"])
            self.assertEqual(out.getvalue().count("SKIP one: no look/original.look"), 0 if here else 1)

    def test_only_it_runs_with_that_look(self):
        for look in (True, False):
            with mock.patch.object(suite_ref.subprocess, "run", side_effect=child(0, result='{"name": "Tests/X"}')) as run:
                suite_ref.run_lxa([{"name": "Tests/X", "look": look}], "/nonexistent", 1, 1000)
            self.assertEqual("--original-look" in run.call_args[0][0], look)

    def test_a_look_that_lxa_cannot_use_fails(self):
        for text, reason in UNUSABLE:
            with open(self.look, "w") as f:
                f.write(text)
            res = suite_ref.run_lxa([{"name": "Tests/Dos/HelloWorld", "look": True}], BUILD, 1, 10000)["Tests/Dos/HelloWorld"]
            self.assertEqual(res["status"], "crash")
            self.assertIn("the look %s cannot be used: %s" % (self.look, reason), res["error"])


class BeforeAgentTest(unittest.TestCase):
    """A probe of what the agent holds, the serial port, runs in the
    Startup-Sequence before the agent starts."""

    def test_the_marker(self):
        with tempfile.TemporaryDirectory() as tmp:
            for text, want in (("/* rdd: before the agent */", True), ("/* the agent */", False)):
                src = os.path.join(tmp, "p.c")
                with open(src, "w") as f:
                    f.write(text)
                self.assertIs(suite_ref.probe_before(src), want)

    def test_the_startup_sequence(self):
        with open(os.path.join(suite_ref.ROOT, "tools", "refsys", "Startup-Sequence")) as f:
            before = f.read()
        text = suite_ref.with_program(before, "SYS:Tests/P >LXAREF:out/P.txt", "LXAREF:out/P.rc")
        lines = [ln.strip() for ln in text.splitlines()]
        i = lines.index("SYS:Tests/P >LXAREF:out/P.txt")
        self.assertEqual(lines[i + 1:i + 3], ["Echo >LXAREF:out/P.rc $RC", "Run >NIL: C:lxaprobe"])
        self.assertEqual([ln for ln in lines if ln not in lines[i:i + 2]], [ln.strip() for ln in before.splitlines()])

    def test_a_startup_sequence_without_the_agent(self):
        with self.assertRaises(ValueError):
            suite_ref.with_program("C:LoadWB\n", "x", "y")

    def test_it_runs_alone_and_is_another_capture(self):
        with tempfile.TemporaryDirectory() as tmp:
            host = os.path.join(tmp, "p")
            open(host, "w").close()
            progs = [{"name": n, "host": host} for n in ("one", "two", "three")]
            plain = suite_ref._key(progs[1])
            progs[1]["before"] = True
            self.assertNotEqual(suite_ref._key(progs[1]), plain)
            self.assertEqual(sorted(len(c) for c in suite_ref.chunks_of(progs, 12)), [1, 2])

    def test_one_that_left_nothing_has_failed_and_the_others_go_on(self):
        with tempfile.TemporaryDirectory() as tmp:
            os.makedirs(os.path.join(tmp, "out"))
            out = os.path.join(tmp, "out", suite_ref._flat("Tests/P"))
            p = {"name": "Tests/P"}
            for rc, text, status in ((None, "x", "crash"), ("", "x", "crash"), ("5\n", None, "crash"),
                                     ("5\n", "x", "exit")):
                for ext, content in ((".rc", rc), (".txt", text)):
                    if os.path.exists(out + ext):
                        os.unlink(out + ext)
                    if content is not None:
                        with open(out + ext, "w") as f:
                            f.write(content)
                got = suite_ref.before_result(p, tmp)
                self.assertEqual((got["name"], got["status"]), ("Tests/P", status), (rc, text))
                self.assertIn("stdout", got)


if __name__ == "__main__":
    unittest.main()
