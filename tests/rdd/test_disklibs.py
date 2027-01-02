"""lxa's disk libraries, classes and devices outside of lxa (Task O2): on AmigaOS 3.1, or on
another system with its functions, they make no call to lxa's host, which is an illegal
instruction there, and do what they do on lxa."""
import glob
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

LIBS = os.path.join(BUILD, "target", "sys", "Libs")
DEVS = os.path.join(BUILD, "target", "sys", "Devs")
OUTSIDE = "Tests/Exec/Outside"

HOST_CALL = b"\x4a\xfb"
# What emucall5() in disklib_support.c has around its host call: bne.s to it when the library
# runs on lxa, else moveq #0,d0 and bra.s over it.  Nothing else leads there.
GUARDED = b"\x66\x04\x70\x00\x60\x02" + HOST_CALL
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
          ["exec/disklibs", "datatypes/odd", "datatypes/window", "diskfont/curdir", "diskfont/drawers"]]


def built(name):
    found = glob.glob(os.path.join(LIBS, "**", name), recursive=True) + glob.glob(os.path.join(DEVS, name))
    return found[0]


class HostCalls(unittest.TestCase):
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
                open_ones = [at for at in calls if data[at + 2 - len(GUARDED):at + 2] != GUARDED]
                self.assertEqual(len(open_ones), ONLY_IN_LXA.get(name, 0))
                self.assertLessEqual(len(calls) - len(open_ones), 1)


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

    def check_probes(self, names, before=()):
        programs = [self.programs["Tests/Probes/" + n] for n in names]
        results = self.run_there([*before, *programs])
        for p in programs:
            with self.subTest(p["name"]):
                r = results.get(p["name"], {"status": "not run", "stdout": ""})
                with open(p["expected"], encoding="latin-1") as f:
                    expected = suite_ref.normalise(f.read(), p.get("probe"))
                self.assertEqual(r["status"], "exit", r.get("error"))
                self.assertEqual(suite_ref.normalise(r["stdout"], p.get("probe")), expected)

    def test_those_that_need_lxa_refuse_and_the_others_open(self):
        # a machine for each: an illegal instruction ends it
        p = dict(self.programs["Tests/Probes/exec/disklibs"], name=OUTSIDE)
        for names in (OPEN, REFUSE):
            p["args"] = " ".join("SYS:Own/" + n for n in names)
            r = self.run_there([p])[OUTSIDE]
            self.assertEqual((r["status"], r["stdout"]),
                             ("exit", wanted(names, []) if names is OPEN else wanted([], names)))

    def test_locale_says_that_RawDoFmt_is_not_localized(self):
        """3.1's library puts one of its own into exec.library, lxa has it in its ROM."""
        p = dict(self.programs["Tests/Probes/locale/basics"])
        result = self.run_there([p])[p["name"]]
        with open(p["expected"], encoding="latin-1") as f:
            expected = suite_ref.normalise(f.read(), p.get("probe"))
        self.assertIn("lb_SysPatches = TRUE\n", expected)
        self.assertEqual(suite_ref.normalise(result["stdout"], p.get("probe")),
                         expected.replace("lb_SysPatches = TRUE\n", "lb_SysPatches = FALSE\n"))

    def test_commodities_goes_whatever_the_user_data_of_input_device_is(self):
        """OpenKick's input.device has a tc_UserData all the time, 3.1's has none."""
        names = ["commodities/flushevents", "exec/disklibs"]
        self.check_probes(names, [dict(self.programs["Tests/Probes/exec/disklibs"], name=OUTSIDE, args="USERDATA")])


def add_probes(number, names):
    setattr(OnTheReference, "test_probes_%d" % number, lambda self: self.check_probes(names))


for number, names in enumerate(PROBES, 1):
    add_probes(number, names)

if __name__ == "__main__":
    unittest.main()
