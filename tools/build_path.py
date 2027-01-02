#!/usr/bin/env python3
"""Fail when a file has a directory of the computer in it that lxa was built on.

    tools/build_path.py [--every-file] --path=<directory>... <file or directory>...

Two tests use it.  build_path_check (Phase 294) looks for the source directory in the ROM and
the Amiga programs: such a path (__FILE__) moves the code behind it, so the ROM's timing
depended on where lxa was built, and its tests passed in one directory and failed in another.
cli_install (tests/cli/test_install.py) looks for the directories of the sources, of the build
and of the user in every file of an installation, which others get.

A path is looked for as it is written, as CMake uses it, and with symbolic links resolved.
One with a single name, such as /src in a container, counts only where a path can begin: not in
/usr/src, but behind "Nu", the bytes of the rts of the function before (m68k).  A longer one
counts anywhere, also behind -I.
"""
import argparse
import os
import re
import sys


def files(paths, every):
    for path in paths:
        if os.path.isfile(path):
            yield path
        for folder, _, names in os.walk(path):
            if every or "CMakeFiles" not in folder.split(os.sep):
                yield from (os.path.join(folder, n) for n in names
                            if every or not n.endswith((".o", ".d", ".map", ".cmake")) and n != "Makefile")


def pattern(path):
    name = re.escape(os.fsencode(path))
    short = path.count(os.sep) == 1
    # not /src/lxa in /src/lxa-old
    return re.compile((rb"(?:(?<![\w.-])|(?<=Nu))" if short else b"") + name + rb"(?![\w.-])")


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--every-file", action="store_true", help="also those that only a build directory has")
    parser.add_argument("--path", action="append", required=True)
    parser.add_argument("places", nargs="+")
    args = parser.parse_args(argv)
    paths = sorted({way(path) for path in args.path for way in (os.path.abspath, os.path.realpath)})
    seen, found = 0, set()
    for name in files(args.places, args.every_file):
        seen += 1
        with open(name, "rb") as f:
            data = f.read()
        for path in paths:
            if pattern(path).search(data):
                found.add(name)
                print("FAIL: %s contains the path %s" % (name, path))
    print("%d files, %d with a path of the build" % (seen, len(found)))
    return 1 if found or not seen else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
