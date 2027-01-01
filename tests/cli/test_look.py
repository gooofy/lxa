"""lxa with a look file of the user's (doc/look.md): each way to name one, and
files that are none.  What a program sees of the look tells tests/cli/clitool.c."""

import ctypes
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import hostenv

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.abspath(os.environ.get("LXA_BUILD", os.path.join(ROOT, "build")))
LXA = os.path.join(BUILD, "host", "bin", "lxa")
TOOL = os.path.join(BUILD, "target", "samples", "Samples", "Tests", "Cli", "clitool")
DEFAULT_LOOK = os.path.join(ROOT, "src", "look", "default.look")
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import captures  # noqa: E402
from rdd.pylxa import LookError, Lxa, LxaConfig  # noqa: E402

ORIGINAL_LOOK = captures.original_look()


# what lxa says of the program's window, whatever the look
NO_DISPLAY = b"lxa: no display: the program opens a window that cannot be shown\n"


def other_look(glyph):
    """lxa's look with another A in topaz 8, eight times that row, and light and
    shadow of all images exchanged"""
    with open(DEFAULT_LOOK) as f:
        text = f.read()
    text, n = re.subn(r"(\nfont 8 .*?\nglyph 65\b[^\n]*\n)(?:[#.]{8}\n){8}", r"\g<1>" + (glyph + "\n") * 8, text, count=1, flags=re.S)
    assert n == 1
    text = re.sub(r"^[-BSDFKLT]+$", lambda m: m[0].translate(str.maketrans("SD", "DS")), text, flags=re.M)
    return re.sub(r"\nend[^\n]*\n\Z", "\nend\n", text).encode()     # without the hash


def seen_a(output):
    """the A of topaz 8 that the program found: a byte per row"""
    return re.search(rb"^A (.*)$", output, re.M)[1].split()


