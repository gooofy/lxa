"""src/alib, lxa's own functions of amiga.lib (Task F2): the calls of libraries that calls.py
makes, the probes of tests/probes/alib with the functions compiled in other ways than the
build does it, and tools/alib_check.py, which finds the compiler's libamiga.a."""
import glob
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.abspath(os.environ.get("LXA_BUILD", os.path.join(ROOT, "build")))
sys.path.insert(0, os.path.join(ROOT, "tools"))

import alib_check  # noqa: E402
from rdd import fd  # noqa: E402
from rdd.pylxa import Lxa  # noqa: E402

ALIB = os.path.join(ROOT, "src", "alib")
PROBES = os.path.join(ROOT, "tests", "probes", "alib")
LIBALIB = os.path.join(BUILD, "target", "alib", "libalib.a")
GCC = os.path.join(fd.M68K_PREFIX, "bin", "m68k-amigaos-gcc")
LIBRARIES = ["-nodefaultlibs", "-Wl,--start-group", "-lnix20", "-lnixmain", "-lnix", "-lstubs", "-lgcc", "-Wl,--end-group"]


def load_calls():
    spec = importlib.util.spec_from_file_location("alib_calls", os.path.join(ALIB, "calls.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def gcc(*args):
    return subprocess.run([GCC, *args], capture_output=True, text=True)


def at_the_call(code):
    """Follows the instructions of assembler(): the registers at the jsr, as ("argument", n) or
    ("address of argument", n), and the call; fails if a register is another one at the end."""
    registers = {"d%d" % i: "d%d before" % i for i in range(8)}
    registers.update({"a%d" % i: "a%d before" % i for i in range(7)})
    before, depth, saved, call = dict(registers), 0, None, None
    for line in code.split("\n"):
        words = line.split()
        if not words or words[0].startswith((".", "_")):
            continue
        op, operands = words[0], words[1] if len(words) > 1 else ""
        at = re.match(r"(\d+)\(sp\),(\w\d)$", operands)
        if op.startswith("move") and operands.endswith(",-(sp)"):
            saved = operands.split(",")[0].split("/")
            depth = 4 * len(saved)
            kept = {r: registers[r] for r in saved}
        elif op.startswith("move") and operands.startswith("(sp)+,"):
            assert operands.split(",")[1].split("/") == saved
            registers.update(kept)
            depth = 0
        elif op == "move.l" and at:
            registers[at[2]] = ("argument", (int(at[1]) - depth - 4) // 4)
        elif op == "lea" and at:
            registers[at[2]] = ("address of argument", (int(at[1]) - depth - 4) // 4)
        elif op == "move.l" and operands.startswith("sp,"):
            registers[operands[3:]] = "sp"
        elif op == "add.l":
            number, register = operands[1:].split(",")
            assert registers[register] == "sp"
            registers[register] = ("address of argument", (int(number) - depth - 4) // 4)
        elif op == "move.l" and operands.startswith("_"):
            registers[operands.split(",")[1]] = operands.split(",")[0]
        elif op == "jsr":
            call = dict(registers), int(re.match(r"-(\d+)\(a6\)", operands)[1])
            registers.update({r: "changed" for r in ("d0", "d1", "a0", "a1")})
        else:
            assert op == "rts" and depth == 0, line
    lost = [r for r in before if before[r] != registers[r] and r not in ("d0", "d1", "a0", "a1")]
    assert not lost, "%s not restored" % lost
    return call


@unittest.skipUnless(os.path.exists(GCC), "no m68k-amigaos-gcc")
class Calls(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.module = load_calls()
        cls.calls = cls.module.all_calls(fd.M68K_PREFIX)

    def test_offsets_and_registers_are_those_of_the_fd_files(self):
        looked_at = 0
        for library in self.module.HEADERS:
            for offset, (name, registers) in fd.functions(library + ".library").items():
                if re.search(r"Private\d+$", name):
                    continue
                with self.subTest(library=library, function=name):
                    values, called = at_the_call(self.module.assembler(self.calls[name]))
                    self.assertEqual(called, -offset)
                    self.assertEqual([values[r] for r in registers], [("argument", i) for i in range(len(registers))])
                    if self.calls[name].base:
                        self.assertEqual(values["a6"], "_" + self.calls[name].base)
                    looked_at += 1
        self.assertGreater(looked_at, 800)

    def test_functions_with_tags(self):
        for name, register, number, base in (("OpenWindowTags", "a1", 1, "_IntuitionBase"), ("SystemTags", "d2", 1, "_DOSBase"),
                                             ("AddAppIcon", "a4", 6, "_WorkbenchBase"), ("VPrintf", None, 0, "_DOSBase"),
                                             ("Printf", "d2", 1, "_DOSBase"), ("CreateGadget", "a2", 3, "_GadToolsBase")):
            values, _ = at_the_call(self.module.assembler(self.calls[name]))
            self.assertEqual(values["a6"], base, name)
            if register:
                self.assertEqual(values[register], ("address of argument", number), name)


@unittest.skipUnless(os.path.exists(GCC) and os.path.exists(LIBALIB), "no m68k-amigaos-gcc or no build")
class CompiledInOtherWays(unittest.TestCase):
    """lxa's build has them for the 68000 with -O2; another program may do as it likes."""

    def test_probes(self):
        for options in (["-m68000", "-O0"], ["-m68020", "-O2"], ["-m68020", "-O0"], ["-m68000", "-Os", "-fomit-frame-pointer"]):
            with tempfile.TemporaryDirectory() as d, self.subTest(options=options):
                objects = []
                for source in sorted(glob.glob(os.path.join(ALIB, "*.[cs]"))):
                    objects.append(os.path.join(d, os.path.basename(source)[:-2] + ".o"))
                    r = gcc(*options, "-Wall", "-Werror", "-c", "-o", objects[-1], source)
                    self.assertEqual(r.returncode, 0, r.stderr)
                for source in sorted(glob.glob(os.path.join(PROBES, "*.c"))):
                    name = os.path.basename(source)[:-2]
                    program = os.path.join(d, name)
                    r = gcc("-m68000", "-O2", "-w", "-mcrt=nix20", "-I" + os.path.dirname(PROBES), "-o", program, source,
                            *objects, *LIBRARIES[:-1], LIBALIB, LIBRARIES[-1])
                    self.assertEqual(r.returncode, 0, r.stderr)
                    with Lxa(build=BUILD) as lxa:
                        lxa.assign("ALIB", d)
                        lxa.run("ALIB:" + name)
                        self.assertTrue(lxa.wait_program_exit(60000), name)
                        output = lxa.output()
                    with open(os.path.join(PROBES, name + ".ref.out"), encoding="latin-1") as f:
                        self.assertEqual(output, f.read(), name)


@unittest.skipUnless(os.path.exists(GCC), "no m68k-amigaos-gcc")
class Check(unittest.TestCase):
    """A program that is linked as the compiler likes it, and the same as link_amiga() does it."""

    def setUp(self):
        self.build = tempfile.mkdtemp(prefix="alib-check-")
        self.addCleanup(shutil.rmtree, self.build)
        os.makedirs(os.path.join(self.build, "target", "maps", "samples"))
        os.makedirs(os.path.join(self.build, "target", "samples"))
        self.program = os.path.join(self.build, "target", "samples", "program")
        self.map = os.path.join(self.build, "target", "maps", "samples", "program.map")
        self.source = os.path.join(self.build, "program.c")
        with open(self.source, "w") as f:
            f.write("#include <clib/alib_protos.h>\n"
                    "int main(void) { struct List list; NewList(&list); return list.lh_Tail != 0; }\n")

    def link(self, *options):
        r = gcc("-mcrt=nix20", "-o", self.program, self.source, *options)
        self.assertEqual(r.returncode, 0, r.stderr)

    def check(self):
        return alib_check.check(os.path.join(self.build, "target"))

    def test_libamiga_is_found(self):
        self.link("-Wl,-Map," + self.map)
        count, problems = self.check()
        self.assertEqual(count, 1)
        self.assertRegex(problems[0], r"^samples/program: has NewList\.o.* of libamiga\.a$")

    def test_a_program_with_lxas_own(self):
        newlist = os.path.join(self.build, "newlist.o")
        self.assertEqual(gcc("-c", "-o", newlist, os.path.join(ALIB, "newlist.c")).returncode, 0)
        self.link(newlist, *LIBRARIES, "-Wl,-Map," + self.map)
        self.assertEqual(self.check(), (1, []))

    def test_a_program_nobody_knows(self):
        self.link()
        self.assertRegex(self.check()[1][0], "^samples/program: no map")

    def test_linked_again_without_a_map(self):
        with open(self.map, "w"):
            pass
        os.utime(self.map, (time.time() - 10,) * 2)
        self.link()
        self.assertRegex(self.check()[1][0], "older")

    def test_cmake_runs_again(self):
        """A program of a rule without link_amiga() fails, and still does after cmake has run again."""
        with open(os.path.join(self.build, "CMakeLists.txt"), "w") as f:
            f.write("cmake_minimum_required(VERSION 3.16)\nproject(t NONE)\nset(M68K_PREFIX %s)\n"
                    "set(TARGET_BINARY_DIR %s/target)\nadd_subdirectory(%s target/alib)\n"
                    "link_amiga(link ${TARGET_BINARY_DIR}/samples/other nix20)\n"
                    % (fd.M68K_PREFIX, self.build, ALIB))
        self.link()
        before = os.path.getmtime(self.program) - 100
        os.utime(self.program, (before, before))
        for run in ("cmake", "cmake again"):
            r = subprocess.run(["cmake", "-S", self.build, "-B", self.build], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            count, problems = self.check()
            self.assertEqual(count, 1, run)
            self.assertRegex(problems[0], "^samples/program: no map")


if __name__ == "__main__":
    unittest.main()
