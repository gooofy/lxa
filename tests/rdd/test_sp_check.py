"""tools/sp_check.py: what counts as a data pointer in the stack pointer."""
import os
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import sp_check  # noqa: E402


def listing(*instructions, function="_f"):
    """as objdump prints it for a hunk file"""
    return "\n00000000 00000000 %s:\n" % function + "".join("   %x:\tffff\t%s\n" % (2 * i, t) for i, t in enumerate(instructions))


class Found(unittest.TestCase):
    def test_pointer_parked_and_taken_back(self):
        for regs in ("d2,sp", "sp,a4"):
            count, found = sp_check.search(listing("exg " + regs, "movea.l 14(sp),a1", "exg " + regs))
            self.assertEqual((count, len(found)), (3, 2), regs)
            self.assertTrue(found[0].startswith("_f: "))

    def test_a_table_of_addresses_is_no_code(self):
        """0x00f8cf4c in a function table reads as `exg sp,a4`; no code takes the pointer back."""
        self.assertEqual(sp_check.search(listing(".short 0x00f8", "exg sp,a4", ".short 0x00f8"))[1], [])

    def test_the_pair_is_in_one_function(self):
        two = listing("exg sp,a4", function="_table") + listing("exg sp,a4", function="_other")
        self.assertEqual(sp_check.search(two), (2, []))
        two = listing("exg d2,sp", "exg d2,sp", function="_bad") + listing("exg d2,sp", function="_table")
        self.assertEqual([f.split(":")[0] for f in sp_check.search(two)[1]], ["_bad", "_bad"])

    def test_the_other_way_objdump_names_a_function(self):
        self.assertTrue(sp_check.search("00000000 <_g>:\n   0:\tc58f\texg d2,sp\n   2:\tc58f\texg d2,sp\n")[1][0]
                        .startswith("_g: "))

    def test_other_registers(self):
        self.assertEqual(sp_check.search(listing("exg d2,a4", "exg d2,a4"))[1], [])


if __name__ == "__main__":
    unittest.main()
