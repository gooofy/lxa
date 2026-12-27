"""Deleting run output (Phase 280).

The runner deletes what an earlier run left, in directories whose path the
user chooses.  Every recursive delete of run output goes through `clear` or
`remove`: a non-empty directory is only emptied when it carries the marker
`create` wrote into it, nothing inside tests/golden or the directory of the
private captures is ever deleted, and no symbolic link on the way is followed.
"""

import os
import shutil

from rdd import captures

MARKER = ".rdd-output"
NOTE = "Run output of tools/rdd: the next run deletes the contents of this directory.\n"
GOLDEN_ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
                           "tests", "golden")


class UnsafeOutput(RuntimeError):
    """Something rdd would have to delete is not provably its own."""


def _inside(path, parent):
    return path == parent or path.startswith(os.path.join(parent, ""))


def no_symlinks(path, below):
    """Refuse `path` unless it lies under `below` with no symbolic link in
    between (`below` itself may be one: the user chose it)."""
    path, below = os.path.abspath(path), os.path.abspath(below)
    if path == below or not _inside(path, below):
        raise UnsafeOutput("%s is not inside %s; nothing was deleted" % (path, below))
    step = below
    for part in os.path.relpath(path, below).split(os.sep):
        step = os.path.join(step, part)
        if os.path.islink(step):
            raise UnsafeOutput("%s is a symbolic link; rdd does not delete through links. "
                               "Remove it or choose another --out" % step)


def _not_golden(path):
    for root in (GOLDEN_ROOT, captures.private_root()):
        if root and _inside(os.path.realpath(path), os.path.realpath(root)):
            raise UnsafeOutput("%s is inside the golden directory %s, where rdd deletes nothing; "
                               "choose another --out" % (path, root))


def _empty_or_missing(path):
    return not os.path.lexists(path) or (os.path.isdir(path) and not os.listdir(path))


def check_marked(path):
    """Refuse `path` if it holds anything and the runner did not create it."""
    _not_golden(path)
    if _empty_or_missing(path):
        return
    marker = os.path.join(path, MARKER)
    if not os.path.isfile(marker) or os.path.islink(marker):
        raise UnsafeOutput("%s is not empty and has no %s marker, so rdd did not create it (or an older "
                           "version did): remove it or choose another --out" % (path, MARKER))


def check(path, below):
    """Raise UnsafeOutput unless `clear(path, below)` may run."""
    no_symlinks(path, below)
    check_marked(path)


def create(path):
    """Make the output directory `path`; it is marked as the runner's own
    when it was missing or empty (and is left as it is otherwise)."""
    fresh = _empty_or_missing(path)
    os.makedirs(path, exist_ok=True)
    if fresh:
        with open(os.path.join(path, MARKER), "w") as f:
            f.write(NOTE)


def clear(path, below):
    """Replace the output directory `path` (under `below`) by an empty one."""
    check(path, below)
    if os.path.isdir(path):
        shutil.rmtree(path)
    create(path)


def remove(root, name):
    """Delete the file or directory `name` of the output directory `root`."""
    path = os.path.join(root, name)
    check_marked(root)
    no_symlinks(path, root)
    if os.path.isdir(path):
        shutil.rmtree(path)
    elif os.path.lexists(path):
        os.unlink(path)
