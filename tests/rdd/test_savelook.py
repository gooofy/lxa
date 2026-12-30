"""SYS:Tools/SaveLook (Phase 294, doc/look.md) saves the artwork of the AmigaOS it
runs on as a look file.  On lxa that is the look lxa was made with, on the 3.1
reference the file that was saved there before, which is kept with the private
captures (rdd.captures.private_root())."""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.abspath(os.environ.get("LXA_BUILD", os.path.join(ROOT, "build")))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.join(ROOT, "tools", "refsys"))

import selftest  # noqa: E402
from rdd import backend_ref, captures  # noqa: E402
from rdd.pylxa import Lxa  # noqa: E402

SAVELOOK = os.path.join(BUILD, "target", "sys", "Tools", "SaveLook")
DEFAULT_LOOK = os.path.join(ROOT, "src", "look", "default.look")
ORIGINAL_LOOK = os.path.join(captures.private_root(), "look", "original.look")
HIRES = 0x8000


def parts(path):
    """{name of a part of a look file: its lines}, without where it is from and its hash"""
    found, lines = {}, []
    with open(path, encoding="latin-1") as f:
        for line in f.read().split("\n"):
            words = line.split(" ")
            if words[0] in ("LXA-LOOK", "source", "end", ""):
                continue
            if words[0] in ("font", "glyph", "image", "menu", "rows", "shape", "pointer"):
                if words[0] == "font":
                    font = words[1]
                words.insert(1, font if words[0] == "glyph" else "")
                name = tuple(words[:{"image": 5, "menu": 4, "rows": 4}.get(words[0], 3)])
                lines = found[name] = []
            lines.append(line)
    return found


def fnv1a(data):
    h = 2166136261
    for byte in data:
        h = (h ^ byte) * 16777619 & 0xffffffff
    return h


class SaveLookTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="lxa-savelook-")
        self.addCleanup(tmp.cleanup)
        self.dir = tmp.name

    def packed(self, path):
        """the area of lxa.rom that lxa makes of the file"""
        with open(os.path.join(BUILD, "target", "rom", "look.bin"), "rb") as f:
            size = len(f.read())
        out = os.path.join(self.dir, "look.bin")
        r = subprocess.run([os.path.join(BUILD, "target", "rom", "mklook"), path, out, str(size)],
                           capture_output=True, text=True)
        self.assertEqual((r.returncode, r.stderr), (0, ""))
        with open(out, "rb") as f:
            return f.read()


