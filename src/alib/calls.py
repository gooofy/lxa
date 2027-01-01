#!/usr/bin/env python3
"""calls.py - the functions of amiga.lib that only call a library

Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.

    calls.py <prefix of m68k-amigaos-gcc> <directory> <archive> [object...]

A program that includes only <clib/..._protos.h> calls OpenLibrary() like any C
function, with the arguments on the stack.  This makes one object for each such
function, which puts them into the registers, in <directory>, and an archive of
these and the other objects.  Registers and offsets come from the compiler's own
<inline/...> headers.
"""

import concurrent.futures
import os
import re
import subprocess
import sys

# What AmigaOS 3.1 has.  The arguments of mathieeedoubbas and mathieeedoubtrans do
# not fit into a register each: include <proto/...> for these two.
HEADERS = """amigaguide asl battclock battmem cardres cia commodities console datatypes disk diskfont dos exec
    expansion gadtools graphics icon iffparse input intuition keymap layers locale lowlevel mathffp mathieeesingbas
    mathieeesingtrans mathtrans misc nonvolatile potgo ramdrive realtime rexxsyslib timer translator utility wb""".split()

SCRATCH = ("d0", "d1", "a0", "a1")


class Call:
    """name: of the C function; offset, base: what to call; args: (register, number
    of the argument on the stack), with an & before the number of the first one
    when the register gets the address of all from there on"""

    def __init__(self, name, offset, base, args):
        self.name, self.offset, self.base, self.args = name, offset, base, args


def split(text):
    """at the commas that are in no parentheses"""
    parts, depth = [""], 0
    for c in text:
        depth += (c == "(") - (c == ")")
        if c == "," and not depth:
            parts.append("")
        else:
            parts[-1] += c
    return [p.strip() for p in parts]


def parse(text):
    """{name: Call} of an <inline/...> header"""
    text = text.replace("\\\n", " ")
    bases = dict(re.findall(r"^#define (\w+_BASE_NAME) (\w+)$", text, re.M))
    calls, varargs = {}, []
    for name, params, body in re.findall(r"^#define (\w+)\(([^)]*)\)\s+(.*)$", text, re.M):
        params = [p.strip() for p in params.split(",") if p.strip()]
        m = re.match(r"LP(\d+)(NR)?(A4|A5)?(NB)?(?:FP)?\((.*)\)\s*$", body)
        if m:
            count, no_result, a4_a5, no_base = int(m[1]), m[2], m[3], m[4]
            parts = split(m[5])
            first = 2 if no_result else 3
            args = []
            for i in range(count):
                value, register = parts[first + 3 * i + 1:first + 3 * i + 3]
                # the macro exchanges this one with the register that is meant
                if a4_a5 and register == "d7":
                    register = a4_a5.lower()
                args.append((register, params.index(value)))
            base = None if no_base else bases[parts[first + 3 * count + 1]]
            calls[name] = Call(name, int(parts[0], 16), base, args)
            continue
        m = re.match(r"\(\{_sfdc_vararg (_\w+)\[\] = \{([^}]*)\}; (\w+)\((.*)\); \}\)$", body)
        if m:
            varargs.append((name, params, m[1], m[3], split(m[4])))
    for name, params, array, target, values in varargs:
        if target not in calls:
            continue
        where = []
        for value in values:
            if re.search(r"\b%s$" % array, value):
                fixed = [p for p in params if p != "..." and "(%s)" % p in values]
                where.append("&%d" % len(fixed))
            else:
                where.append(params.index(value.strip("()")))
        to = calls[target]
        calls[name] = Call(name, to.offset, to.base, [(register, where[i]) for register, i in to.args])
    return calls


def assembler(call):
    saved = sorted({r for r, _ in call.args if r not in SCRATCH} | {"a6"})
    above = 4 * len(saved) + 4
    lines = ["\t.text", "\t.even", "\t.globl\t_" + call.name, "_%s:" % call.name]
    lines.append("\tmove.l\ta6,-(sp)" if saved == ["a6"] else "\tmovem.l\t%s,-(sp)" % "/".join(saved))
    for register, arg in sorted(call.args, key=lambda a: a[0] == "a6"):
        if str(arg).startswith("&"):
            offset = above + 4 * int(arg[1:])
            if register[0] == "a":
                lines.append("\tlea\t%d(sp),%s" % (offset, register))
            else:
                lines += ["\tmove.l\tsp,%s" % register, "\tadd.l\t#%d,%s" % (offset, register)]
        else:
            lines.append("\tmove.l\t%d(sp),%s" % (above + 4 * arg, register))
    if call.base:
        lines.append("\tmove.l\t_%s,a6" % call.base)
    lines.append("\tjsr\t-%d(a6)" % call.offset)
    lines.append("\tmove.l\t(sp)+,a6" if saved == ["a6"] else "\tmovem.l\t(sp)+,%s" % "/".join(saved))
    return "\n".join(lines + ["\trts", ""])


def all_calls(prefix):
    calls = {}
    for header in HEADERS:
        with open(os.path.join(prefix, "m68k-amigaos", "ndk-include", "inline", header + ".h"), encoding="latin-1") as f:
            for name, call in parse(f.read()).items():
                calls.setdefault(name, call)
    return calls


def main(prefix, directory, archive, *objects):
    os.makedirs(directory, exist_ok=True)
    tool = os.path.join(prefix, "bin", "m68k-amigaos-")

    def assemble(call):
        name = "%s.o" % call.name
        subprocess.run([tool + "as", "-m68000", "-o", os.path.join(directory, name), "-"],
                       input=assembler(call).encode(), check=True)
        return name

    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        names = list(pool.map(assemble, all_calls(prefix).values()))
    archive = os.path.abspath(archive)
    if os.path.exists(archive):
        os.unlink(archive)
    subprocess.run([tool + "ar", "rcs", archive, *map(os.path.abspath, objects)], check=True)
    subprocess.run([tool + "ar", "rcs", archive, *names], cwd=directory, check=True)


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
