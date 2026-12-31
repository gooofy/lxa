#!/usr/bin/env python3
"""Fail when a program for the Amiga has the path of the source directory in it (Phase 294).

    tools/build_path.py <source directory> <file or directory>...

Such a path (__FILE__) moves the code behind it, so the ROM's timing depended on where
lxa was built: its tests passed in one directory and failed in another (ctest build_path_check).
"""
import os
import sys


def files(paths):
    for path in paths:
        if os.path.isfile(path):
            yield path
        for folder, _, names in os.walk(path):
            if "CMakeFiles" not in folder.split(os.sep):
                yield from (os.path.join(folder, n) for n in names
                            if not n.endswith((".o", ".d", ".map", ".cmake")) and n != "Makefile")


def main(argv):
    source = os.path.realpath(argv[0]).encode() + b"/"
    seen, found = 0, []
    for path in files(argv[1:]):
        seen += 1
        with open(path, "rb") as f:
            if source in f.read():
                found.append(path)
    for path in found:
        print("FAIL: %s contains the path %s" % (path, source.decode()))
    print("%d files, %d with the path of the sources" % (seen, len(found)))
    return 1 if found or not seen else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
