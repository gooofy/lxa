#!/usr/bin/env python3
"""Fail when compiled m68k code exchanges the stack pointer with a register.

    tools/sp_check.py [--objdump PROGRAM] <file or directory>...

Short of address registers (add_disk_library(... KEEPS_A4) takes one away) GCC
parks a data pointer in sp: `exg d2,sp; movea.l 14(sp),a1; exg d2,sp`.  A task
switch or an interrupt in between saves the registers below that pointer and
overwrites memory.  Cure: a function that needs fewer pointers at once.
ctest sp_check looks at LIBS: and the ROM.
"""
import argparse
import os
import re
import subprocess
import sys

EXG_SP = re.compile(r"\texg\s+(\w+,(sp|a7)|(sp|a7),\w+)\b")
FUNCTION = re.compile(r"^[0-9a-f]+ (?:[0-9a-f]+ (.+)|<(.+)>):$")      # "00000010 00000010 _f:"


def files(paths):
    for path in paths:
        if os.path.isdir(path):
            for directory, _, names in os.walk(path):
                yield from (os.path.join(directory, n) for n in sorted(names))
        else:
            yield path


def search(listing):
    """-> (number of instructions, ["function: line", ...])

    An exchange counts when the same one follows in the function: the compiler
    always takes the stack pointer back.  Without that it is data, for example
    an address in a function table.
    """
    found, function, count = [], "?", 0
    for line in listing.splitlines():
        m = FUNCTION.match(line)
        if m:
            function = m.group(1) or m.group(2)
        elif "\t" in line:
            count += 1
            m = EXG_SP.search(line)
            if m:
                found.append(((function, frozenset(m.group(1).split(","))), line))
    keys = [k for k, _ in found]
    return count, ["%s: %s" % (k[0], " ".join(line.split())) for k, line in found if keys.count(k) > 1]


def exchanges(objdump, path):
    return search(subprocess.run([objdump, "-d", path], capture_output=True, encoding="latin-1", check=True).stdout)


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--objdump", default="/opt/amiga/bin/m68k-amigaos-objdump")
    ap.add_argument("path", nargs="+")
    a = ap.parse_args(argv)
    bad = checked = 0
    for path in files(a.path):
        count, found = exchanges(a.objdump, path)
        if not count:
            print("FAIL: %s has no code to look at" % path)
            bad += 1
        checked += 1
        for f in found:
            print("FAIL: %s: %s" % (os.path.basename(path), f))
        bad += len(found)
    print("sp_check: %d files, %d faults" % (checked, bad))
    return 1 if bad or not checked else 0


if __name__ == "__main__":
    sys.exit(main())
