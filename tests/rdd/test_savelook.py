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
HOLDMEMORY = os.path.join(BUILD, "target", "samples", "Samples", "Tests", "Exec", "HoldMemory")
QUICKFORMAT = os.path.join(BUILD, "target", "samples", "Samples", "Tests", "Dos", "QuickFormat")
DEFAULT_LOOK = os.path.join(ROOT, "src", "look", "default.look")
ORIGINAL_LOOK = captures.original_look()
HIRES = 0x8000
WB_FONTS = os.path.join(backend_ref.REFSYS, "SYS-aga", "Fonts")

BUSY = ("pointer", "", "BUSY")

# Moments are calls that SaveLook makes, never times (tests/exec/holdmemory): library, offset, which call of it
NEVER = 99                              # what HoldMemory and Disturb return when the moment did not come
NEW_IMAGE = "intuition.library 636 "    # NewObjectA()
DRAW_IMAGE = "intuition.library 618 "   # DrawImageState()
NEXT_FILE = "dos.library 108 "          # ExNext(), when FONTS: is read
OPEN_FONT = "diskfont.library 30 "      # OpenDiskFont()
# for how many ticks there is no memory, from which moment on, and what is lost then
HOLDS = ((300, NEW_IMAGE + "1", ("DEPTH med", "MENUCHECK for topaz.font 8")),
         (4, NEW_IMAGE + "18", ("SDEPTH low",)),
         (4, DRAW_IMAGE + "100", ()),
         (3, NEXT_FILE + "5", ()),
         (3, OPEN_FONT + "3", ()))
# when Ctrl-C is pressed: among the images, and among those of other heights
BREAKS = (NEW_IMAGE + "40", NEW_IMAGE + "450")


def parts(path):
    """{name of a part of a look file: its lines}, without where it is from, its hash and the
    places of the glyphs in the strike: default.look leaves topaz 9's to mklook, so packed() compares them"""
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
                name = tuple(words[:{"image": 5, "menu": 4, "rows": 5}.get(words[0], 3)])
                lines = found[name] = []
            lines.append(line.split(" loc ")[0])
    return found


def fnv1a(data):
    h = 2166136261
    for byte in data:
        h = (h ^ byte) * 16777619 & 0xffffffff
    return h


def contents(*sizes, file_id=0x0f00):
    """a contents file: (file, height, style) of each size"""
    return struct.pack(">HH", file_id, len(sizes)) + b"".join(
        struct.pack(">256sHBB", name.encode(), height, style, 0x62) for name, height, style in sizes)


def font_file(height, style):
    """a disk font of nothing but a box as wide as a character of topaz 8"""
    code = struct.pack(">I14xHHI32s", 0x70004e75, 0x0f80, 1, 0, b"box")         # moveq #0,d0; rts; DiskFontHeader
    data = len(code) + 52
    code += struct.pack(">20xHBBHHHHBBIHIII", height, style, 0x62, 8, height - 2, 1, 0, 65, 65, data, 2, data + 2 * height, 0, 0)
    code += b"\xfe\0" * height + struct.pack(">HHHH", 0, 8, 0, 8)                 # the glyph, and where it is
    code += bytes(-len(code) % 4)
    longs = len(code) // 4
    pointers = (data - 52 + 34, data - 52 + 40)                                 # tf_CharData, tf_CharLoc
    return (struct.pack(">6I", 0x3f3, 0, 1, 0, 0, longs) + struct.pack(">II", 0x3e9, longs) + code
            + struct.pack(">3I2II", 0x3ec, 2, 0, *pointers, 0) + struct.pack(">I", 0x3f2))


SECOND = "Not used: a second %s: AmigaOS takes the one of an earlier drawer of FONTS:"

# contents files of healthy fonts of which FixFonts and others say that they are tagged
TAGGED = {"taga": 0x0f00, "tagb": 0x0f02}


