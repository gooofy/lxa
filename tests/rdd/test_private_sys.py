"""pylxa's SYS:S is private: what a program writes to S: never reaches the
checked-in share/lxa/System, and the next run is a first start again."""
import os
import shutil
import sys
import tempfile
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd.pylxa import Lxa  # noqa: E402


class PrivateSys(unittest.TestCase):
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


if __name__ == "__main__":
    unittest.main()
