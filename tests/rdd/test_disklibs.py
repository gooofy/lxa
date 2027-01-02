"""lxa's disk libraries, classes and devices outside of lxa (Task O2): on AmigaOS 3.1, or on
another system with its functions, they make no call to lxa's host, which is an illegal
instruction there, and do what they do on lxa."""
import contextlib
import difflib
import glob
import io
import os
import re
import shutil
import tempfile
import unittest
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.abspath(os.environ.get("LXA_BUILD", os.path.join(ROOT, "build")))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import backend_ref, suite_ref  # noqa: E402
from rdd.pylxa import Lxa  # noqa: E402
from rdd.scenario import refsys_dir  # noqa: E402

LIBS = os.path.join(BUILD, "target", "sys", "Libs")
DEVS = os.path.join(BUILD, "target", "sys", "Devs")
OUTSIDE = "Tests/Exec/Outside"
WB31 = os.path.join(refsys_dir(), "SYS-aga")

HOST_CALL = b"\x4a\xfb"
# What emucall5() in disklib_support.c has around its host call: it asks disklib_in_lxa() (jsr
# x(pc), tst.w d0, movem.l 20(sp),d0-d5), then bne.s to the call when the library runs on lxa,
# else moveq #0,d0 and bra.s over it.  Nothing else leads there.
GUARDED = re.compile(rb"\x4e\xba(..)\x4a\x40\x4c\xef\x00\x3f\x00\x14\x66\x04\x70\x00\x60\x02" + re.escape(HOST_CALL), re.S)
IN_LXA = b"lxa.rom\0"           # what disklib_in_lxa() looks for
# Calls the host in each of its functions, so Init refuses elsewhere
ONLY_IN_LXA = {"mathieeesingtrans.library": 15}

# These are lxa's or need what the host has (the graphics board), or move no data without it
REFUSE = ["mathieeesingtrans.library", "Picasso96API.library", "cybergraphics.library",
          "serial.device", "parallel.device", "printer.device", "narrator.device"]
OPEN = ["asl.library", "commodities.library", "datatypes.library", "diskfont.library", "iffparse.library",
        "locale.library", "amigaguide.library", "rexxsyslib.library", "version.library",
        "picture.datatype", "ilbm.datatype", "colorwheel.gadget", "gradientslider.gadget", "tapedeck.gadget",
        "clipboard.device"]
BOARD = ["Picasso96API.library", "cybergraphics.library"]       # lxa --rtg

# the system gets these in the place of its own
REPLACED = ["asl.library", "commodities.library", "datatypes.library", "diskfont.library", "iffparse.library",
            "locale.library", "datatypes/picture.datatype", "datatypes/ilbm.datatype"]
PROBES = [["asl/fralloc", "asl/smalloc", "iffparse/clip", "iffparse/handlers", "iffparse/parse", "iffparse/write",
           "locale/format", "clipboard/changes", "clipboard/clipboard", "clipboard/expunge"],
          ["commodities/broker", "commodities/flushevents", "commodities/listchg", "commodities/objects",
           "commodities/onehandler", "commodities/reserved", "commodities/routing", "commodities/stream"],
          # first exec/disklibs: diskfont stays in memory while anybody has one of its fonts open
          ["exec/disklibs", "datatypes/odd", "datatypes/sync", "datatypes/window", "diskfont/curdir", "diskfont/drawers"]]


def built(name):
    found = glob.glob(os.path.join(LIBS, "**", name), recursive=True) + glob.glob(os.path.join(DEVS, name))
    return found[0]


class HostCalls(unittest.TestCase):
    @staticmethod
    def asks_for_lxa(data, at):
        """Is the function at this place the one that calls FindResident("lxa.rom")?"""
        code = data[at:data.index(b"\x4e\x75", at)]
        name = data.index(IN_LXA)
        # lea x(pc),a1 and jsr -96(a6)
        return b"\x4e\xae\xff\xa0" in code and any(
            at + m.start() + 2 + int.from_bytes(m.group(1), "big", signed=True) == name
            for m in re.finditer(rb"\x43\xfa(..)", code, re.S))

    def test_every_one_is_behind_the_check(self):
        files = [f for f in glob.glob(LIBS + "/**/*", recursive=True) + glob.glob(DEVS + "/*") if os.path.isfile(f)]
        self.assertGreater(len(files), 20)
        for path in files:
            with open(path, "rb") as f:
                data = f.read()
            name = os.path.basename(path)
            with self.subTest(name):
                self.assertEqual(data[:4], b"\x00\x00\x03\xf3")
                calls = [m.start() for m in re.finditer(re.escape(HOST_CALL), data) if m.start() % 2 == 0]
                guarded = {m.end() - 2: m.start() + 2 + int.from_bytes(m.group(1), "big", signed=True)
                           for m in GUARDED.finditer(data)}
                open_ones = [at for at in calls if at not in guarded or not self.asks_for_lxa(data, guarded[at])]
                self.assertEqual(len(open_ones), ONLY_IN_LXA.get(name, 0))
                self.assertLessEqual(len(calls) - len(open_ones), 1)


