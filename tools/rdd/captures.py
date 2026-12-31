"""Where the reference captures of a golden are.

The `ref/` of a golden shows a program at work on AmigaOS 3.1: pictures,
window trees, texts and the files it saved.  Pictures show the
fonts and gadgets of AmigaOS, so all of them are kept outside of the repository:

    ../lxa-private-goldens/<app>/<scenario>/ref/      (or $LXA_PRIVATE_GOLDENS)

The rest stands beside the golden in the repository for our own programs and for
freely licensed ones, and outside, too, for all others.  `keeps_outside` is the
only rule that says which is which, from the app's manifest (`corpus.is_free`)
and the scenario's `wb31`; `ref_dir` and `pictures_dir` are the only lookups.
The golden's scenario.yaml and golden.json are always in the repository;
`ref_sha256` in golden.json says which captures they were made with,
`pictures_sha256` which pictures.

lxa's pixels can equal those pictures only when lxa has the look of 3.1, which is
there, too: look/original.look (`original_look`).  Without the pictures or the
look a golden is compared in lxa's own look, without its pictures
(`without_pictures`).

An output of a test program that shows the look (rows of pixels, checksums of them)
is in the repository with stars in their place (`hide_look`); the whole one is
there, too, under the same name as below tests/ (`whole_output`).

The private directory is a git repository of its own, because it has the only
copy of these captures: promote replaces nothing there that is not committed.
"""

import glob
import hashlib
import json
import os
import re
import subprocess

import yaml

from rdd import corpus, pylxa, scenario

ROOT = scenario.ROOT
PUBLIC_FILES = ("scenario.yaml", "golden.json")
PICTURE = ".png"
PROMOTE = ".promote-"       # promote builds and keeps things under this name; it leaves none behind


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
    """The directory with the captures that are kept outside.  A relative
    LXA_PRIVATE_GOLDENS counts from the main checkout, wherever rdd runs."""
    return os.path.abspath(os.path.join(main_checkout(), os.environ.get("LXA_PRIVATE_GOLDENS") or
                                        os.path.join("..", "lxa-private-goldens")))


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
    """Whether the captures of the golden `gdir` stay out of the repository."""
    return not runs_public(os.path.join(gdir, "scenario.yaml"))


def runs_public(path):
    """Whether the scenario file runs a program of ours or a freely licensed app, and
    no Workbench 3.1 program (`wb31: true`) beside it, so that everybody may see it."""
    try:
        with open(path) as f:
            doc = yaml.safe_load(f)
        app = doc["app"]
        if doc.get("wb31"):             # it runs programs of the Workbench 3.1
            return False
        if "manifest" not in app:
            return app["sample"] in _own_programs()
        with open(os.path.join(scenario.APPS_META, app["manifest"] + ".json")) as f:
            return corpus.is_free(json.load(f))
    except (OSError, ValueError, KeyError, TypeError, yaml.YAMLError):
        return False


def ref_dir(gdir):
    """The directory with the reference bundles of the golden `gdir`; their
    pictures are in pictures_dir()."""
    return pictures_dir(gdir) if keeps_outside(gdir) else os.path.join(gdir, "ref")


def pictures_dir(gdir):
    """The directory with the pictures of these bundles, as <snapshot>/screen.png."""
    app, name = os.path.abspath(gdir).split(os.sep)[-2:]
    return os.path.join(private_root(), app, name, "ref")


def original_look():
    """The look file with the fonts and images of AmigaOS 3.1, or None when it is not here."""
    path = os.path.join(private_root(), "look", "original.look")
    return path if os.path.isfile(path) else None


def no_original_look():
    """Says so when it is not here, or None."""
    return None if original_look() else ("no look/original.look in %s, the look of AmigaOS 3.1 (LXA_PRIVATE_GOLDENS, "
                                         "doc/look.md)" % private_root())


def original_look_problem():
    """Why lxa cannot run with it, or None: it is not here, or lxa cannot use it, or it
    leaves something out.  Only the first is a reason to skip a test."""
    try:
        return no_original_look() or pylxa.check_look(original_look(), whole=True)
    except (RuntimeError, OSError) as e:
        return str(e)


def whole_output(expected):
    """The path of the whole output of a program whose expected output `expected`, below
    tests/, has stars where it shows the look."""
    return os.path.join(private_root(), os.path.relpath(expected, os.path.join(ROOT, "tests")))


def pictures(ref):
    """The pictures below `ref`."""
    return sorted(os.path.join(top, n) for top, _, files in os.walk(ref) for n in files if n.endswith(PICTURE))


