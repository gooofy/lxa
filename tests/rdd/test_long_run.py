"""A long session in a file manager uses up no locks, files or memory.

Directory Opus 5 reads a drawer more than a hundred times, copies files while
its menus are opened, shows its settings beside two listers and ends.  What
is lost shows in the numbers, which are printed with -v.
"""
import json
import os
import re
import shutil
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import backend_lxa, scenario  # noqa: E402

BUILD = os.environ.get("LXA_BUILD", os.path.join(ROOT, "build"))
SCENARIO = os.path.join(ROOT, "tests", "scenarios", "workflows", "dopus5.yaml")
CTRL_X, RAMIGA = 0x32, 0x80
FILE = {"Work/From": "Shopping", "Work/To": "ReadMe"}      # one that only this drawer has
CHANGES = 120
COPIES = 12


class Session:
    def __init__(self, tmp):
        self.scn = scenario.Scenario(SCENARIO)
        self.app = os.path.join(tmp, "LXAREF", "rddapp", self.scn.manifest["dir"])
        shutil.copytree(self.scn.app_host_dir(), self.app, symlinks=True)
        self.scn.seed_into(self.app)
        with open(os.path.join(self.app, "Work", "From", "Large"), "wb") as f:
            f.write(bytes(300000))
        self.dump = os.path.join(tmp, "dump")
        self.lxa = backend_lxa.boot(self.scn, tmp, self.app, BUILD)

    def use(self):
        """(locks, open files, free memory)"""
        locks, files = self.lxa.dos_use()
        return locks, files, self.lxa.free_memory()

    def path(self, x, y, name):
        """Another drawer in the lister whose path field is at x, y."""
        lxa = self.lxa
        lxa.click(x, y)
        lxa.frames(15)
        lxa.key(CTRL_X, RAMIGA)
        lxa.frames(5)
        lxa.text_start()
        lxa.type("DOpus5:%s\n" % name)
        for _ in range(60):
            lxa.frames(10)
            lxa.text_dump(self.dump)
            with open(self.dump, encoding="latin-1") as f:
                if FILE[name] in f.read():
                    lxa.frames(120)     # until then it is busy and takes no clicks
                    return True
        return False

    def windows(self):
        self.lxa.dump_tree(self.dump)
        with open(self.dump) as f:
            return re.findall(r'"title": "([^"]*)"', f.read())


def installed():
    try:
        return os.path.isdir(scenario.Scenario(SCENARIO).app_host_dir())
    except (OSError, scenario.ScenarioError):
        return False


@unittest.skipUnless(installed() and os.path.exists(os.path.join(BUILD, "host")),
                     "lxa or Directory Opus 5 is not there")
class LongRun(unittest.TestCase):
    def test_nothing_is_used_up(self):
        os.environ["LXA_STDIO_FILE"] = "1"
        tmp = tempfile.mkdtemp(prefix="rdd-long-")
        self.addCleanup(shutil.rmtree, tmp, True)
        s = Session(tmp)
        self.addCleanup(s.lxa.close)
        lxa = s.lxa
        said = []

        def note(what):
            said.append((what,) + s.use())
            return said[-1]
        lxa.run(s.scn.lxa_program(), s.scn.args, stack=s.scn.stack)
        self.assertGreaterEqual(lxa.wait_window_title("Ram Disk", 60000), 0)
        lxa.frames(800)
        start = note("one lister")

        # one lister, one drawer after the other
        for i in range(CHANGES + 20):
            if i == 20:
                early = note("after 20 changes of the drawer")
            self.assertTrue(s.path(400, 238, "Work/To" if i % 2 else "Work/From"), "change %d" % i)
        late = note("after %d changes" % (CHANGES + 20))
        self.assertEqual(late[1:3], early[1:3])
        self.assertLess(early[3] - late[3], 20000)

        # two listers; copies, and menus while they run
        s.path(400, 238, "Work/From")
        lxa.menu("Listers/New")
        lxa.frames(300)
        lxa.menu("Listers/Tile/Horizontally")
        lxa.frames(300)
        s.path(300, 240, "Work/To")
        lxa.menu("Listers/Make Dest")
        lxa.frames(60)
        large = os.path.join(s.app, "Work", "To", "Large")
        for i in range(COPIES):
            if i == 2:
                early = note("after 2 copies")
            if os.path.exists(large):
                os.remove(large)
            lxa.click(30, 62)
            lxa.frames(30)
            lxa.click(136, 40)
            for k in range(6):
                lxa.frames(4)
                lxa.drag([(20, 4), (40, 30), (100, 4), (120, 40), (100, 4), (100, 4)])
            lxa.frames(300)
            self.assertEqual(os.path.getsize(large) if os.path.exists(large) else -1, 300000, "copy %d" % i)
        late = note("after %d copies" % COPIES)
        self.assertEqual(late[1:3], early[1:3])
        self.assertLess(early[3] - late[3], 20000)

        # the settings beside them
        for i in range(4):
            if i == 1:
                early = note("after the settings")
            lxa.key(0x04, RAMIGA)
            self.assertGreaterEqual(lxa.wait_window_title("Environment", 90000), 0)
            lxa.frames(100)
            s.path(300, 240, "Work/From" if i % 2 else "Work/To")
            lxa.click(540, 210)
            lxa.frames(200)
            self.assertFalse([w for w in s.windows() if "Environment" in w])
        late = note("after 4 times the settings")
        self.assertEqual(late[1:3], early[1:3])
        self.assertLess(early[3] - late[3], 20000)

        lxa.menu("Opus/Quit...")
        lxa.frames(100)
        lxa.key(0x44)
        self.assertTrue(lxa.wait_program_exit(20000))
        lxa.frames(100)
        end = note("after the end")
        if any(a in ("-v", "--verbose") for a in sys.argv):
            for line in said:
                print("%-36s %3d locks %3d files %9d bytes free" % line)
        # what stays are its assigns and one lock for each volume it has listed
        self.assertLess(end[1], start[1])
        self.assertEqual(end[2], 0)
        self.assertGreater(end[3], start[3])


if __name__ == "__main__":
    unittest.main()