@unittest.skipUnless(os.path.exists(LXA) and os.path.exists(TOOL), "lxa is not built")
class LookTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        """A home where the first run is over, and what a program sees of lxa's own look."""
        cls.home = os.path.realpath(tempfile.mkdtemp(prefix="test-look-home-"))
        cls.addClassCleanup(shutil.rmtree, cls.home)
        cls.env = hostenv.private(cls.home, LXA_AUDIO="0", LXA_CLIPBOARD="0")
        del cls.env["LXA_LOOK"]         # each test says how lxa gets its look
        subprocess.run([LXA, "C:Version"], env=cls.env, cwd=cls.home, stdin=subprocess.DEVNULL, capture_output=True, timeout=60)
        with open(os.path.join(cls.home, ".lxa", "config.ini"), "rb") as f:
            cls.config = f.read()
        cls.own = None

    def setUp(self):
        self.dir = os.path.realpath(tempfile.mkdtemp(prefix="test-look-"))
        self.addCleanup(shutil.rmtree, self.dir)
        shutil.copy(TOOL, self.dir)
        for name, glyph in (("one", "########"), ("two", "##......"), ("three", "......##")):
            self.file(name + ".look", other_look(glyph))
        if not self.own:
            code, type(self).own, err = self.run_lxa()
            self.assertEqual((code, err), (0, b""))

    def file(self, name, data):
        path = os.path.join(self.dir, name)
        with open(path, "wb") as f:
            f.write(data)
        return path

    def ini(self, look):
        return self.file("own.ini", self.config + b"\n[display]\nlook = " + look.encode() + b"\n")

    def run_lxa(self, *args, deed=("look",), clock=("--deterministic",), **env):
        """On the virtual clock all lxa have the same addresses."""
        r = subprocess.run([LXA, *clock, *args, "clitool", *deed], cwd=self.dir, env={**self.env, **env}, stdin=subprocess.DEVNULL,
                           capture_output=True, timeout=60)
        return r.returncode, r.stdout, r.stderr.replace(NO_DISPLAY, b"") if deed == ("look",) else r.stderr

    def shows(self, row, *args, **env):
        """the program sees the look whose A has these rows, or lxa's own"""
        code, out, err = self.run_lxa(*args, **env)
        self.assertEqual((code, err), (0, b""), args)
        if row is None:
            self.assertEqual(out, self.own, args)
        else:
            self.assertEqual(seen_a(out), [row] * 8, args)
        return out

    def test_each_way(self):
        path = os.path.join(self.dir, "one.look")
        seen = {self.shows(b"FF", "--look", path), self.shows(b"FF", "--look=" + path), self.shows(b"FF", LXA_LOOK=path),
                self.shows(b"FF", "-c", self.ini(path))}
        self.assertEqual(len(seen), 1)
        other, own = seen.pop().splitlines(), self.own.splitlines()
        # memory and fonts are where they were, the letter and the gadgets are not
        self.assertEqual([a == b for a, b in zip(other, own)], [True, True, False, True, False])

    def test_the_strongest_counts(self):
        ini = self.ini("one.look")
        self.shows(b"C0", "-c", ini, LXA_LOOK="two.look")
        self.shows(b"03", "-c", ini, "--look", "three.look", LXA_LOOK="two.look")
        self.shows(b"03", "--look", "three.look", LXA_LOOK="two.look")

    def test_own(self):
        """lxa's own look, also over a weaker setting; an empty setting is none"""
        self.shows(None, "--look", "own")
        self.shows(None, "-c", self.ini("own"))
        ini = self.ini("one.look")
        self.shows(None, "-c", ini, LXA_LOOK="own")
        self.shows(None, "-c", ini, "--look", "own", LXA_LOOK="two.look")
        self.shows(b"FF", "-c", ini, LXA_LOOK="")
        self.shows(b"C0", "--look", "", LXA_LOOK="two.look")
        self.shows(None, "-c", self.ini(""))

    def test_where_a_path_begins(self):
        """at the current directory, also in config.ini, or at the home"""
        shutil.copy(os.path.join(self.dir, "two.look"), os.path.join(self.home, "home.look"))
        os.mkdir(os.path.join(self.dir, "sub"))
        os.rename(self.ini("one.look"), os.path.join(self.dir, "sub", "own.ini"))
        self.shows(b"FF", "-c", "sub/own.ini")
        self.shows(b"C0", "--look=~/home.look")
        self.shows(b"C0", LXA_LOOK="~/home.look")
        self.shows(b"C0", "-c", self.ini("~/home.look"))

    def test_every_kind_of_run(self):
        for option in ("--rootless", "--screen", "--rtg", "--deterministic"):
            code, out, err = self.run_lxa(option, "--look", "one.look", clock=())
            self.assertEqual((code, seen_a(out), err), (0, [b"FF"] * 8, b""), option)

    def broken(self, name, reason):
        """One line that names file and reason; the program runs with lxa's own look, and its return code stays."""
        told = rb"\Alxa: the look %s cannot be used, lxa's own is: %s\n\Z" % (re.escape(name.encode()), reason)
        for args, env in ((("--look", name), {}), ((), {"LXA_LOOK": name}), (("-c", self.ini(name)), {})):
            code, out, err = self.run_lxa(*args, **env)
            self.assertEqual((code, out), (0, self.own))
            self.assertRegex(err, told)
        code, out, err = self.run_lxa("--look", name, deed=("rc", "7"))
        self.assertEqual((code, out), (7, b""))
        self.assertRegex(err, told)

    def test_a_look_that_leaves_something_out(self):
        """That is no error: the rest is lxa's own, and nothing is said."""
        look = other_look("########")
        self.file("part", re.sub(rb"\nmenu MENUCHECK 26x12 .*?(?=\nmenu)|\nrows [^\n]*", b"", look, flags=re.S))
        self.shows(b"FF", "--look", "part")
        self.file("part", b"LXA-LOOK 1\nend\n")
        self.shows(None, "--look", "part")

    def test_no_look_files(self):
        look = other_look("########")
        self.file("empty", b"")
        self.file("random", random.Random(1).randbytes(100000))
        self.file("cut", look[:len(look) // 2])
        self.file("damaged", look.replace(b"image CLOSE", b"image CL\x1b[31m", 1))
        self.file("letter", look.replace(b"image CLOSE", b"image CLOTH", 1))
        with open(os.path.join(self.dir, "large"), "wb") as f:
            f.truncate(100 << 20)
        os.mkdir(os.path.join(self.dir, "drawer"))
        os.mkfifo(os.path.join(self.dir, "fifo"))
        for name, reason in (("missing", rb"No such file or directory"), ("empty", rb"line 1: [^\n]+"),
                             ("random", rb"line \d+: [^\n]+"), ("cut", rb"line \d+: [^\n]+"),
                             ("damaged", rb"line \d+: [^\n\x1b]+"), ("letter", rb"line \d+: there is no image CLOTH"),
                             ("large", rb"it is larger than 1 MB"), ("drawer", rb"it is a directory"),
                             ("fifo", rb"it is no regular file"), ("/dev/zero", rb"it is no regular file")):
            with self.subTest(name):
                self.broken(name, reason)

    @unittest.skipIf(os.geteuid() == 0, "root may read everything")
    def test_a_file_that_may_not_be_read(self):
        os.chmod(os.path.join(self.dir, "one.look"), 0)
        self.broken("one.look", rb"Permission denied")

    def test_the_strongest_is_broken(self):
        """lxa's own then, not the next one"""
        code, out, err = self.run_lxa("--look", "missing", "-c", self.ini("one.look"), LXA_LOOK="two.look")
        self.assertEqual((code, out), (0, self.own))
        self.assertRegex(err, rb"\Alxa: the look missing [^\n]*\n\Z")

    def test_a_name_with_control_characters(self):
        code, out, err = self.run_lxa("--look", "a\x1b[31m\nb\x7f\u00e4")
        self.assertEqual((code, out), (0, self.own))
        self.assertRegex(err, rb"\Alxa: the look a\?\[31m\?b\?\xc3\xa4 [^\n]*\n\Z")

    def test_an_option_without_a_file(self):
        r = subprocess.run([LXA, "--look"], cwd=self.dir, env=self.env, stdin=subprocess.DEVNULL, capture_output=True, timeout=60)
        self.assertEqual((r.returncode, r.stdout, r.stderr), (125, b"", b"lxa: --look needs an argument\n"))

    @unittest.skipUnless(ORIGINAL_LOOK, "no look/original.look among the private captures")
    def test_the_original_look(self):
        """Programs find its A, the same memory and the fonts at the same addresses."""
        with open(ORIGINAL_LOOK) as f:
            rows = re.search(r"\nfont 8 .*?\nglyph 65\b[^\n]*\n((?:[#.]{8}\n){8})", f.read(), re.S)[1].split()
        code, out, err = self.run_lxa(LXA_LOOK=ORIGINAL_LOOK)
        self.assertEqual((code, err), (0, b""))
        self.assertEqual(seen_a(out), [b"%02X" % int(r.translate(str.maketrans("#.", "10")), 2) for r in rows])
        same = [[line for line in o.splitlines() if not line.startswith((b"A", b"window"))] for o in (out, self.own)]
        # topaz 9, the last line, is packed in another way, so its strike has another width
        for lines in same:
            self.assertRegex(lines[-1], rb"\Atopaz \w+ .* modulo \d+ ")
            lines[-1] = re.sub(rb" modulo \d+", b"", lines[-1])
        self.assertEqual(*same)


@unittest.skipUnless(os.path.exists(LXA) and os.path.exists(TOOL), "lxa is not built")
class LibraryTest(unittest.TestCase):
    """liblxa: each start in a process has its own choice."""

    def setUp(self):
        self.dir = os.path.realpath(tempfile.mkdtemp(prefix="test-look-"))
        self.addCleanup(shutil.rmtree, self.dir)
        for name, glyph in (("one", "########"), ("two", "##......")):
            with open(os.path.join(self.dir, name), "wb") as f:
                f.write(other_look(glyph))
        before = os.environ.pop("LXA_LOOK", None)
        self.addCleanup(lambda: os.environ.__setitem__("LXA_LOOK", before) if before else os.environ.pop("LXA_LOOK", None))

    def seen(self, look=None, environment=None):
        if environment is None:
            os.environ.pop("LXA_LOOK", None)
        else:
            os.environ["LXA_LOOK"] = os.path.join(self.dir, environment) if environment != "own" else environment
        with Lxa(look="" if look is None else look if look == "own" else os.path.join(self.dir, look)) as lxa:
            self.used = os.path.basename(lxa.look)
            lxa.run("SYS:Tests/Cli/clitool", "look")
            self.assertTrue(lxa.wait_program_exit(60000), lxa.output())
            return lxa.output().encode()

    def test_one_after_the_other(self):
        own = self.seen()
        self.assertEqual(seen_a(self.seen("one")), [b"FF"] * 8)
        self.assertEqual(self.seen(), own)
        self.assertEqual(seen_a(self.seen(environment="two")), [b"C0"] * 8)
        self.assertEqual(self.seen("own", environment="two"), own)
        self.assertEqual(seen_a(self.seen("one", environment="two")), [b"FF"] * 8)
        self.assertEqual(self.seen(environment="missing"), own)
        self.assertEqual(self.seen(environment="own"), own)

    def test_it_says_which_look_it_has(self):
        for look, environment, used in ((None, None, "own"), ("one", "two", "one"), (None, "two", "two"), ("own", "two", "own"),
                                        (None, "missing", "own")):
            self.seen(look, environment)
            self.assertEqual(self.used, used, (look, environment))

    def test_a_start_that_fails_has_no_look(self):
        """not that of the start before it"""
        with Lxa(look=os.path.join(self.dir, "one")) as lxa:
            lib = lxa.lib
        reason = ctypes.c_char_p()
        self.assertEqual(lib.lxa_get_look(None), os.path.join(self.dir, "one").encode())
        self.assertNotEqual(lib.lxa_init(ctypes.byref(LxaConfig(rom_path=b"/nonexistent", headless=True))), 0)
        self.assertEqual((lib.lxa_get_look(ctypes.byref(reason)), reason.value), (b"own", b""))
        self.assertEqual(seen_a(self.seen("one")), [b"FF"] * 8)

    def test_a_look_that_a_test_asks_for_is_there(self):
        """or its run ends with lxa's reason; what LXA_LOOK names may be missing, as for the user"""
        for name, data in (("empty", b""), ("garbage", b"\x7fELF\0\1"), ("cut", other_look("########")[:9999])):
            with open(os.path.join(self.dir, name), "wb") as f:
                f.write(data)
        for name, reason in (("missing", "No such file or directory"),
                             ("empty", "line 1: this is no look file: it does not begin with LXA-LOOK 1"),
                             ("garbage", "line 1: this is no look file: it has a byte that is not ASCII text"), ("cut", r"line \d+: .*")):
            with self.assertRaisesRegex(LookError, "^the look %s cannot be used: %s$" % (re.escape(os.path.join(self.dir, name)), reason)):
                self.seen(name, environment="two")
        self.assertEqual(seen_a(self.seen("one")), [b"FF"] * 8)     # the process can go on

    def test_a_look_that_must_be_whole(self):
        path, look = os.path.join(self.dir, "part"), other_look("########")
        for data, missing in ((b"LXA-LOOK 1\nend\n", "font 8"),
                              (re.sub(rb"\nmenu MENUCHECK 26x12 .*?(?=\nmenu)", b"", look, flags=re.S), "menu MENUCHECK 26x12"),
                              (re.sub(rb"\nrows [^\n]*", b"", look), "rows DEPTH med 8")):
            self.assertNotEqual(data, look)
            with open(path, "wb") as f:
                f.write(data)
            Lxa(look=path).close()
            with self.assertRaisesRegex(LookError, "^the look %s cannot be used: %s is missing$" % (re.escape(path), missing)):
                Lxa(look=path, whole=True)
        Lxa(look=os.path.join(self.dir, "one"), whole=True).close()


DRIVER = os.path.join(BUILD, "tests", "drivers", "testlook_gtest")


@unittest.skipUnless(all(map(os.path.exists, (LXA, TOOL, DRIVER))), "lxa is not built")
class LookOfTheTests(unittest.TestCase):
    """Every lxa that tests start has lxa's own look or LXA_TEST_LOOK, never the
    user's LXA_LOOK."""

    def setUp(self):
        self.dir = os.path.realpath(tempfile.mkdtemp(prefix="test-look-"))
        self.addCleanup(shutil.rmtree, self.dir)
        for name, glyph in (("test", "########"), ("user", "##......")):
            with open(os.path.join(self.dir, name), "wb") as f:
                f.write(other_look(glyph))
        shutil.copy(TOOL, self.dir)
        env = mock.patch.dict(os.environ, LXA_LOOK=os.path.join(self.dir, "user"))
        env.start()
        self.addCleanup(env.stop)
        os.environ.pop("LXA_TEST_LOOK", None)
        with open(DEFAULT_LOOK) as f:
            rows = re.search(r"\nfont 8 .*?\nglyph 65\b[^\n]*\n((?:[#.]{8}\n){8})", f.read(), re.S)[1].split()
        self.own = [b"%02X" % int(r.translate(str.maketrans("#.", "10")), 2) for r in rows]

    def pylxa(self):
        with Lxa() as lxa:
            lxa.run("SYS:Tests/Cli/clitool", "look")
            self.assertTrue(lxa.wait_program_exit(60000), lxa.output())
            return lxa.output().encode()

    def real_lxa(self):
        home = os.path.join(self.dir, "home")
        os.makedirs(home, exist_ok=True)
        return subprocess.run([LXA, "clitool", "look"], cwd=self.dir, env=hostenv.private(home, LXA_AUDIO="0", LXA_CLIPBOARD="0"),
                              stdin=subprocess.DEVNULL, capture_output=True, timeout=60).stdout

    def driver(self):
        return subprocess.run([DRIVER], cwd=ROOT, stdin=subprocess.DEVNULL, capture_output=True, timeout=60).stdout

    def test_each_kind_of_test(self):
        for start in (self.pylxa, self.real_lxa, self.driver):
            for name, want in ((None, self.own), ("own", self.own), ("", self.own), (os.path.join(self.dir, "test"), [b"FF"] * 8),
                               (os.path.relpath(os.path.join(self.dir, "test"), ROOT), [b"FF"] * 8)):
                with self.subTest(start=start.__name__, look=name), \
                        mock.patch.dict(os.environ, {} if name is None else {"LXA_TEST_LOOK": name}):
                    self.assertEqual(seen_a(start()), want)

    def test_lxa_can_use_the_other_look(self):
        """else it says so, has its own look, and a run with LXA_TEST_LOOK would test nothing new"""
        os.mkdir(os.path.join(self.dir, "home"))
        with mock.patch.dict(os.environ, LXA_TEST_LOOK="tests/look/other.look"):
            env = hostenv.private(os.path.join(self.dir, "home"), LXA_AUDIO="0", LXA_CLIPBOARD="0")
        self.assertEqual(env["LXA_LOOK"], os.path.join(ROOT, "tests", "look", "other.look"))
        for _ in range(2):      # the first one tells about the new home, too
            r = subprocess.run([LXA, "clitool", "look"], cwd=self.dir, env=env, stdin=subprocess.DEVNULL, capture_output=True, timeout=60)
        self.assertEqual((r.returncode, r.stderr.replace(NO_DISPLAY, b"")), (0, b""))

    def test_a_file_that_is_not_there(self):
        """a mistyped name must not pass for a run with the look"""
        with mock.patch.dict(os.environ, LXA_TEST_LOOK="tests/look/none.look"):
            for start in (self.pylxa, self.real_lxa):
                with self.assertRaisesRegex(RuntimeError, "LXA_TEST_LOOK: there is no look file .*/tests/look/none.look"):
                    start()
            r = subprocess.run([DRIVER], cwd=ROOT, capture_output=True, timeout=60)
            self.assertEqual(r.returncode, 2)
            self.assertIn(b"LXA_TEST_LOOK: there is no look file", r.stderr)

    def test_a_file_that_is_no_look(self):
        """nor must one that lxa cannot use, for the reason that lxa has"""
        path = os.path.join(self.dir, "broken")
        for data, reason in ((b"", "it does not begin with LXA-LOOK 1"), (b"\x7fELF\0\1", "it has a byte that is not ASCII text")):
            with open(path, "wb") as f:
                f.write(data)
            with self.subTest(data), mock.patch.dict(os.environ, LXA_TEST_LOOK=path):
                told = "LXA_TEST_LOOK: the look %s cannot be used: line 1: this is no look file: %s" % (path, reason)
                for start in (self.pylxa, self.real_lxa):
                    with self.assertRaisesRegex(LookError, "^%s$" % re.escape(told)):
                        start()
                r = subprocess.run([DRIVER], cwd=ROOT, capture_output=True, timeout=60)
                self.assertEqual((r.returncode, r.stdout, r.stderr.decode()), (2, b"", told + "\n"))


if __name__ == "__main__":
    unittest.main()