WAITS = """handler waits: 1
library open: 0
handler waits: 2
library open: 1
stays while the handler waits: 1
stays for ever: 0
"""


def wanted(opens, refuses):
    return "".join("SYS:Own/%s %s\n" % (n, "opens" if n in opens else "refuses") for n in opens + refuses) + "all\n"


class OnLxa(unittest.TestCase):
    def test_all_of_them_open(self):
        with tempfile.TemporaryDirectory(prefix="lxa-disklibs-") as home:
            Lxa(home=home).close()
            own = os.path.join(home, "RAM", "Own")
            os.makedirs(own)
            for name in OPEN + REFUSE:
                shutil.copy(built(name), own)
            with Lxa(home=home) as lxa:
                lxa.run("SYS:" + OUTSIDE, " ".join("RAM:Own/" + n for n in OPEN + REFUSE))
                self.assertTrue(lxa.wait_program_exit(60000), lxa.output())
                there = OPEN + [n for n in REFUSE if n not in BOARD]
                self.assertEqual(sorted(lxa.output().replace("RAM:", "SYS:").splitlines()),
                                 sorted(wanted(there, BOARD).splitlines()))
                # and there the host hears of every reserved vector
                told = str(lxa.unimplemented())
                for name in ("asl", "datatypes", "diskfont", "iffparse", "locale"):
                    self.assertIn("'%s'" % name, told.replace("'_", "'"))

    def test_strict_mode_ends_lxa_at_a_librarys_stub(self):
        with tempfile.TemporaryDirectory(prefix="lxa-disklibs-") as home, \
                Lxa(home=home, strict_unimplemented=True) as lxa:
            lxa.run("SYS:" + OUTSIDE, "iffparse.library")
            lxa.wait_program_exit(10000)
            self.assertEqual((lxa.exit_code(), lxa.output()), (125, "iffparse.library "))


# About 1.5 % of the time 3.1's input.device waits for something of its own.  lxa's
# commodities.library stays in memory when it is asked to go just then, until it is asked again
# (cx_input_works()).  Two probes print that.  These are the lines that say so, or follow from it,
# with what they say then: in all of the output (None) or in one section.
STAYS = {
    "Tests/Probes/commodities/flushevents": {
        None: {"commodities in memory after a failed allocation": "TRUE"}},
    "Tests/Probes/exec/disklibs": {
        "-- commodities.library": {
            "in memory after a failed allocation": "TRUE", "in memory": "TRUE",
            "OpenLibrary(RAM:none/<name>) after that": "non-NULL",
            "RemLibrary when closed returns non-zero": "FALSE", "in memory after CloseLibrary": "TRUE",
            "all its memory is free": "FALSE"},
        "-- Commodities.library": {"in LibList": "1", "in LibList after a failed allocation": "1"}},
}


def difference(expected, got):
    return "\n".join(difflib.unified_diff(expected.splitlines(), got.splitlines(), "expected", "got", n=0, lineterm=""))


def only_stays(name, expected, got):
    """Is all that differs that commodities.library is still in memory?"""
    expected, got = expected.splitlines(), got.splitlines()
    if name not in STAYS or len(expected) != len(got) or expected == got:
        return False
    section, before = None, False
    for e, g in zip(expected, got):
        if e.startswith("-- "):
            section = e
        differs = e != g
        if differs:
            lines = STAYS[name].get(section) or STAYS[name].get(None) or {}
            label, _, value = g.rpartition(" = ")
            if e.rpartition(" = ")[0] != label or lines.get(label) != value:
                return False
            # memory that is not free is lost, unless the line before says that the library has it
            if label == "all its memory is free" and not before:
                return False
        before = differs
    return True