def write_fonts(fonts):
    """TAGGED in that drawer"""
    for name, file_id in TAGGED.items():
        os.makedirs(os.path.join(fonts, name))
        with open(os.path.join(fonts, name + ".font"), "wb") as f:
            f.write(contents((name + "/8", 8, 0x80), file_id=file_id))
        with open(os.path.join(fonts, name, "8"), "wb") as f:
            f.write(font_file(8, 0x80))


# the menu images for the size of it that add_far_font() adds
FAR_MENUS = {("menu", "", "MENUCHECK", "15x18"), ("menu", "", "AMIGAKEY", "23x18")}


def add_far_font(first, second):
    """a second size of taga in the first drawer of FONTS:, whose font file is in the
    second one; and a contents file there, which AmigaOS never opens"""
    with open(os.path.join(first, "taga.font"), "wb") as f:
        f.write(contents(("taga/8", 8, 0x80), ("taga/20", 20, 0x80)))
    os.makedirs(os.path.join(second, "taga"))
    with open(os.path.join(second, "taga", "20"), "wb") as f:
        f.write(font_file(20, 0x80))
    with open(os.path.join(second, "taga.font"), "wb") as f:
        f.write(contents(("taga/24", 24, 0)))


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

    def check_partial(self, path, code, output, full):
        """complete, or something is named, or nothing is there"""
        self.assertEqual("is complete." in output, code == 0, output)
        self.assertEqual("Left out: " in output, code == 5, output)
        for other in ("does not have it", "not made of", "no such gadget", "is empty", "cannot be made"):
            self.assertNotIn(other, output)
        self.assertEqual(os.path.exists(path), code in (0, 5), output)
        if code in (0, 5):
            saved = parts(path)
            self.assertEqual([k for k, v in saved.items() if v != full.get(k)], [])
            # with code 5 there may be all: what fails for one font another one has
            if code == 0:
                self.assertEqual(len(saved), len(full), output)


