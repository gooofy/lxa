"""Phase 235: LXA_OVERRIDE loads the user's own AmigaOS 3.1 disk library."""
import os
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.environ.get("LXA_BUILD", os.path.join(ROOT, "build"))
WB_LIBS = os.environ.get("LXA_OVERRIDE_DIR", os.path.expanduser("~/.cache/lxa/refsys/SYS-aga/Libs"))

RUN = """
import sys
sys.path.insert(0, %r)
from rdd.pylxa import Lxa
l = Lxa(build=%r)
l.run(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else "")
l.wait_exit(10000)
print("RC=%%s" %% l.exit_code())
print(l.output())
l.close()
""" % (os.path.join(ROOT, "tools"), BUILD)


def run(program, args="", override=None):
    env = dict(os.environ)
    env.pop("LXA_OVERRIDE", None)
    if override:
        env["LXA_OVERRIDE"] = override
    r = subprocess.run([sys.executable, "-c", RUN, program, args], capture_output=True, text=True,
                       env=env, errors="replace", timeout=120)
    return r.stdout, r.stderr


@unittest.skipUnless(any(os.path.exists(os.path.join(BUILD, "host", "lib", n)) for n in ("liblxa.so", "liblxa.dylib")), "liblxa not built")
@unittest.skipUnless(os.path.exists(os.path.join(WB_LIBS, "iffparse.library")),
                     "no Workbench 3.1 Libs/ (build the reference system)")
class Override(unittest.TestCase):
    def ident(self, name, override=None):
        out, err = run("SYS:Tests/Exec/LibIdent", name + ".library", override)
        m = re.search(r"neg=(\d+) pos=(\d+) code=(\w+)", out)
        self.assertIsNotNone(m, out)
        self.assertIn("RC=0", out)
        return m.groups(), err

    def test_libident_switches_to_the_users_binary(self):
        # a library of lxa's ROM: the user's binary runs in RAM
        own, _ = self.ident("diskfont")
        wb, err = self.ident("diskfont", "diskfont")
        self.assertIn("LXA_OVERRIDE: diskfont.library from", err)
        self.assertEqual("rom", own[2])
        self.assertEqual("ram", wb[2])

    def test_override_replaces_lxas_disk_libraries(self):
        # both are loaded from LIBS: and have the 3.1 version; their bases
        # differ in size
        for name in ("asl", "commodities", "iffparse", "locale"):
            with self.subTest(name):
                own, _ = self.ident(name)
                wb, err = self.ident(name, name)
                self.assertIn("LXA_OVERRIDE: %s.library from" % name, err)
                self.assertEqual("ram", own[2])
                self.assertEqual("ram", wb[2])
                self.assertNotEqual(own, wb)

    def test_app_runs_with_overridden_library(self):
        out, _ = run("SYS:Tests/IffParse/Basic", "", "iffparse")
        self.assertIn("RC=0", out)

    def test_file_requester_of_3_1_lists_and_selects(self):
        # it reads a drawer with packets of its own (SendPkt() of
        # ACTION_EXAMINE_NEXT): its list was empty until lxa's file system
        # answered those (Phase 279)
        name = "interactive-aslfile"
        env = dict(os.environ, LXA_OVERRIDE="asl", LXA_OVERRIDE_DIR=WB_LIBS)
        with tempfile.TemporaryDirectory() as tmp:
            r = subprocess.run([sys.executable, "-m", "rdd", "run", "--backend", "lxa", "--build", BUILD,
                                "--out", tmp, os.path.join(ROOT, "tests", "scenarios", name + ".yaml")],
                               cwd=os.path.join(ROOT, "tools"), env=env, capture_output=True, text=True,
                               timeout=120)
            self.assertEqual(0, r.returncode, r.stdout + r.stderr)
            with open(os.path.join(tmp, name, "lxa.log"), errors="replace") as f:
                self.assertIn("LXA_OVERRIDE: asl.library from", f.read())
            with open(os.path.join(tmp, name, "lxa", "result", "stdout.txt")) as f:
                got = f.read()
        with open(os.path.join(ROOT, "tests", "golden", "AslFile", name, "ref", "result", "stdout.txt")) as f:
            self.assertEqual(f.read(), got)

    def test_rom_resident_libraries_are_refused(self):
        _, err = run("SYS:Tests/Exec/LibIdent", "graphics.library", "graphics")
        self.assertIn("not a disk library of AmigaOS 3.1", err)


if __name__ == "__main__":
    unittest.main()
