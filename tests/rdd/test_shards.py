"""The parts in which ctest runs tests: tests/pyshard.py and tools/check_shard_coverage.py."""

import os
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path[:0] = [os.path.join(ROOT, "tests"), os.path.join(ROOT, "tools")]
import check_shard_coverage  # noqa: E402
import pyshard  # noqa: E402


class Parts(unittest.TestCase):
    def ids(self, *args):
        return [test.id() for test in pyshard.selected(*args)]

    def test_each_test_is_in_one_part(self):
        every = self.ids(["test_shards"])
        self.assertGreater(len(every), 3)
        parts = [self.ids(["test_shards"], (), (k, 3)) for k in (1, 2, 3)]
        self.assertEqual(sorted(sum(parts, [])), every)
        self.assertLessEqual(max(map(len, parts)) - min(map(len, parts)), 1)

    def test_what_is_left_out(self):
        self.assertEqual(self.ids(["test_shards"], ["test_shards.Parts"]), self.ids(["test_shards.Check"]))


class Check(unittest.TestCase):
    def test_a_test_in_no_part_or_in_two(self):
        problems = check_shard_coverage.problems
        self.assertEqual(problems(["a", "b"], {"one": ["a"], "two": ["b"]}), [])
        self.assertEqual(problems(["a", "b"], {"one": ["a"], "two": []}), ["b is in no test of ctest"])
        self.assertEqual(problems(["a", "b"], {"one": ["a", "b"], "two": ["b"]}), ["b is in one and in two"])

    def test_the_list_of_google_test(self):
        listing = ("PlainTest.\n  One\n  DISABLED_Two\nSeeds/DragTest.\n  Stress/0  # GetParam() = 1\n"
                   "DISABLED_OldTest.\n  Three\n")
        self.assertEqual(list(check_shard_coverage.gtest_names(listing)), ["PlainTest.One", "Seeds/DragTest.Stress/0"])


if __name__ == "__main__":
    unittest.main()
