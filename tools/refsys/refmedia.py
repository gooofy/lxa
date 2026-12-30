#!/usr/bin/env python3
"""Where the user's AmigaOS media are.

A name such as LXA_REF_OS_DIR counts from the environment, else from
tools/refsys/local.conf (lines NAME=path, `~` is HOME; git ignores the file),
in a git worktree without one from the main checkout's.

  tools/refsys/refmedia.py LXA_REF_OS_DIR      prints the path, or nothing
"""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CONF = os.path.join("tools", "refsys", "local.conf")

sys.path.insert(0, os.path.join(ROOT, "tools"))
from rdd.captures import main_checkout


def configured(root=ROOT):
    """The settings of local.conf, {} without one."""
    for base in (root, main_checkout(root)):
        try:
            with open(os.path.join(base, CONF), encoding="utf-8") as f:
                lines = [line.strip() for line in f]
        except FileNotFoundError:
            continue
        return {name.strip(): value.strip() for name, value in
                (line.split("=", 1) for line in lines if "=" in line and not line.startswith("#"))}
    return {}


def media_path(name, root=ROOT):
    """The path that `name` stands for; "" when nobody has said."""
    return os.environ.get(name) or os.path.expanduser(configured(root).get(name, ""))


if __name__ == "__main__":
    print(media_path(sys.argv[1]))