def checksum(ref, of_pictures=False):
    """One SHA-256 over the names and contents of all files below `ref` but the
    pictures, or of these alone."""
    lines = []
    for top, _, files in os.walk(ref):
        for name in files:
            if name.endswith(PICTURE) != of_pictures:
                continue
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
    age = " (private captures and repository are of different age: bring both up to date)"
    if checksum(ref) != golden["ref_sha256"]:
        return ("the reference captures in %s are not those golden.json was made with%s"
                % (ref, age if keeps_outside(gdir) else ""))
    where = pictures_dir(gdir)
    if pictures(where) and checksum(where, of_pictures=True) != golden.get("pictures_sha256"):
        return "the reference pictures in %s are not those golden.json was made with%s" % (where, age)
    return None


def without_pictures(gdir, golden):
    """Why the pictures of the golden cannot be compared here, or None (also when it has none)."""
    if not golden.get("pictures_sha256"):
        return None
    if not pictures(pictures_dir(gdir)):
        return "no reference pictures in %s (LXA_PRIVATE_GOLDENS)" % pictures_dir(gdir)
    return no_original_look()


def look_part(pattern, under=None):
    """What in the lines of an output shows the look, for hide_look(): a regular
    expression, or its group `look`.  With `under` only in lines below a heading, the
    last line that begins without a space, in which that one is found.  ValueError if
    one of them is none, or if the pattern is found in an empty line."""
    try:
        parts = re.compile(pattern), under and re.compile(under)
    except re.error as e:
        raise ValueError("%s: %s" % (e.pattern, e)) from e
    if parts[0].search(""):
        raise ValueError("%s: is found everywhere" % pattern)
    return parts


def hide_look(text, parts):
    """The text with a star for all that shows the look (look_part()), and the
    numbers of these lines.  A whole line becomes as many stars as it has letters.
    What is hidden stays as it is when it is hidden once more."""
    def star(m):
        group = "look" if "look" in m.re.groupindex else 0
        if m.group(group) == m.string:
            return "*" * len(m.string)
        a, b = m.span(group)
        return m.string[m.start():a] + "*" + m.string[b:m.end()]

    out, hidden, heading = [], [], ""
    for number, line in enumerate(text.split("\n"), 1):
        if line.strip("*") and not line.startswith(" "):
            heading = line
        found = False
        for pattern, under in parts:
            if not under or under.search(heading):
                line, n = pattern.subn(star, line)
                found = found or n > 0
        out.append(line)
        if found:
            hidden.append(number)
    return "\n".join(out), hidden


