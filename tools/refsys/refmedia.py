#!/usr/bin/env python3
"""Where the user's AmigaOS media are.

A name such as LXA_REF_OS_DIR counts from the environment, else from
tools/refsys/local.conf (lines NAME=path; `~` is HOME; quotes around the path,
`export ` before the name and ` # comment` are allowed; git ignores the file), in a git worktree without one from the main checkout's.

  tools/refsys/refmedia.py LXA_REF_OS_DIR      prints the path, or nothing
"""

import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CONF = os.path.join("tools", "refsys", "local.conf")

sys.path.insert(0, os.path.join(ROOT, "tools"))
from rdd.captures import main_checkout


LINE = re.compile(r"""(?:export\s+)?(\w+)\s*=(?:\s*"([^"]*)"|\s*'([^']*)'|(?!\s+\#)\s*([^"'\s].*?)|)(?:\s+\#.*)?""")


def parse(lines, where):
    """{name: path}; ends the program at a line that it does not understand."""
    out = {}
    for n, line in enumerate(lines, 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        m = LINE.fullmatch(line)
        if not m:
            sys.exit("%s, line %d: not NAME=path: %s" % (where, n, line))
        out[m[1]] = m[2] or m[3] or m[4] or ""
    return out


def configured(root=ROOT):
    """The settings of local.conf, {} without one."""
    for base in (root, main_checkout(root)):
        path = os.path.join(base, CONF)
        try:
            with open(path, encoding="utf-8") as f:
                return parse(f, path)
        except FileNotFoundError:
            continue
    return {}


def media_path(name, root=ROOT):
    """The path that `name` stands for; "" when nobody has said."""
    return os.environ.get(name) or os.path.expanduser(configured(root).get(name, ""))


if __name__ == "__main__":
    print(media_path(sys.argv[1]))
