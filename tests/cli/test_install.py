"""What `make install` puts on the disk: it runs from wherever it is, with its own files and
not with those of another lxa on the same computer, and it does not tell who built it."""

import os
import pwd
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
ROM = os.path.join(BUILD, "target", "rom", "lxa.rom")


def cache():
    with open(os.path.join(BUILD, "CMakeCache.txt")) as f:
        return dict(re.findall(r"^([A-Za-z_0-9]+):[A-Z]+=(.*)$", f.read(), re.M))


def home_of_the_user():
    """not $HOME first, which is often a temporary one in tests"""
    try:
        return pwd.getpwuid(os.getuid()).pw_dir
    except KeyError:                                # as in a container
        return os.path.expanduser("~")


@unittest.skipUnless(os.path.exists(LXA) and os.path.exists(ROM), "lxa is not built")
class InstallTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.top = os.path.realpath(tempfile.mkdtemp(prefix="test-install-"))
        cls.addClassCleanup(shutil.rmtree, cls.top)
        cls.cache = cache()
        # as a package is made.  (With a component's name CMake leaves install_manifest.txt alone,
        # which says what the user has installed.)
        dest = os.path.join(cls.top, "dest")
        subprocess.run([cls.cache["CMAKE_COMMAND"], "--install", BUILD, "--component", "Unspecified"], check=True,
                       env={**os.environ, "DESTDIR": dest}, stdout=subprocess.DEVNULL)
        cls.installed = dest + os.path.abspath(cls.cache["CMAKE_INSTALL_PREFIX"])

    def setUp(self):
        self.dir = tempfile.mkdtemp(dir=self.top)
        self.cwd = self.path("cwd")
        os.mkdir(self.cwd)

    def path(self, *names):
        return os.path.join(self.dir, *names)

    def start(self, lxa, *args, **env):
        """with a fresh home, or `home`; `places` are in the place of those in /usr"""
        home = env.pop("home", None) or tempfile.mkdtemp(dir=self.dir, prefix="home-")
        places = env.pop("places", ())
        env = hostenv.private(home, LXA_AUDIO="0", LXA_CLIPBOARD="0", LXA_TEST_PLACES=":".join(places), **env)
        r = subprocess.run([lxa, *args], cwd=self.cwd, env=env, stdin=subprocess.DEVNULL, capture_output=True, timeout=60)
        return r.returncode, r.stdout.decode(), r.stderr.decode()

    def write(self, path, data):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(data)

    def foreign_rom(self, where, rom_map=True):
        """a ROM that is none, which lxa names"""
        self.write(where + "/lxa.rom", "foreign")
        if rom_map:
            self.write(where + "/lxa.rom.map", "")

    def data(self, name, rom=True, system=True):
        """a data directory <name>, which S:Whose tells; rom: True, False, "foreign", or "no map" for a foreign one without it"""
        where = self.path(name)
        os.makedirs(where)
        if system:
            shutil.copytree(os.path.join(self.installed, "share", "lxa", "System"), where + "/System")
            self.write(where + "/System/S/Whose", name)
        if rom is True:
            self.copy_rom(where)
        elif rom:
            self.foreign_rom(where, rom != "no map")
        return where

    def copy_rom(self, where):
        os.makedirs(where, exist_ok=True)
        for name in ("lxa.rom", "lxa.rom.map"):
            shutil.copy(os.path.join(self.installed, "share", "lxa", name), where)

    def program(self, *names):
        path = self.path(*names)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        shutil.copy(os.path.join(self.installed, "bin", "lxa"), path)
        return path

    def system_of(self, lxa, name, **env):
        rc, out, err = self.start(lxa, "C:Type", "S:Whose", **env)
        self.assertEqual((rc, out.strip()), (0, name), err)

    def rom_of(self, lxa, path, **env):
        rc, out, err = self.start(lxa, "C:Type", "S:Whose", **env)
        self.assertEqual((rc, out), (125, ""), err)
        self.assertIn("lxa: %s is not an lxa ROM\n" % path, err)

    # -- whose files

    def test_its_own_files_first(self):
        """An older lxa in /usr does not fill the home of this one."""
        other = self.data("other", rom="foreign")
        self.data("own/share/lxa")
        self.system_of(self.program("own", "bin", "lxa"), "own/share/lxa", places=[other])

    def test_through_a_link(self):
        """What lies beside the link is not what lies beside the program."""
        self.data("own/share/lxa")
        other = self.data("other/share/lxa", rom="foreign")
        os.mkdir(self.path("other", "bin"))
        link = self.path("other", "bin", "lxa")
        os.symlink(self.program("own", "bin", "lxa"), link)
        self.system_of(link, "own/share/lxa", places=[other])

    def test_a_build_has_its_own_files(self):
        other = self.data("other", rom="foreign")
        lxa = self.program("build", "host", "bin", "lxa")
        self.data("build/target/sys", rom=False)
        self.copy_rom(self.path("build", "target", "rom"))
        self.system_of(lxa, "build/target/sys", places=[other])

    def test_the_named_directory(self):
        """LXA_DATA_DIR, its ROM, too, if it has one"""
        lxa = self.program("own", "bin", "lxa")
        self.data("own/share/lxa")
        self.system_of(lxa, "named", LXA_DATA_DIR=self.data("named", rom=False))
        named = self.data("with", rom="foreign")
        self.rom_of(lxa, named + "/lxa.rom", LXA_DATA_DIR=named)

    def test_the_fixed_places(self):
        """In their order, when there is nothing beside the program; the ROM is the one that belongs to SYS:."""
        lxa = self.program("alone", "bin", "lxa")
        first, second = self.data("first"), self.data("second", rom="foreign")
        bare = self.data("bare", rom="foreign", system=False)
        no_rom = self.data("no-rom", rom=False)
        self.system_of(lxa, "first", places=[first, second])
        self.system_of(lxa, "first", places=[self.path("nosuch"), bare, first])
        self.rom_of(lxa, second + "/lxa.rom", places=[second, first])
        self.system_of(lxa, "no-rom", places=[no_rom, first])

    def test_a_rom_in_the_home(self):
        """counts when no installation has one"""
        lxa = self.program("alone", "bin", "lxa")
        whole, no_rom, home = self.data("whole"), self.data("no-rom", rom=False), self.path("home")
        os.mkdir(home)
        self.system_of(lxa, "whole", places=[whole], home=home)
        self.foreign_rom(home + "/.lxa")
        self.system_of(lxa, "whole", places=[whole], home=home)
        self.rom_of(lxa, home + "/.lxa/lxa.rom", places=[no_rom], home=home)

    def test_a_rom_beside_the_program(self):
        """without System: it goes before that of a whole installation, which gives SYS:"""
        other = self.data("other")
        for beside, rom in (("installed/share/lxa", "installed/share/lxa"), ("build/target/sys", "build/target/rom")):
            with self.subTest(beside):
                lxa = self.program(*(("installed", "bin", "lxa") if "installed" in beside else ("build", "host", "bin", "lxa")))
                os.makedirs(self.path(beside))
                self.copy_rom(self.path(rom))
                self.system_of(lxa, "other", places=[other])
                self.foreign_rom(self.path(rom))
                self.rom_of(lxa, self.path(rom, "lxa.rom"), places=[other])
                self.system_of(lxa, "other", LXA_DATA_DIR=other)

    def test_a_rom_without_its_map(self):
        """does not count, wherever it is; when there is no other, lxa says what is missing"""
        lxa, alone = self.program("own", "bin", "lxa"), self.program("alone", "bin", "lxa")
        whole, no_map, no_rom = self.data("whole"), self.data("no-map", rom="no map"), self.data("no-rom", rom=False)
        self.data("own/share/lxa", rom="no map")
        self.system_of(lxa, "own/share/lxa", places=[whole])
        self.system_of(alone, "no-map", places=[no_map, whole])
        self.system_of(alone, "no-map", places=[whole], LXA_DATA_DIR=no_map)
        home = self.path("home")
        os.mkdir(home)
        self.system_of(alone, "whole", places=[whole], home=home)
        self.foreign_rom(home + "/.lxa", rom_map=False)
        prefix = self.path("prefix")
        self.foreign_rom(prefix, rom_map=False)
        for program, where, env in ((lxa, self.path("own/share/lxa"), {}), (alone, no_map, {"places": [no_map]}),
                                    (alone, no_map, {"LXA_DATA_DIR": no_map}),
                                    (alone, home + "/.lxa", {"places": [no_rom], "home": home}),
                                    (alone, prefix, {"places": [no_rom], "LXA_PREFIX": prefix})):
            with self.subTest(where=where, env=env):
                rc, out, err = self.start(program, "C:Type", "S:Whose", **env)
                self.assertEqual((rc, out), (125, ""), err)
                self.assertRegex(err, r"(?m)^lxa: [^\n]*%s/lxa\.rom\.map is missing" % re.escape(where))

    def test_a_linked_rom(self):
        """its map is beside the link, or beside the file that it leads to"""
        alone, store, where = self.program("alone", "bin", "lxa"), self.path("store"), self.path("linked")
        no_rom = self.data("no-rom", rom=False)
        self.foreign_rom(store)
        os.rename(store + "/lxa.rom", store + "/abc.rom")
        os.mkdir(where)
        os.symlink("../store/abc.rom", where + "/lxa.rom")
        os.rename(store + "/lxa.rom.map", where + "/lxa.rom.map")
        self.rom_of(alone, where + "/lxa.rom", places=[no_rom, where])
        os.rename(where + "/lxa.rom.map", store + "/abc.rom.map")
        self.rom_of(alone, store + "/abc.rom", places=[no_rom, where])
        os.rename(store + "/abc.rom.map", store + "/other.map")
        rc, out, err = self.start(alone, "C:Type", "S:Whose", places=[no_rom, where])
        self.assertEqual((rc, out), (125, ""), err)
        self.assertIn("lxa: %s/lxa.rom.map is missing" % where, err)

    def test_the_places_in_usr(self):
        """The other tests put their own in the place of these."""
        with open(os.path.join(self.installed, "bin", "lxa"), "rb") as f:
            self.assertIn(b"\0/usr/local/share/lxa:/usr/share/lxa\0", f.read())

    def test_no_rom_from_the_current_directory(self):
        for name in (".", "src/rom"):
            self.foreign_rom(os.path.join(self.cwd, name))
        lxa = self.program("alone", "bin", "lxa")
        self.system_of(lxa, "data", places=[self.data("data")])
        rc, _, err = self.start(lxa, "C:Type", "S:Whose")
        self.assertEqual(rc, 125)
        self.assertIn("lxa.rom not found", err)

    # -- what is installed

    def test_it_can_be_moved(self):
        first, second = self.path("first"), self.path("another place")
        shutil.copytree(self.installed, first, symlinks=True)
        subprocess.run(["cp", "-a", first, second], check=True)
        os.rename(first, first + "-gone")
        os.rename(self.installed, self.installed + "-gone")
        try:
            rc, out, err = self.start(os.path.join(second, "bin", "lxa"), "Dir", "SYS:")
        finally:
            os.rename(self.installed + "-gone", self.installed)
        self.assertEqual(rc, 0, err)
        self.assertRegex(err, r"\Alxa: [^\n]*/\.lxa[^\n]*\n\Z")         # the first run says so, and nothing else
        for drawer in ("C", "Devs", "Libs", "S", "System"):
            self.assertRegex(out, r"(?m)^ +%s \(dir\)" % drawer)

    def test_no_path_of_the_builder(self):
        """Neither the sources, nor the build, nor the home of who built it, in no file."""
        if self.cache.get("LXA_COVERAGE", "OFF").upper() in ("ON", "1", "TRUE", "YES"):
            self.skipTest("built for coverage: gcov has to find the sources")
        paths = {self.cache["CMAKE_HOME_DIRECTORY"], self.cache["CMAKE_CACHEFILE_DIR"], home_of_the_user()}
        r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "build_path.py"), "--every-file",
                            *("--path=" + p for p in paths if p.strip("/")), self.installed],
                           stdout=subprocess.PIPE, text=True)
        self.assertEqual(r.returncode, 0, r.stdout)