@unittest.skipUnless(os.path.exists(SAVELOOK), "the Amiga programs are not built")
class OnLxa(SaveLookTest):
    def setUp(self):
        super().setUp()
        self.home = os.path.join(self.dir, "home")
        self.ram = os.path.join(self.home, "RAM")
        Lxa(home=self.home).close()                 # makes RAM:

    def run_lxa(self, program, args="", prepare=None, **kw):
        """(return code, output) of the program, on a machine with the files of the one before"""
        with Lxa(home=self.home, **kw) as lxa:
            if prepare:
                prepare(lxa)
            lxa.run(program, args)
            self.assertTrue(lxa.wait_program_exit(300000), lxa.output())
            return lxa.exit_code(), lxa.output()

    def save(self, args="", **kw):
        return self.run_lxa("SYS:Tools/SaveLook", args, **kw)

    def script(self, text):
        with open(os.path.join(self.ram, "script"), "w") as f:
            f.write(text)
        self.assertEqual(self.run_lxa("C:Execute", "RAM:script")[0], 0)

    def check_look(self, path):
        """It is all of lxa's look, but for menu images in the sizes of fonts that are not there."""
        saved, lxas = parts(path), parts(DEFAULT_LOOK)
        self.assertEqual({k: v for k, v in saved.items() if v != lxas.get(k)}, {})
        self.assertEqual({k[0] for k in lxas if k not in saved} - {"menu"}, set())
        self.assertGreaterEqual(sum(k[0] == "menu" for k in saved), 4)      # for topaz 8 and 9
        with open(path, "rb") as f:
            data = f.read()
        end = data.rindex(b"end ")
        self.assertEqual(data[end:], b"end %08x\n" % fnv1a(data[:end]))

    def test_the_look_of_lxa(self):
        code, output = self.save()
        self.assertEqual(code, 0, output)
        self.assertRegex(output, r"RAM:original\.look is complete\.\n\Z")
        self.assertNotIn("Left out", output)
        self.check_look(os.path.join(self.ram, "original.look"))
        self.assertEqual(sorted(os.listdir(self.ram)), ["ENV", "T", "original.look"])

    @unittest.skipUnless(os.path.isdir(os.path.join(backend_ref.REFSYS, "SYS-aga", "Fonts")),
                         "the fonts of Workbench 3.1 are not here")
    def test_with_the_fonts_of_workbench_the_rom_is_the_same(self):
        code, output = self.save(extra_assigns={"FONTS": os.path.join(backend_ref.REFSYS, "SYS-aga", "Fonts")})
        self.assertEqual((code, " 48 sizes" in output), (0, True), output)
        self.assertEqual(self.packed(os.path.join(self.ram, "original.look")), self.packed(DEFAULT_LOOK))

    def test_a_workbench_of_two_colors(self):
        code, output = self.save("RAM:two.look", prepare=lambda lxa: lxa.screenmode_prefs(HIRES, 640, 256, 1))
        self.assertEqual(code, 0, output)
        self.check_look(os.path.join(self.ram, "two.look"))

    def test_no_memory_is_lost(self):
        one = "C:Avail >RAM:free%d\n"
        save = "SYS:Tools/SaveLook RAM:a.look QUIET\n"
        self.script(save + one % 1 + save + one % 2)        # (after the first time libraries stay)
        with open(os.path.join(self.ram, "free1")) as before, open(os.path.join(self.ram, "free2")) as after:
            self.assertEqual(before.read(), after.read())

    def test_nothing_is_written(self):
        os.mkdir(os.path.join(self.ram, "drawer"))
        for name, why in (("RAM:drawer", "TO must be the name of a file"), ("nosuch:a", "The file cannot be written"),
                          ("RAM:" + "n" * 27, "The file's name is too long")):
            with self.subTest(name):
                code, output = self.save(name)
                self.assertEqual(code, 20, output)
                self.assertRegex(output, r"\ASaveLook: %s[^\n]*\n\Z" % re.escape(why))
        self.assertEqual(os.listdir(os.path.join(self.ram, "drawer")), [])
        self.assertEqual(sorted(os.listdir(self.ram)), ["ENV", "T", "drawer"])

    @unittest.skipIf(os.geteuid() == 0, "root may write everywhere")
    def test_a_protected_volume(self):
        shut = os.path.join(self.dir, "shut")
        os.mkdir(shut, 0o500)
        code, output = self.save("Shut:a.look", prepare=lambda lxa: lxa.drive("DH5", shut, "Shut"))
        self.assertEqual(code, 20, output)
        self.assertRegex(output, r"\ASaveLook: The file cannot be written: [^\n]*\n\Z")
        self.assertEqual(os.listdir(shut), [])

    def test_a_protected_old_file(self):
        self.script("Echo >RAM:old.look old\nProtect RAM:old.look -d\n")
        code, output = self.save("RAM:old.look QUIET")
        self.assertEqual(code, 20, output)
        self.assertRegex(output, r"\ASaveLook: The old file cannot be replaced: [^\n]*\n\Z")
        with open(os.path.join(self.ram, "old.look")) as f:
            self.assertEqual(f.read(), "old\n")
        self.assertFalse(os.path.exists(os.path.join(self.ram, "old.look.new")))

    def test_ctrl_c(self):
        self.script("Run >NIL: SYS:Tools/SaveLook >RAM:said RAM:c.look\nWait 1\nBreak 3\nWait 1\n")
        with open(os.path.join(self.ram, "said")) as f:
            self.assertRegex(f.read(), r"SaveLook: Stopped\.\n\Z")
        self.assertEqual([n for n in os.listdir(self.ram) if n.startswith("c.look")], [])


