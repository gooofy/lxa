"""pyshard.py [-v] [--shard K/N] [--but NAME]... [NAME]...: runs Python tests of the current directory, as
`python3 -m unittest` does.  NAME is a module, a class or a method as there; without one it is every test_*.py.

    --but NAME     leaves out what another test of ctest runs
    --shard K/N    only the K-th of N parts: every N-th test, in the order of the names
    --list         names the tests and runs none

tools/check_shard_coverage.py asks each of ctest's commands for that list: every test has to be in exactly one.
"""

import argparse
import glob
import os
import sys
import unittest


def tests_of(suite):
    for test in suite:
        if isinstance(test, unittest.TestSuite):
            yield from tests_of(test)
        else:
            yield test


def every_module():
    return sorted(os.path.splitext(name)[0] for name in glob.glob("test_*.py"))


def part(text):
    k, n = map(int, text.split("/"))
    if not 1 <= k <= n:
        raise ValueError
    return k, n


def selected(names, but=(), shard=(1, 1)):
    loader = unittest.TestLoader()
    left_out = {test.id() for test in tests_of(loader.loadTestsFromNames(but))}
    tests = [test for test in tests_of(loader.loadTestsFromNames(names or every_module())) if test.id() not in left_out]
    tests.sort(key=lambda test: test.id())
    return tests[shard[0] - 1::shard[1]]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("-v", "--verbose", action="store_true")
    parser.add_argument("--shard", type=part, default=(1, 1))
    parser.add_argument("--but", action="append", default=[])
    parser.add_argument("--list", action="store_true")
    parser.add_argument("names", nargs="*")
    args = parser.parse_args()
    sys.path.insert(0, os.getcwd())
    tests = selected(args.names, args.but, args.shard)
    if args.list:
        for test in tests:
            print(test.id())
    else:
        result = unittest.TextTestRunner(verbosity=1 + args.verbose).run(unittest.TestSuite(tests))
        sys.exit(not (tests and result.wasSuccessful()))


if __name__ == "__main__":
    main()