class BuildPathTest(unittest.TestCase):
    """what the test before relies on: tools/build_path.py"""

    def found(self, path, text):
        with tempfile.NamedTemporaryFile() as f:
            f.write(text)
            f.flush()
            r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "build_path.py"), "--path=" + path, f.name],
                               stdout=subprocess.PIPE, text=True)
        self.assertEqual(r.returncode, int("FAIL" in r.stdout), r.stdout)
        return r.returncode == 1

    def test_a_short_path(self):
        """as in a container: it is none in the middle of another path"""
        for path, text in (("/src", b"/usr/src/debug/x.c"), ("/lxa", b"share/lxa/System"), ("/lxa", b"../lxa/x"),
                           ("/src", b"/src-old/x.c")):
            self.assertFalse(self.found(path, text), text)
        # the compiler puts a function's texts right behind the rts ("Nu") of the one before it
        for path, text in (("/src", b"Nu/src/lxa/rom/x.c"), ("/src", b"\0/src/lxa/vfs.c\0"), ("/src", b"/src"),
                           ("/lxa", b"a=/lxa/x.c"), ("/lxa", b"(/lxa)")):
            self.assertTrue(self.found(path, text), text)

    def test_a_longer_path(self):
        for text in (b"-I/home/me/lxa/src", b"/home/me/lxa", b"x/home/me/lxa\0"):
            self.assertTrue(self.found("/home/me/lxa", text), text)
        self.assertFalse(self.found("/home/me/lxa", b"/home/me/lxa-old/x"))

    def test_a_user_without_an_entry(self):
        with mock.patch("pwd.getpwuid", side_effect=KeyError), mock.patch.dict(os.environ, HOME="/some/where"):
            self.assertEqual(home_of_the_user(), "/some/where")


if __name__ == "__main__":
    unittest.main()
