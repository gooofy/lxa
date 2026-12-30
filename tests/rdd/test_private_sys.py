"""pylxa's SYS: is private: what a program writes, replaces or deletes there
never reaches the checked-in share/lxa/System or the build tree, and the next
run is a first start."""
import contextlib
import io
import os
import shutil
import sys
import tempfile
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.abspath(os.environ.get("LXA_BUILD", os.path.join(ROOT, "build")))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import pylxa  # noqa: E402
from rdd.pylxa import Lxa  # noqa: E402


class PrivateSys(unittest.TestCase):
    def test_the_build_tree_changes_while_it_is_copied(self):
        """GTest drivers run test programs in the build tree, which make and
        delete files there: a session that started at that moment died (Task
        S5: "status=crash rc=None" in about one suite run of ten)."""
        with tempfile.TemporaryDirectory() as d:
            source, to = os.path.join(d, "source"), os.path.join(d, "to")
            os.makedirs(os.path.join(source, "sub", "gone"))
            for name in ("a", "a.d", "b", "shut", "sub/c"):
                with open(os.path.join(source, name), "w") as f:
                    f.write(name)
            os.chmod(os.path.join(source, "b"), 0o755)
            os.chmod(os.path.join(source, "shut"), 0)
            copy2 = shutil.copy2

            def slow_copy(src, dst, **kw):
                if src.endswith("/a"):      # deleted after the directory was read
                    os.unlink(src)
                return copy2(src, dst, **kw)
            err = io.StringIO()
            with mock.patch.object(pylxa.shutil, "copy2", slow_copy), contextlib.redirect_stderr(err):
                pylxa.copy_samples(source, to)
            self.assertIn(os.path.join(source, "a"), err.getvalue())
            self.assertNotIn(os.path.join(source, "b"), err.getvalue())
            found = sorted(os.path.relpath(os.path.join(p, n), to) for p, _, names in os.walk(to) for n in names)
            if os.geteuid():
                self.assertEqual(found, ["b", "sub/c"])
            self.assertTrue(os.access(os.path.join(to, "b"), os.X_OK))
            with mock.patch.object(pylxa.shutil, "copy2", side_effect=OSError(28, "No space left on device")), \
                    self.assertRaises(OSError):
                pylxa.copy_samples(source, to)

    @unittest.skipIf(os.geteuid() == 0, "root may read everything")
    def test_a_directory_of_samples_that_cannot_be_listed(self):
        with tempfile.TemporaryDirectory() as d:
            source, to = os.path.join(d, "source"), os.path.join(d, "to")
            for name in ("shut", "real"):
                os.makedirs(os.path.join(source, name))
                with open(os.path.join(source, name, "f"), "w"):
                    pass
            os.symlink("real", os.path.join(source, "link"))
            os.chmod(os.path.join(source, "shut"), 0)
            self.addCleanup(lambda: os.path.isdir(source) and os.chmod(os.path.join(source, "shut"), 0o755))
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                pylxa.copy_samples(source, to)
            os.chmod(os.path.join(source, "shut"), 0o755)
            self.assertIn(os.path.join(source, "shut"), err.getvalue())
            self.assertTrue(os.path.isfile(os.path.join(to, "link", "f")))
            with mock.patch.object(pylxa.os, "scandir", side_effect=OSError(5, "Input/output error")), \
                    self.assertRaises(OSError):
                pylxa.copy_samples(source, to)

    @unittest.skipIf(os.geteuid() == 0, "root may read everything")
    def test_no_session_without_a_part_of_the_system(self):
        """Libraries and commands do not change under a test: one that cannot
        be copied must stop the session, not make lxa look incomplete."""
        for shut in ("target/sys/Libs/asl.library", "target/sys/Devs/serial.device", "target/sys/Rexxc", "target/sys/C/List", "System/S", "System/Fonts"):
            with self.subTest(shut), tempfile.TemporaryDirectory() as d:
                target = os.path.join(d, "target")
                shutil.copytree(os.path.join(BUILD, "target", "sys"), os.path.join(target, "sys"),
                                ignore=shutil.ignore_patterns("regina", "CMakeFiles"))
                os.makedirs(os.path.join(target, "samples", "Samples"))
                system = os.path.join(d, "System")
                shutil.copytree(os.path.join(ROOT, "share", "lxa", "System"), system)
                os.makedirs(os.path.join(system, "Fonts"), exist_ok=True)
                lxa = Lxa.__new__(Lxa)      # only the copying
                lxa.build = d
                path = os.path.join(d, shut)
                mode = os.stat(path).st_mode
                os.chmod(path, 0)
                try:
                    with self.assertRaises((OSError, shutil.Error)):
                        lxa._make_sys(os.path.join(d, "SYS"), system, None, os.path.join(d, "BUILT"))
                finally:
                    os.chmod(path, mode)

    def test_a_program_writes_to_its_own_s(self):
        with tempfile.TemporaryDirectory() as d:
            # a copy, so that a failure cannot write into the repository either
            system = os.path.join(d, "System")
            shutil.copytree(os.path.join(ROOT, "share", "lxa", "System"), system, symlinks=True)
            before = sorted(os.listdir(os.path.join(system, "S")))
            self.assertIn("Startup-Sequence", before)
            with mock.patch.dict(os.environ, LXA_SYSTEM_DIR=system), Lxa() as lxa:
                lxa.run("C:Copy", "S:Startup-Sequence S:private-sys-test")
                self.assertTrue(lxa.wait_exit(20000))
                mine = os.path.join(lxa._tmp, "SYS", "S")
                self.assertEqual(sorted(os.listdir(mine)), sorted(before + ["private-sys-test"]))
            self.assertEqual(sorted(os.listdir(os.path.join(system, "S"))), before)

    def test_a_program_changes_its_own_libs(self):
        with tempfile.TemporaryDirectory() as d:
            system = os.path.join(d, "System")
            shutil.copytree(os.path.join(ROOT, "share", "lxa", "System"), system)
            # a system directory that has libraries of somebody else's
            for name in ("one.library", "two.library", "gadgets/one.gadget"):
                path = os.path.join(system, "Libs", name)
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, "w") as f:
                    f.write(name)
            home = os.path.join(d, "home")

            def files():
                return {os.path.relpath(os.path.join(p, n), system): os.stat(os.path.join(p, n)).st_mtime_ns
                        for p, _dirs, names in os.walk(system) for n in names}

            def run(program, args):
                with Lxa(home=home) as lxa:
                    lxa.run(program, args)
                    self.assertTrue(lxa.wait_exit(20000))
                    return lxa.output()

            before = files()
            self.assertIn("Libs/one.library", before)
            libs = os.path.join(home, "SYS", "Libs")
            with mock.patch.dict(os.environ), mock.patch.object(pylxa, "SYSTEM", system):
                os.environ.pop("LXA_SYSTEM_DIR", None)
                # new file, file replaced, file deleted - twice: the second time
                # the name must not lead to a file behind the private one
                run("C:Copy", "S:Startup-Sequence LIBS:new.library")
                self.assertIn("new.library", os.listdir(libs))
                run("C:Copy", "S:Startup-Sequence LIBS:one.library")
                run("C:Delete", "LIBS:two.library")
                self.assertIn("No file", run("C:Delete", "LIBS:two.library SYS:Libs/two.library"))
                self.assertNotIn("two.library", os.listdir(libs))
                run("C:Copy", "S:Startup-Sequence LIBS:gadgets/one.gadget")
                run("C:Copy", "S:Startup-Sequence GADGETS:mine.gadget")
                self.assertIn("mine.gadget", os.listdir(os.path.join(libs, "gadgets")))
            self.assertEqual(files(), before)

    def test_the_current_and_the_home_directory_are_out_of_reach(self):
        """lxa's drives HOME: and CWD: do not exist in a session."""
        with tempfile.TemporaryDirectory() as d, mock.patch.dict(os.environ, HOME=d):
            victim = os.path.join(d, "victim")
            self.addCleanup(os.chdir, os.getcwd())
            os.chdir(d)
            for path in ("CWD:victim", "HOME:victim", "SYS:victim", "victim"):
                with open(victim, "w"):
                    pass
                with Lxa() as lxa:
                    lxa.run("C:Delete", path)
                    lxa.frames(200)     # no exit: "Please insert volume" for the first two
                    self.assertNotIn("Deleted", lxa.output())
                self.assertTrue(os.path.exists(victim), path)

    def test_no_path_leads_out_of_the_drives(self):
        """Neither `..` nor `/` above the root nor a Linux path."""
        with tempfile.TemporaryDirectory() as d, tempfile.TemporaryDirectory() as apps:
            victim = os.path.join(d, "victim")
            with open(victim, "w") as f:
                f.write("mine\n")
            for drive in ("SYS:", "RAM:", "T:", "APPS:", ""):
                for up in ("../" * 12, "/" * 12, "/"):
                    path = drive + up + d[1:]
                    with Lxa(apps=apps) as lxa:
                        for program, args in (("C:Type", path + "/victim"), ("C:MakeDir", path + "/new"),
                                              ("C:Copy", "S:Startup-Sequence %s/new" % path),
                                              ("C:Rename", "S:Startup-Sequence %s/new" % path),
                                              ("C:Rename", path + "/victim T:mine"), ("C:Delete", path + "/victim")):
                            lxa.run(program, args)
                            self.assertTrue(lxa.wait_exit(20000), (program, args))
                        self.assertNotIn("mine\n", lxa.output())
                    self.assertEqual(os.listdir(d), ["victim"], path)

    def test_the_build_tree_is_out_of_reach(self):
        """Every Delete runs twice: behind the private file there is no other."""
        with tempfile.TemporaryDirectory() as d:
            build = os.path.join(d, "build")        # a copy, so that a failure harms nothing
            os.makedirs(os.path.join(build, "target"))
            for name in ("host", os.path.join("target", "rom")):
                os.symlink(os.path.join(BUILD, name), os.path.join(build, name))
            target = os.path.join(build, "target")
            for name in ("sys", "samples"):
                shutil.copytree(os.path.join(BUILD, "target", name), os.path.join(target, name),
                                ignore=shutil.ignore_patterns("regina", "CMakeFiles"))
            shared = os.path.join(d, "System")
            shutil.copytree(os.path.join(ROOT, "share", "lxa", "System"), shared)

            def files():
                return {os.path.relpath(os.path.join(p, n), target): os.stat(os.path.join(p, n)).st_mtime_ns
                        for p, _dirs, names in os.walk(target) for n in names}

            before = files()
            victims = ["SYS:Libs/asl.library", "LIBS:locale.library", "C:List", "SYS:C/Type",
                       "SYS:System/RexxMast", "SYS:Rexxc/RX", "SYS:SimpleGad", "SYS:Tests/Dos/NoFastMem"]
            for i, system in enumerate((None, shared)):
                with mock.patch.dict(os.environ):
                    os.environ.pop("LXA_SYSTEM_DIR", None)
                    if system:
                        os.environ["LXA_SYSTEM_DIR"] = system
                    home = os.path.join(d, "home%d" % i)
                    for again in (False, True):
                        with Lxa(build=build, home=home) as lxa:
                            lxa.run("C:Delete", " ".join(victims))
                            self.assertTrue(lxa.wait_exit(20000))
                            if again:
                                self.assertEqual(lxa.output(), "No file to delete\n")
                            for v in [] if again else victims:
                                self.assertIn(v + "  Deleted", lxa.output())
                    with Lxa(build=build, home=home) as lxa:
                        lxa.run("C:Copy", "S:Startup-Sequence C:Type")
                        self.assertTrue(lxa.wait_exit(20000))
                self.assertEqual(files(), before)


if __name__ == "__main__":
    unittest.main()
