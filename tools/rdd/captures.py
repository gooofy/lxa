"""Where the reference captures of a golden are.

The `ref/` of a golden shows a program at work on AmigaOS 3.1: pictures,
window trees, texts and the files it saved.  Captures of our own programs and
of freely licensed ones stand beside the golden in the repository.  Captures
of programs that are not freely licensed are kept outside of the repository:

    ../lxa-private-goldens/<app>/<scenario>/ref/      (or $LXA_PRIVATE_GOLDENS)

`keeps_outside` is the only rule that says which is which, from the app's
manifest (`corpus.is_free`), and `ref_dir` the only lookup.  The golden's
scenario.yaml and golden.json are always in the repository; `ref_sha256` in
golden.json says which captures they were made with.
"""

import hashlib
import json
import os
import re

import yaml

from rdd import corpus, scenario

ROOT = scenario.ROOT
PUBLIC_FILES = ("scenario.yaml", "golden.json")


def main_checkout(root=ROOT):
    """The repository's main checkout, also when `root` is a git worktree."""
    try:
        with open(os.path.join(root, ".git")) as f:
            gitdir = os.path.join(root, f.read().split("gitdir:", 1)[1].strip())
        with open(os.path.join(gitdir, "commondir")) as f:
            common = os.path.normpath(os.path.join(gitdir, f.read().strip()))
    except (OSError, IndexError):       # a directory, no repository, or no worktree
        return root
    return os.path.dirname(common) if os.path.basename(common) == ".git" else root


def private_root():
    """The directory with the captures that are kept outside."""
    return os.path.abspath(os.environ.get("LXA_PRIVATE_GOLDENS") or
                           os.path.join(main_checkout(), "..", "lxa-private-goldens"))


def private_root_problem():
    """Why the private directory cannot be used, or None."""
    where = os.path.realpath(private_root())
    for repo in {os.path.realpath(ROOT), os.path.realpath(main_checkout())}:
        if where == repo or where.startswith(os.path.join(repo, "")):
            return "the directory for private captures, %s, is inside the repository %s" % (where, repo)
    return None


def _own_programs():
    """The SYS: paths of the samples, tests and gallery pages built from this repository."""
    with open(os.path.join(ROOT, "samples", "CMakeLists.txt")) as f:
        text = f.read()
    return (set(re.findall(r'"[^"|\n]+\|[^"|\n]+\|([^"|\n]+)"', text)) |
            {"Tests/Gallery/" + n for n in re.findall(r'"[^"|\n]+\|([^"|\n]+)"', text)})


def keeps_outside(gdir):
    """Whether the captures of the golden `gdir` stay out of the repository:
    unless its scenario runs a program of ours or a freely licensed app."""
    try:
        with open(os.path.join(gdir, "scenario.yaml")) as f:
            app = yaml.safe_load(f)["app"]
        if "manifest" not in app:
            return app["sample"] not in _own_programs()
        with open(os.path.join(scenario.APPS_META, app["manifest"] + ".json")) as f:
            return not corpus.is_free(json.load(f))
    except (OSError, ValueError, KeyError, TypeError, yaml.YAMLError):
        return True


def ref_dir(gdir):
    """The directory with the reference bundles of the golden `gdir`."""
    if not keeps_outside(gdir):
        return os.path.join(gdir, "ref")
    app, name = os.path.abspath(gdir).split(os.sep)[-2:]
    return os.path.join(private_root(), app, name, "ref")


def checksum(ref):
    """One SHA-256 over the names and contents of all files below `ref`."""
    lines = []
    for top, _, files in os.walk(ref):
        for name in files:
            path = os.path.join(top, name)
            with open(path, "rb") as f:
                lines.append("%s  %s\n" % (hashlib.sha256(f.read()).hexdigest(),
                                           os.path.relpath(path, ref).replace(os.sep, "/")))
    return hashlib.sha256("".join(sorted(lines, key=lambda s: s[66:])).encode("utf-8", "surrogateescape")).hexdigest()


def missing(gdir):
    """A line that says so when the private captures of `gdir` are not there."""
    ref = ref_dir(gdir)
    if os.path.isdir(ref) or not keeps_outside(gdir):
        return None
    return ("no reference captures in %s; those of programs that are not freely licensed are kept "
            "outside of the repository (LXA_PRIVATE_GOLDENS)" % ref)


def mismatch(gdir, golden):
    """Why the captures of `gdir` are not those of its golden.json, or None."""
    ref = ref_dir(gdir)
    if missing(gdir):
        return None
    if not os.path.isdir(ref):
        return "the reference captures %s are missing" % ref
    if not golden.get("ref_sha256"):
        return "golden.json has no ref_sha256"
    if checksum(ref) != golden["ref_sha256"]:
        return ("the reference captures in %s are not those golden.json was made with%s"
                % (ref, " (private captures and repository are of different age: bring both up to date)"
                   if keeps_outside(gdir) else ""))
    return None


def strays(root):
    """What must not be in the repository below the golden directory `root`:
    the `ref/` of golden directories that are kept outside, and stray files."""
    out = []
    for top, dirs, files in os.walk(root):
        dirs.sort()
        parts = os.path.relpath(top, root).split(os.sep)
        if len(parts) == 3 and parts[2] == "ref":
            dirs[:] = []
            if keeps_outside(os.path.dirname(top)):
                out.append(os.path.relpath(top, root))
            continue
        out += [os.path.relpath(os.path.join(top, f), root) for f in sorted(files)
                if len(parts) != 2 or f not in PUBLIC_FILES]
    return out
