"""tools/sp_check.py: what counts as a data pointer in the stack pointer."""
import os
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import sp_check  # noqa: E402


def listing(*instructions):
    return "00000000 <_f>:\n" + "".join("   %x:\tffff\t%s\n" % (2 * i, t) for i, t in enumerate(instructions))


class Found(unittest.TestCase):
    def test_pointer_parked_and_taken_back(self):
        for regs in ("d2,sp", "sp,a4"):
            count, found = sp_check.search(listing("exg " + regs, "movea.l 14(sp),a1", "exg " + regs))
            self.assertEqual((count, len(found)), (3, 2), regs)
            self.assertTrue(found[0].startswith("_f: "))

    def test_a_table_of_addresses_is_no_code(self):
        """0x00f8cf4c in a function table reads as `exg sp,a4`; no code takes the pointer back."""
        self.assertEqual(sp_check.search(listing(".short 0x00f8", "exg sp,a4", ".short 0x00f8"))[1], [])

    def test_other_registers(self):
        self.assertEqual(sp_check.search(listing("exg d2,a4", "exg d2,a4"))[1], [])


if __name__ == "__main__":
    unittest.main()
