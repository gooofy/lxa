#!/usr/bin/env python3
"""Nothing of the compiler's libamiga.a is in the programs of a build (Task F2).

    alib_check.py <build directory>

libamiga.a is a file of unknown terms (share/lxa/THIRD-PARTY.md), which the
compiler adds to every program unless it is told not to; src/alib has what the
programs need of it.  link_amiga() (src/alib/CMakeLists.txt) lets the linker write
a map of every program, target/maps/<program>.map, which names each file that
went into it.  An Amiga program without such a map fails, too: then nobody knows.

What the build makes is in target/maps/*.list (list_amiga()).  Other programs there
fail when they are newer than these lists, which cmake writes; older ones are
left over from sources that are gone, and are only counted.
"""
import glob
import os
import sys

HUNK_HEADER = b"\0\0\x03\xf3"
FORBIDDEN = "libamiga.a("
# linked by ld itself, with nothing but lxa's own objects
NOT_LOOKED_AT = ("rom", "maps", "alib")


def programs(target):
    """relative paths of the Amiga programs below `target`"""
    for directory, dirs, files in os.walk(target):
        if directory == target:
            dirs[:] = [d for d in dirs if d not in NOT_LOOKED_AT]
        for name in files:
            path = os.path.join(directory, name)
            with open(path, "rb") as f:
                if f.read(4) == HUNK_HEADER:
                    yield os.path.relpath(path, target)


def check(target):
    """(number of programs, number of those left over, [what is wrong])"""
    count, left_over, problems = 0, 0, []
    made, listed_at = set(), 0
    for path in glob.glob(os.path.join(target, "maps", "*.list")):
        listed_at = max(listed_at, os.path.getmtime(path))
        with open(path) as f:
            made.update(os.path.relpath(line, target) for line in f.read().split("\n") if line)
    for program in sorted(programs(target)):
        if program not in made and os.path.getmtime(os.path.join(target, program)) < listed_at:
            left_over += 1
            continue
        count += 1
        path = os.path.join(target, "maps", program + ".map")
        try:
            # the linker writes both within a moment; an older map is of another program
            if os.path.getmtime(path) < os.path.getmtime(os.path.join(target, program)) - 60:
                problems.append("%s: its map is older than the program" % program)
                continue
            with open(path, encoding="utf-8", errors="replace") as f:
                members = sorted({line.split(FORBIDDEN, 1)[1].split(")")[0] for line in f if FORBIDDEN in line})
        except FileNotFoundError:
            problems.append("%s: no map; link it with link_amiga() (src/alib/CMakeLists.txt)" % program)
            continue
        if members:
            problems.append("%s: has %s of libamiga.a" % (program, ", ".join(members)))
    return count, left_over, problems


def main(build):
    count, left_over, problems = check(os.path.join(build, "target"))
    for problem in problems:
        print(problem)
    if not count:
        print("no Amiga program in %s" % build)
        return 1
    print("%d programs, %d with something of libamiga.a or unknown; %d left over from earlier builds not looked at"
          % (count, len(problems), left_over))
    return 1 if problems else 0


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1]))
