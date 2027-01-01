#!/usr/bin/env python3
"""
check_shard_coverage.py - Does ctest run every test, and each in one place only?

ctest runs a large Google Test driver, and the Python tests of tests/cli and
tests/rdd, in several parts.  A test that no part has is never run, and nothing
else would say so; one that two parts have takes its time twice.  This asks ctest
for its commands and each program for the tests that it would run.

Exit code 0: every test is in exactly one of ctest's tests.
Exit code 1: some are not; they are named.

Usage:
    python tools/check_shard_coverage.py [--build DIR]
"""

import argparse
import collections
import glob
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PYTHON_TESTS = ("tests/cli", "tests/rdd")


def output(command, cwd):
    return subprocess.run(command, cwd=cwd, stdout=subprocess.PIPE, text=True, check=True).stdout


def ctest_commands(build):
    """(name, command, directory) of each test"""
    for test in json.loads(output(["ctest", "--test-dir", build, "--show-only=json-v1"], build))["tests"]:
        directory = [p["value"] for p in test.get("properties", ()) if p["name"] == "WORKING_DIRECTORY"]
        yield test["name"], test.get("command", []), directory[0] if directory else build


def gtest_names(listing):
    """`listing`: what --gtest_list_tests prints.  Disabled tests are left out."""
    suite = ""
    for line in listing.splitlines():
        name = line.split("#")[0].rstrip()
        if not line.startswith(" "):
            suite = name
        elif "DISABLED_" not in suite + name:
            yield suite + name.strip()


def problems(every, parts):
    """every: the names of all tests; parts: {ctest's name: the names it runs}"""
    where = collections.defaultdict(list)
    for part, names in parts.items():
        for name in names:
            where[name].append(part)
    return ["%s is in no test of ctest" % name for name in every if name not in where] + \
           ["%s is in %s" % (name, " and in ".join(found)) for name, found in where.items() if len(found) > 1]


def check_drivers(commands, build):
    drivers = collections.defaultdict(dict)
    for name, command, cwd in commands:
        for i, word in enumerate(command):
            if word.endswith("_gtest") and os.path.dirname(word) == os.path.join(build, "tests", "drivers"):
                drivers[word][name] = list(gtest_names(output(command[i:] + ["--gtest_list_tests"], cwd)))
    found = ["%s is in no test of ctest" % os.path.basename(source)
             for source in sorted(glob.glob(os.path.join(ROOT, "tests", "drivers", "*_gtest.cpp")))
             if os.path.join(build, "tests", "drivers", os.path.basename(source)[:-4]) not in drivers]
    for driver, parts in drivers.items():
        every = gtest_names(output([driver, "--gtest_list_tests"], build))
        found += [os.path.basename(driver) + ": " + problem for problem in problems(every, parts)]
    return found, sum(len(parts) > 1 for parts in drivers.values())


def check_python(commands, directory):
    directory = os.path.join(ROOT, directory)
    shard = os.path.join(ROOT, "tests", "pyshard.py")
    parts = {name: output(command[command.index(shard) - 1:] + ["--list"], cwd).split()
             for name, command, cwd in commands if shard in command and cwd == directory}
    return problems(output([sys.executable, shard, "--list"], directory).split(), parts)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    parser.add_argument("--build", default=os.path.join(ROOT, "build"))
    build = os.path.abspath(parser.parse_args().build)
    commands = list(ctest_commands(build))
    found, sharded = check_drivers(commands, build)
    for directory in PYTHON_TESTS:
        found += check_python(commands, directory)
    if found:
        print("FAIL:\n  " + "\n  ".join(found))
        print("Correct the FILTER strings, or the names of the Python tests, in tests/drivers/CMakeLists.txt.")
        sys.exit(1)
    print("OK: every test is in exactly one test of ctest (%d drivers in parts)." % sharded)


if __name__ == "__main__":
    main()