# a volume of 65 KB
SMALL = """SMALL:
Device = ramdrive.device
Unit = 1
Flags = 0
Surfaces = 2
BlocksPerTrack = 11
Reserved = 2
Interleave = 0
LowCyl = 0 ; HighCyl = 5
Buffers = 5
BufMemType = 1
DosType = 0x444F5301
#
"""


@unittest.skipUnless(os.path.exists(SAVELOOK), "the Amiga programs are not built")
@unittest.skipIf(selftest.missing(), selftest.missing())
class OnTheReference(SaveLookTest):
    def test_amigaos_3_1(self):
        if not os.path.exists(ORIGINAL_LOOK):
            self.skipTest("no look/original.look among the private captures")
        inst, lock = backend_ref.take_instance()
        self.addCleanup(lock.close)
        exchange = os.path.join(backend_ref.REFSYS, "inst", str(inst), "exchange")
        selftest.refctl("stop", "--id", str(inst), check=False)
        shutil.rmtree(exchange, ignore_errors=True)
        os.makedirs(exchange)
        shutil.copy(SAVELOOK, exchange)
        with open(os.path.join(exchange, "small"), "w") as f:
            f.write(SMALL)
        selftest.refctl("boot", "--id", str(inst))
        self.addCleanup(selftest.refctl, "stop", "--id", str(inst), check=False)
        agent = backend_ref.Agent(inst)
        self.addCleanup(agent.close)

        def run(command):
            """(return code, output)"""
            agent.cmd("RUN >said " + command)
            code = agent.cmd("WAIT_EXIT 250000", timeout=250)
            with open(os.path.join(exchange, "said"), encoding="latin-1") as f:
                return code, f.read()

        def workbench():
            """the screens with their windows and gadgets, but for whose they are"""
            agent.cmd("DUMP_TREE tree")
            with open(os.path.join(exchange, "tree"), encoding="latin-1") as f:
                return re.sub(r'"app":\w+', '"app":0', f.read())

        # the agent answers before LoadWB has opened its window
        before = ""
        for _ in range(40):
            last, before = before, workbench()
            if before == last and any(screen["windows"] for screen in json.loads(before)["screens"]):
                break
            agent.cmd("DELAY 25")
        else:
            self.fail("the Workbench does not come to rest")
        code, output = run("LXAREF:SaveLook LXAREF:original.look")
        self.assertEqual(code, ["RC 0"], output)
        saved = os.path.join(exchange, "original.look")
        # the differences are 3.1's artwork: no test log shows it
        self.assertTrue(parts(saved) == parts(ORIGINAL_LOOK), "not what was saved before")
        self.assertTrue(self.packed(saved) == self.packed(ORIGINAL_LOOK))

        self.assertEqual(workbench(), before)

        agent.cmd("RUN >said LXAREF:SaveLook LXAREF:c.look")
        agent.cmd("DELAY 100")
        self.assertIn("SURVIVOR no", agent.cmd("QUIT 10000"))
        self.assertEqual([n for n in os.listdir(exchange) if n.startswith("c.look")], [])
        self.assertEqual(workbench(), before)

        run("C:Mount SMALL: FROM LXAREF:small")
        run("SYS:System/Format DRIVE SMALL: NAME small NOICONS QUICK FFS")
        code, output = run("LXAREF:SaveLook SMALL:o.look QUIET")
        self.assertEqual((code, output), (["RC 20"], "SaveLook: The file cannot be written: disk is full\n"))
        self.assertIn('"SMALL:" is empty', run("C:List SMALL:")[1])


if __name__ == "__main__":
    unittest.main()