@unittest.skipUnless(os.path.exists(SAVELOOK), "the Amiga programs are not built")
class OnLxa(SaveLookTest):
    def setUp(self):
        super().setUp()
        self.home = os.path.join(self.dir, "home")
        self.ram = os.path.join(self.home, "RAM")
        Lxa(home=self.home).close()                 # makes RAM:

    def run_lxa(self, program, args="", prepare=None, **kw):
        """(return code, output) of the program, on a machine with the files of the one before"""
        with Lxa(home=self.home, look="own", **kw) as lxa:       # what check_look() compares with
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
        for free in (232, 256, 400):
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
        """Another program takes all of it, from a call of SaveLook on."""
        full = parts(DEFAULT_LOOK)      # with these fonts it is all of it
        path = os.path.join(self.ram, "a.look")
        for ticks, call, lost in HOLDS:
            with self.subTest(call=call):
                code, output = self.run_lxa("SYS:Tests/Exec/HoldMemory", "0 %d %s SYS:Tools/SaveLook RAM:a.look"
                                            % (ticks, call), extra_assigns={"FONTS": WB_FONTS})
                self.assertNotEqual(code, NEVER, "the moment did not come")
                self.check_partial(path, code, output, full)
                for part in lost:
                    self.assertRegex(output, "Left out: %s: there is not enough memory\n" % part)

    def lacking_font(self, fonts, name):
        """a font in that drawer whose file is missing"""
        os.makedirs(os.path.join(fonts, name))
        with open(os.path.join(fonts, name + ".font"), "wb") as f:
            f.write(contents((name + "/14", 14, 0)))

    def test_tagged_fonts(self):
        fonts = os.path.join(self.dir, "fonts")
        write_fonts(fonts)
        self.assertEqual(self.save("RAM:a.look QUIET", extra_assigns={"FONTS": fonts}), (0, ""))
        self.check_look(os.path.join(self.ram, "a.look"))

    def test_a_contents_file_that_is_too_short(self):
        fonts = os.path.join(self.dir, "fonts")
        os.mkdir(fonts)
        for size in (0, 2, 100):
            with open(os.path.join(fonts, "of%d.font" % size), "wb") as f:
                f.write(contents(("x/14", 14, 0))[:size])
        code, output = self.save("RAM:a.look QUIET", extra_assigns={"FONTS": fonts})
        self.assertEqual(code, 5, output)
        self.assertEqual(sorted(output.splitlines()), [
            "Left out: the menu images for of%d.font: its file is too short" % n for n in (0, 100, 2)])

    def test_fonts_in_several_drawers(self):
        for name in ("one", "two", "three"):
            self.lacking_font(os.path.join(self.ram, "fonts-" + name), name)
        write_fonts(os.path.join(self.ram, "fonts-one"))
        add_far_font(os.path.join(self.ram, "fonts-one"), os.path.join(self.ram, "fonts-two"))
        self.script("Assign FONTS: RAM:fonts-one\nAssign FONTS: RAM:fonts-two ADD\nAssign FONTS: RAM:fonts-three ADD\n"
                    "SYS:Tools/SaveLook >RAM:said RAM:a.look QUIET\n")
        self.assertEqual(sorted(self.read("said").splitlines()),
                         ["Not there: the font %s.font 14: its file is missing" % n for n in ("one", "three", "two")]
                         + [SECOND % "taga.font"])
        self.assertEqual(FAR_MENUS - set(parts(os.path.join(self.ram, "a.look"))), set())

    def test_a_font_that_cannot_be_opened(self):
        """a line for each, and only what is not the disk's lack is a warning"""
        fonts = os.path.join(self.dir, "fonts")
        for name in ("gone", "bad"):
            self.lacking_font(fonts, name)
        code, output = self.save("RAM:a.look QUIET", extra_assigns={"FONTS": fonts})
        self.assertEqual(code, 0, output)
        self.assertEqual(sorted(output.splitlines()), ["Not there: the font bad.font 14: its file is missing",
                                                       "Not there: the font gone.font 14: its file is missing"])
        with open(os.path.join(fonts, "bad", "14"), "wb") as f:
            f.write(b"no font")
        code, output = self.save("RAM:a.look QUIET", extra_assigns={"FONTS": fonts})
        self.assertEqual(code, 5, output)
        self.assertEqual(sorted(output.splitlines()), [
            "Left out: the menu images for bad.font 14: it cannot be loaded, perhaps for lack of memory",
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
        for call in BREAKS:
            with self.subTest(call=call):
                code, output = self.run_lxa("SYS:Tests/Exec/HoldMemory",
                                            "0 break %s SYS:Tools/SaveLook RAM:c.look" % call)
                self.assertNotEqual(code, NEVER, "the moment did not come")
                self.assertEqual(code, 20)
                self.assertRegex(output, r"SaveLook: Stopped\.\n")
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
        if not ORIGINAL_LOOK:
            self.skipTest("no look/original.look among the private captures")
        inst, lock = backend_ref.take_instance()
        self.addCleanup(lock.close)
        exchange = os.path.join(backend_ref.REFSYS, "inst", str(inst), "exchange")
        selftest.refctl("stop", "--id", str(inst), check=False)
        shutil.rmtree(exchange, ignore_errors=True)
        os.makedirs(exchange)
        shutil.copy(SAVELOOK, exchange)
        shutil.copy(DISTURB, exchange)
        shutil.copy(HOLDMEMORY, exchange)
        shutil.copy(QUICKFORMAT, exchange)
        with open(os.path.join(exchange, "small"), "w") as f:
            f.write(SMALL)
        selftest.refctl("boot", "--id", str(inst))
        self.addCleanup(selftest.refctl, "stop", "--id", str(inst), check=False)
        agent = backend_ref.Agent(inst)
        self.addCleanup(agent.close)

        def run(command):
            """(return code, output)"""
            agent.cmd("RUN >said " + command)
            try:
                code = agent.cmd("WAIT_EXIT 250000", timeout=250)
            except backend_ref.AgentError as e:
                code = e
            with open(os.path.join(exchange, "said"), encoding="latin-1") as f:
                output = f.read()
            if isinstance(code, backend_ref.AgentError):
                self.fail("%s does not end: %s; its output: %r" % (command, code, output))
            return code, output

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

        code, output = run("LXAREF:HoldMemory 0 break %s LXAREF:SaveLook LXAREF:c.look" % BREAKS[0])
        self.assertEqual(code, ["RC 20"], output)
        self.assertRegex(output, r"SaveLook: Stopped\.\n")
        self.assertEqual([n for n in os.listdir(exchange) if n.startswith("c.look")], [])
        self.assertEqual(workbench(), before)

        # healthy fonts that are marked as tagged, names that an earlier drawer has, a font
        # whose file is in another drawer, and one whose file is missing
        fonts = os.path.join(exchange, "fonts")
        write_fonts(fonts)
        with open(os.path.join(fonts, "helvetica.font"), "wb") as f:
            f.write(contents(("helvetica/14", 14, 0)))
        far = os.path.join(exchange, "far")
        add_far_font(fonts, far)
        with open(os.path.join(fonts, "gone.font"), "wb") as f:
            f.write(contents(("gone/14", 14, 0)))
        run("C:Assign FONTS: LXAREF:fonts ADD")
        run("C:Assign FONTS: LXAREF:far ADD")
        code, output = run("LXAREF:SaveLook LXAREF:tagged.look QUIET")
        run("C:Assign FONTS: LXAREF:fonts REMOVE")
        run("C:Assign FONTS: LXAREF:far REMOVE")
        self.assertEqual((code, sorted(output.splitlines())), (["RC 0"], [
            "Not there: the font gone.font 14: its file is missing", SECOND % "helvetica.font", SECOND % "taga.font"]))
        saved = parts(os.path.join(exchange, "tagged.look"))
        self.assertEqual(FAR_MENUS - set(saved), set())
        self.assertTrue({k: v for k, v in saved.items() if k not in FAR_MENUS} == parts(ORIGINAL_LOOK),
                        "not what was saved before")

        # another program takes the memory for a moment while the fonts are looked for
        code, output = run("LXAREF:HoldMemory 0 3 %s5 LXAREF:SaveLook LXAREF:short.look" % NEXT_FILE)
        self.assertNotEqual(code, ["RC %d" % NEVER], "the moment did not come")
        self.check_partial(os.path.join(exchange, "short.look"), int(code[0][3:]), output, parts(ORIGINAL_LOOK))

        # somebody activates another window: once, and all the time
        code, output = run("LXAREF:Disturb WINDOW 1 LXAREF:SaveLook LXAREF:once.look QUIET")
        self.assertEqual((code, output), (["RC 0"], ""))
        self.assertTrue(parts(os.path.join(exchange, "once.look")) == parts(ORIGINAL_LOOK), "not what was saved before")
        code, output = run("LXAREF:Disturb WINDOW 3000 LXAREF:SaveLook LXAREF:all.look QUIET")
        saved = parts(os.path.join(exchange, "all.look"))
        if code != ["RC 0"]:            # a machine so fast that nobody can disturb it between two frames is right, too
            self.assertEqual((code, output), (["RC 5"], "Left out: the busy pointer: another window became the active "
                                                        "one, or the mouse was moved\n"))
            self.assertNotIn(BUSY, saved)
            saved[BUSY] = parts(ORIGINAL_LOOK)[BUSY]
        self.assertTrue(saved == parts(ORIGINAL_LOOK), "not what was saved before")

        run("C:Mount SMALL: FROM LXAREF:small")
        # not SYS:System/Format: once it did its work and did not end
        self.assertEqual(run("LXAREF:QuickFormat SMALL: small"), (["RC 0"], "inhibit\nformat\nrelease\ndone\n"))
        code, output = run("LXAREF:SaveLook SMALL:o.look QUIET")
        self.assertEqual((code, output), (["RC 20"], "SaveLook: The file cannot be written: disk is full\n"))
        self.assertIn('"SMALL:" is empty', run("C:List SMALL:")[1])


if __name__ == "__main__":
    unittest.main()