def ilbm(path):
    """a picture of 160 x 100 in one colour, 0 in its palette is black, 1 white"""
    def chunk(name, data):
        return name + len(data).to_bytes(4, "big") + data + b"\0" * (len(data) & 1)
    size = (160).to_bytes(2, "big") + (100).to_bytes(2, "big")
    form = b"ILBM" + chunk(b"BMHD", size + bytes(4) + bytes([1, 0, 0, 0, 0, 0, 1, 1]) + size)
    form += chunk(b"CMAP", bytes([0, 0, 0, 255, 255, 255])) + chunk(b"BODY", b"\0" * (20 * 100))
    with open(path, "wb") as f:
        f.write(chunk(b"FORM", form))


@unittest.skipUnless(os.path.exists(os.path.join(WB31, "Utilities", "MultiView")), "no Workbench 3.1")
class MultiView(unittest.TestCase):
    """3.1's MultiView with lxa's datatypes: it stayed empty and was called "Loading..." """

    def test_it_shows_a_picture(self):
        with tempfile.TemporaryDirectory(prefix="lxa-disklibs-") as home, Lxa(home=home) as lxa:
            ilbm(os.path.join(home, "black.iff"))
            lxa.assign("WB31", WB31)
            lxa.assign("PIC", home)
            lxa.run("WB31:Utilities/MultiView", "PIC:black.iff")
            self.assertGreaterEqual(lxa.wait_window_title("PIC:black.iff"), 0, "its title")
            self.assertTrue(lxa.wait_pixel(60, 60, 1), "the picture is black, which is pen 1")


class OnTheReference(unittest.TestCase):
    maxDiff = None

    @classmethod
    def setUpClass(cls):
        if not os.path.exists(os.path.join(backend_ref.REFSYS, "SYS-aga", ".refsys-checksum")):
            raise unittest.SkipTest("no reference system (tools/refsys/README.md)")
        tmp = tempfile.TemporaryDirectory(prefix="lxa-disklibs-")
        cls.addClassCleanup(tmp.cleanup)
        libs, devs, own = (os.path.join(tmp.name, d) for d in ("Libs", "Devs", "Own"))
        os.makedirs(os.path.join(libs, "datatypes"))
        for name in REPLACED:
            shutil.copy(os.path.join(LIBS, name), os.path.join(libs, name))
        for d in (devs, own):
            os.makedirs(d)
        shutil.copy(built("clipboard.device"), devs)
        for name in OPEN + REFUSE:
            shutil.copy(built(name), own)
        cls.overlays = ["%s=Libs" % libs, "%s=Devs" % devs, "%s=Own" % own]
        cls.programs = {p["name"]: p for p in suite_ref.programs(BUILD)}

    def run_there(self, programs):
        return suite_ref.run_ref_chunk(programs, 30000, overlays=self.overlays)

    def ended(self, name, results):
        """-> its output; it has to have ended by itself"""
        r = results.get(name, {"status": "not run", "stdout": ""})
        self.assertEqual(r["status"], "exit", "%s: %s\n%s\nits output:\n%s" % (
            name, r.get("error"), r.get("machine"), r["stdout"]))
        return r["stdout"]

    def check_probes(self, names, before=()):
        programs = [self.programs["Tests/Probes/" + n] for n in names]
        stayed = self.judge(programs, before, False)
        # only these, only once more, and everything that ran is judged
        for p in stayed:
            self.judge([p], before, True)

    def judge(self, programs, before, last):
        """Run them -> those of which all that is wrong is that commodities.library stayed."""
        results = self.run_there([*before, *programs])
        for p in before:
            self.ended(p["name"], results)
        outputs = [(p, self.ended(p["name"], results)) for p in programs]
        stayed, wrong = [], []
        for p, output in outputs:
            with open(p["expected"], encoding="latin-1") as f:
                expected = suite_ref.normalise(f.read(), p.get("probe"))
            got = suite_ref.normalise(output, p.get("probe"))
            if got == expected:
                continue
            text = "%s\n%s" % (p["name"], difference(expected, got))
            if not last and only_stays(p["name"], expected, got):
                print("once more, commodities.library stayed: " + text)
                stayed.append(p)
            else:
                wrong.append(text)
        self.assertFalse(wrong, "\n".join(wrong))
        return stayed

    def test_those_that_need_lxa_refuse_and_the_others_open(self):
        # a machine for each: an illegal instruction ends it
        p = dict(self.programs["Tests/Probes/exec/disklibs"], name=OUTSIDE)
        for names in (OPEN, REFUSE):
            p["args"] = " ".join("SYS:Own/" + n for n in names)
            expected = wanted(names, []) if names is OPEN else wanted([], names)
            self.assertEqual(self.ended(OUTSIDE, self.run_there([p])), expected)

    def test_locale_says_that_RawDoFmt_is_not_localized(self):
        """3.1's library puts one of its own into exec.library, lxa has it in its ROM."""
        p = dict(self.programs["Tests/Probes/locale/basics"])
        output = self.ended(p["name"], self.run_there([p]))
        with open(p["expected"], encoding="latin-1") as f:
            expected = suite_ref.normalise(f.read(), p.get("probe"))
        self.assertIn("lb_SysPatches = TRUE\n", expected)
        self.assertEqual(suite_ref.normalise(output, p.get("probe")),
                         expected.replace("lb_SysPatches = TRUE\n", "lb_SysPatches = FALSE\n"))

    def test_commodities_goes_whatever_the_user_data_of_input_device_is(self):
        """OpenKick's input.device has a tc_UserData all the time, 3.1's has none."""
        names = ["commodities/flushevents", "exec/disklibs"]
        self.check_probes(names, [dict(self.programs["Tests/Probes/exec/disklibs"], name=OUTSIDE, args="USERDATA")])

    def test_commodities_goes_after_a_handler_waited_while_it_was_loaded(self):
        """It took what the handler waited for as what input.device's task waits for without work."""
        p = dict(self.programs["Tests/Probes/exec/disklibs"], name=OUTSIDE, args="WAITS")
        self.assertEqual(self.ended(OUTSIDE, self.run_there([p])), WAITS)


