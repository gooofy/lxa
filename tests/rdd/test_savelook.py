"""SYS:Tools/SaveLook (Phase 294, doc/look.md) saves the artwork of the AmigaOS it
runs on as a look file.  On lxa that is the look lxa was made with, on the 3.1
reference the file that was saved there before, which is kept with the private
captures (rdd.captures.private_root())."""
import json
import os
import re
import shutil
import struct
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
DISTURB = os.path.join(BUILD, "target", "samples", "Samples", "Tests", "Intuition", "Disturb")
DEFAULT_LOOK = os.path.join(ROOT, "src", "look", "default.look")
ORIGINAL_LOOK = os.path.join(captures.private_root(), "look", "original.look")
HIRES = 0x8000
WB_FONTS = os.path.join(backend_ref.REFSYS, "SYS-aga", "Fonts")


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
        if os.environ.get("RDD_APART"):
            self.skipTest("ctest runs them as rdd_savelook_lxa and rdd_savelook_thereference")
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

    def script(self, text, **kw):
        with open(os.path.join(self.ram, "script"), "w") as f:
            f.write(text)
        self.assertEqual(self.run_lxa("C:Execute", "RAM:script", **kw)[0], 0)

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

    @unittest.skipUnless(os.path.isdir(WB_FONTS), "the fonts of Workbench 3.1 are not here")
    def test_with_the_fonts_of_workbench_the_rom_is_the_same(self):
        code, output = self.save(extra_assigns={"FONTS": WB_FONTS})
        self.assertEqual((code, " 48 sizes" in output), (0, True), output)
        self.assertEqual(self.packed(os.path.join(self.ram, "original.look")), self.packed(DEFAULT_LOOK))

    def test_a_workbench_of_two_colors(self):
        code, output = self.save("RAM:two.look", prepare=lambda lxa: lxa.screenmode_prefs(HIRES, 640, 256, 1))
        self.assertEqual(code, 0, output)
        self.check_look(os.path.join(self.ram, "two.look"))

    @unittest.skipUnless(os.path.isdir(WB_FONTS), "the fonts of Workbench 3.1 are not here")
    def test_little_memory(self):
        """Whatever fails is named; "complete" is only what has everything."""
        assigns = {"FONTS": WB_FONTS}
        full = parts(DEFAULT_LOOK)      # with these fonts it is all of it
        codes = set()
        for free in (232, 256, 280):
            path = os.path.join(self.ram, "%d.look" % free)
            code, output = self.run_lxa(
                "SYS:Tests/Exec/HoldMemory", "%d SYS:Tools/SaveLook RAM:%d.look" % (free * 1024, free),
                extra_assigns=assigns)
            codes.add(code)
            with self.subTest(kilobytes=free):
                self.check_partial(path, code, output, full)
        self.assertEqual(codes, {0, 5, 20})

    @unittest.skipUnless(os.path.isdir(WB_FONTS), "the fonts of Workbench 3.1 are not here")
    def test_no_memory_for_a_moment(self):
        """Another program takes all of it while SaveLook is at work."""
        assigns = {"FONTS": WB_FONTS}
        full = parts(DEFAULT_LOOK)      # with these fonts it is all of it
        path = os.path.join(self.ram, "a.look")
        lost = ""
        # from when images are drawn to the list of the fonts, and when fonts have been loaded
        for wait, hold in ((75, "0 300"), (0, "0 300 sapphire.font")):
            self.script("Run >NIL: SYS:Tools/SaveLook >RAM:said RAM:a.look\n"
                        "SYS:Tests/Exec/HoldMemory 99999999 %d\n"          # only waits
                        "SYS:Tests/Exec/HoldMemory %s\nWait 60\n" % (wait, hold), extra_assigns=assigns)
            output = self.read("said")
            code = 0 if output.endswith("is complete.\n") else 5
            with self.subTest(hold=hold):
                self.check_partial(path, code, output, full)
            os.unlink(path)
            lost += output
        for part in ("DEPTH med", "MENUCHECK for topaz.font 8", r"the menu images for \S+ \d+"):
            self.assertRegex(lost, "Left out: %s: there is not enough memory\n" % part)

    def check_partial(self, path, code, output, full):
        """complete, or something is named, or nothing is there"""
        self.assertEqual("is complete." in output, code == 0, output)
        self.assertEqual("Left out: " in output, code == 5, output)
        for other in ("does not have it", "not made of", "no such gadget"):
            self.assertNotIn(other, output)
        self.assertEqual(os.path.exists(path), code in (0, 5), output)
        if code in (0, 5):
            saved = parts(path)
            self.assertEqual([k for k, v in saved.items() if v != full[k]], [])
            self.assertEqual(len(saved) == len(full), code == 0, output)

    def test_a_font_that_cannot_be_opened(self):
        """a line for each, and only what is not the disk's lack is a warning"""
        fonts = os.path.join(self.dir, "fonts")
        for name in ("gone", "bad"):
            os.makedirs(os.path.join(fonts, name))
            with open(os.path.join(fonts, name + ".font"), "wb") as f:      # FontContentsHeader, one FontContents
                f.write(struct.pack(">HH256sHBB", 0x0f00, 1, b"%s/14" % name.encode(), 14, 0, 0x62))
        code, output = self.save("RAM:a.look QUIET", extra_assigns={"FONTS": fonts})
        self.assertEqual(code, 0, output)
        self.assertEqual(sorted(output.splitlines()), ["Not there: the font bad.font 14: its file is missing",
                                                       "Not there: the font gone.font 14: its file is missing"])
        with open(os.path.join(fonts, "bad", "14"), "wb") as f:
            f.write(b"no font")
        code, output = self.save("RAM:a.look QUIET", extra_assigns={"FONTS": fonts})
        self.assertEqual(code, 5, output)
        self.assertEqual(sorted(output.splitlines()), [
            "Left out: the menu images for bad.font 14: the font cannot be opened",
            "Not there: the font gone.font 14: its file is missing"])
        self.check_look(os.path.join(self.ram, "a.look"))

    def write(self, name, text):
        with open(os.path.join(self.ram, name), "w") as f:
            f.write(text)

    def read(self, name):
        with open(os.path.join(self.ram, name), encoding="latin-1") as f:
            return f.read()

    def test_other_files_are_left_alone(self):
        for name in ("a.look", "a.look.new", "a.look.ne1", "a.look.old"):
            self.write(name, name)
        self.assertEqual(self.save("RAM:a.look QUIET"), (0, ""))
        self.check_look(os.path.join(self.ram, "a.look"))
        for name in ("a.look.new", "a.look.ne1", "a.look.old"):
            self.assertEqual(self.read(name), name)
        self.assertEqual(sorted(os.listdir(self.ram)),
                         ["ENV", "T", "a.look", "a.look.ne1", "a.look.new", "a.look.old"])

    def test_the_old_file_is_not_lost(self):
        """No file gets the name, because the host has it in capitals, too."""
        self.write("a.look", "old\n")
        self.write("A.LOOK", "other\n")
        code, output = self.save("RAM:a.look QUIET")
        self.assertEqual(code, 20, output)
        self.assertRegex(output, r"SaveLook: The old file cannot be replaced: [^\n]*\n\Z")
        left = [n for n in os.listdir(self.ram) if n not in ("ENV", "T")]
        self.assertEqual(sorted(self.read(n) for n in left), ["old\n", "other\n"])
        for name in left:               # the name it has now is told, if it is another one
            if name.endswith(".old"):
                self.assertTrue(output.startswith('The old file is "RAM:%s" now.\n' % name), output)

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
        shutil.copy(DISTURB, exchange)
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

        # somebody activates another window: once, and all the time
        code, output = run("LXAREF:Disturb WINDOW 1 LXAREF:SaveLook LXAREF:once.look QUIET")
        self.assertEqual((code, output), (["RC 0"], ""))
        self.assertTrue(parts(os.path.join(exchange, "once.look")) == parts(ORIGINAL_LOOK), "not what was saved before")
        code, output = run("LXAREF:Disturb WINDOW 3000 LXAREF:SaveLook LXAREF:all.look QUIET")
        self.assertEqual((code, output), (["RC 5"], "Left out: the busy pointer: another window became the active one, "
                                                    "or the mouse was moved\n"))
        self.assertNotIn(("pointer", "", "BUSY"), parts(os.path.join(exchange, "all.look")))

        run("C:Mount SMALL: FROM LXAREF:small")
        run("SYS:System/Format DRIVE SMALL: NAME small NOICONS QUICK FFS")
        code, output = run("LXAREF:SaveLook SMALL:o.look QUIET")
        self.assertEqual((code, output), (["RC 20"], "SaveLook: The file cannot be written: disk is full\n"))
        self.assertIn('"SMALL:" is empty', run("C:List SMALL:")[1])


if __name__ == "__main__":
    unittest.main()