def _git(where, *args):
    """git's answer in the directory `where` -> (output or None, error text)"""
    env = {k: v for k, v in os.environ.items()      # a hook's variables name another repository
           if k not in ("GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_COMMON_DIR", "GIT_OBJECT_DIRECTORY")}
    try:
        p = subprocess.run(["git", "-C", where, *args], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except OSError as e:
        return None, str(e)
    if p.returncode:
        return None, p.stderr.decode("utf-8", "replace").strip()
    return p.stdout.decode("utf-8", "surrogateescape"), ""


def _is_repository(where):
    """Whether `where` is the top of a git work tree (not a directory in one) -> (bool, error text)"""
    top, err = _git(where, "rev-parse", "--show-toplevel")
    return top is not None and os.path.realpath(top.rstrip("\n")) == os.path.realpath(where), err


def promote_problem(app, name):
    """Why promote must not write the private captures of the golden, or None."""
    where = private_root()
    problem = private_root_problem()
    if problem:
        return problem
    ok, err = _is_repository(where)
    if not ok:
        return ("the directory for private captures, %s, is not a git repository of its own%s; for a new one: "
                "git init %s" % (where, " (%s)" % err if err else "", where))
    changed, err = _git(where, "status", "--porcelain", "-z", "--ignored", "--untracked-files=all", "--",
                        ":(literal)%s/%s/ref" % (app, name))
    if changed is None:
        return "git cannot read %s: %s" % (where, err)
    if changed:
        return ("%s/%s/ref in %s has changes that are not committed and would be lost: commit them there "
                "(git add -f) or restore the old state" % (app, name, where))
    return None


def left_overs(root):
    """Directories below `root` that an interrupted promote left."""
    return sorted(glob.glob(os.path.join(glob.escape(root), "*", PROMOTE + "*")) +
                  glob.glob(os.path.join(glob.escape(root), "*", "*", PROMOTE + "*")))


def ignored(ref):
    """The files below `ref` that git ignores: `git add` leaves them out."""
    out, _ = _git(ref, "ls-files", "--others", "--ignored", "--exclude-standard", "-z", "--", ".")
    return sorted(filter(None, (out or "").split("\0")))


def unknown_to_git(repo, root):
    """The files below `root` that the git repository `repo` does not have; none if
    `repo` is no repository (an unpacked archive).  RuntimeError if git cannot tell."""
    ok, err = _is_repository(repo)
    if not ok:
        if os.path.exists(os.path.join(repo, ".git")):
            raise RuntimeError("git cannot read the repository %s: %s" % (repo, err))
        return []
    out, err = _git(root, "ls-files", "--others", "-z", "--", ".")
    if out is None:
        raise RuntimeError("git cannot read %s: %s" % (root, err))
    return sorted(filter(None, out.split("\0")))


def untracked(repo, root):
    """Lint: captures below the golden directory `root` that the git
    repository `repo` does not have, so that no clone gets them."""
    try:
        paths = unknown_to_git(repo, root)
    except RuntimeError as e:
        return [str(e)]
    found = {}
    for path in paths:
        parts = path.split("/", 3)
        if len(parts) == 4 and parts[2] == "ref" and not parts[1].startswith(PROMOTE):
            found.setdefault("/".join(parts[:2]), []).append(path)
    return ["%s: git does not track %d of its captures in %s, such as %s: git add -f" % (g, len(f), root, f[0])
            for g, f in found.items()]


def incomplete(root, gdirs):
    """Lint: goldens (`gdirs`, below `root`) without private captures or pictures,
    private captures without a golden, and no original look that lxa can compare
    the pictures with; nothing if there are no private captures."""
    where = private_root()
    have = {os.path.relpath(os.path.dirname(r), where)
            for r in glob.glob(os.path.join(glob.escape(where), "*", "*", "ref"))}
    if not have and not left_overs(where):
        return []
    want, out = set(), []
    for d in gdirs:
        name = os.path.relpath(d, root)
        with open(os.path.join(d, "golden.json")) as f:
            has_pictures = bool(json.load(f).get("pictures_sha256"))
        if keeps_outside(d) or has_pictures:
            want.add(name)
        if keeps_outside(d) and name not in have:
            out.append("%s: no reference captures in %s, which has those of other goldens" % (name, where))
        elif has_pictures and not pictures(pictures_dir(d)):
            out.append("%s: no reference pictures in %s, which has those of other goldens" % (name, where))
    out += ["%s: captures in %s, but no golden here that keeps any there" % (g, where) for g in sorted(have - want)]
    return out + list(filter(None, [original_look_problem()]))


def copies(repo):
    """Lint: files of the git repository `repo` that are one of the private pictures, wherever they are."""
    out, _ = _git(repo, "ls-files", "-z") if _is_repository(repo)[0] else (None, "")

    def sums(paths):
        for path in paths:
            with open(path, "rb") as f:
                yield hashlib.sha256(f.read()).digest(), path
    ours = [os.path.join(repo, n) for n in (out or "").split("\0") if n.lower().endswith(PICTURE)]
    ours = [p for p in ours if os.path.isfile(p)]       # one may be deleted, but not yet for git
    private = dict(sums(pictures(private_root()))) if ours else {}
    return ["%s: the same picture as %s" % (os.path.relpath(path, repo), private[digest])
            for digest, path in sums(ours) if digest in private]


def strays(root):
    """What must not be in the repository below the golden directory `root`:
    the `ref/` of golden directories that are kept outside, the pictures of the
    others, and stray files."""
    out = []
    for top, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if not d.startswith(PROMOTE))      # see left_overs
        parts = os.path.relpath(top, root).split(os.sep)
        if len(parts) == 3 and parts[2] == "ref":
            dirs[:] = []
            out += [os.path.relpath(p, root) for p in ([top] if keeps_outside(os.path.dirname(top)) else pictures(top))]
            continue
        out += [os.path.relpath(os.path.join(top, f), root) for f in sorted(files)
                if len(parts) != 2 or f not in PUBLIC_FILES]
    return out


if __name__ == "__main__":              # for CMake: what the tests cannot compare here
    if not original_look():
        print("No captures of AmigaOS 3.1 in %s: goldens are compared without their pictures or skipped, probes that "
              "show the look only in part (doc/rdd-snapshot.md, \"Where a golden's bundles are\")" % private_root())