def add_probes(number, names):
    setattr(OnTheReference, "test_probes_%d" % number, lambda self: self.check_probes(names))


for number, names in enumerate(PROBES, 1):
    add_probes(number, names)


class Judging(unittest.TestCase):
    """OnTheReference.check_probes() with results that are made up."""
    FLUSH, LIBS, OTHER = "commodities/flushevents", "exec/disklibs", "commodities/routing"

    def check(self, *tries, before=()):
        """tries: for each run {probe: (status, old text, new text in its output)}; what is
        not named is as expected -> what was run"""
        case = OnTheReference("check_probes")
        case.programs = {p["name"]: p for p in suite_ref.programs(BUILD)}
        ran = []

        def run_there(programs):
            self.assertLess(len(ran), len(tries), "one more try")
            changes, results = tries[len(ran)], {}
            ran.append([p["name"].replace("Tests/Probes/", "") for p in programs])
            for p in programs:
                with open(p["expected"], encoding="latin-1") as f:
                    output = f.read()
                status, old, new = changes.get(p["name"].replace("Tests/Probes/", ""), ("exit", "", ""))
                self.assertIn(old, output)
                results[p["name"]] = {"status": status, "stdout": output.replace(old, new, 1), "machine": "its state"}
            return results
        case.run_there = run_there
        with contextlib.redirect_stdout(io.StringIO()) as said:
            case.check_probes([self.FLUSH, self.LIBS, self.OTHER], before)
        self.assertEqual(said.getvalue().count("once more"), len(ran) - 1)
        return ran

    STAYED = ("exit", "after a failed allocation = FALSE", "after a failed allocation = TRUE")
    STAYED_LIBS = ("exit", "in LibList = 1\nin LibList after a failed allocation = 0\n-- Locale",
                   "in LibList = 1\nin LibList after a failed allocation = 1\n-- Locale")
    ALL = [FLUSH, LIBS, OTHER]

    def test_all_as_expected(self):
        self.assertEqual(self.check({}), [self.ALL])

    def test_one_that_says_that_commodities_stayed_runs_once_more_alone(self):
        self.assertEqual(self.check({self.FLUSH: self.STAYED}, {}), [self.ALL, [self.FLUSH]])
        self.assertEqual(self.check({self.LIBS: self.STAYED_LIBS}, {}), [self.ALL, [self.LIBS]])

    def test_twice_is_too_often(self):
        with self.assertRaisesRegex(AssertionError, "failed allocation = TRUE"):
            self.check({self.FLUSH: self.STAYED}, {self.FLUSH: self.STAYED})

    def test_a_crash_or_a_hang_in_any_try_fails(self):
        for status in ("crash", "hang"):
            for name in self.ALL:
                with self.assertRaisesRegex(AssertionError, "its state"):
                    self.check({name: (status, "", "")})
                with self.assertRaisesRegex(AssertionError, "its state"):       # also beside one that stayed
                    self.check({name: (status, *self.STAYED[1:]) if name == self.FLUSH else (status, "", ""),
                                self.FLUSH if name != self.FLUSH else self.LIBS:
                                self.STAYED if name != self.FLUSH else self.STAYED_LIBS})
            with self.assertRaisesRegex(AssertionError, "its state"):
                self.check({self.FLUSH: self.STAYED}, {self.FLUSH: (status, "", "")})

    def test_a_crash_of_the_program_before_the_probes_fails(self):
        before = [dict(p, name=OUTSIDE) for p in suite_ref.programs(BUILD) if p["name"] == "Tests/Probes/exec/disklibs"]
        self.assertEqual(self.check({}, before=before), [[OUTSIDE, *self.ALL]])
        self.assertEqual(self.check({self.FLUSH: self.STAYED}, {}, before=before),
                         [[OUTSIDE, *self.ALL], [OUTSIDE, self.FLUSH]])
        for status in ("crash", "hang"):
            with self.assertRaisesRegex(AssertionError, "its state"):
                self.check({OUTSIDE: (status, "", "")}, before=before)
            with self.assertRaisesRegex(AssertionError, "its state"):
                self.check({self.FLUSH: self.STAYED}, {OUTSIDE: (status, "", "")}, before=before)

    def test_a_held_task_fails_though_all_was_printed(self):
        for held in (None, 0, 1):
            case = OnTheReference("test_those_that_need_lxa_refuse_and_the_others_open")
            case.programs = {p["name"]: p for p in suite_ref.programs(BUILD)}
            ran = []

            def run_there(programs):
                ran.append(programs)
                crash = {"status": "crash", "error": "task held (Software Failure)", "machine": "its state"}
                return {OUTSIDE: {"status": "exit", "stdout": [wanted(OPEN, []), wanted([], REFUSE)][len(ran) - 1],
                                  **(crash if held == len(ran) - 1 else {})}}
            case.run_there = run_there
            if held is None:
                case.test_those_that_need_lxa_refuse_and_the_others_open()
                self.assertEqual(len(ran), 2)
            else:
                with self.assertRaisesRegex(AssertionError, "task held.*\\n.*its state"):
                    case.test_those_that_need_lxa_refuse_and_the_others_open()
                self.assertEqual(len(ran), held + 1)        # no repetition

    def test_any_other_difference_fails_in_the_first_try(self):
        for name, old, new in (
                (self.FLUSH, "events = 4", "events = 3"),
                (self.OTHER, " = ", " = 9"),
                (self.LIBS, "lib_Version = 40", "lib_Version = 39"),
                # another library stays
                (self.LIBS, "-- asl.library\nin memory after a failed allocation = FALSE",
                 "-- asl.library\nin memory after a failed allocation = TRUE"),
                # commodities went, but not its memory
                (self.LIBS, "-- iffparse.library", "all its memory is free = FALSE\n-- iffparse.library")):
            with self.assertRaises(AssertionError):
                self.check({name: ("exit", old, new)})
        with self.assertRaisesRegex(AssertionError, "events = 3"):
            self.check({self.LIBS: self.STAYED_LIBS, self.FLUSH: ("exit", "events = 4", "events = 3")})

    def test_memory_that_is_lost_is_no_library_that_stayed(self):
        head = "-- commodities.library\nRemLibrary when closed returns non-zero = %s\nin memory = %s\n"
        free, lost = "all its memory is free = TRUE\n", "all its memory is free = FALSE\n"
        name, went = "Tests/Probes/exec/disklibs", head % ("TRUE", "FALSE")
        self.assertTrue(only_stays(name, went + free, head % ("FALSE", "TRUE") + lost))
        self.assertFalse(only_stays(name, went + free, went + lost))


if __name__ == "__main__":
    unittest.main()
