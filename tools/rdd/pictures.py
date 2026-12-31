"""Pictures of lxa's own look (tests/pictures/README.md, Phase 294).

    python3 -m rdd pictures [--update] [<scenario> ...]
    python3 -m rdd pictures --lint

The pictures of the goldens show the fonts and gadgets of AmigaOS 3.1, so they are
not in the repository and most people cannot compare anything with them.  These here
were made by lxa: `tests/pictures/<scenario>/<snapshot>.png` is what lxa showed the
last time somebody looked at it.  A difference means that lxa draws something else
now, not that it is wrong.

The scenarios are those of all public goldens and the ones in tests/scenarios/pictures,
which add what no golden shows.  The pixels are the pens of the Amiga's screen and the
palette is its own, both are compared, nothing is scaled.
"""

import concurrent.futures
import glob
import json
import os
import struct
import subprocess
import sys
import tempfile
import zlib

from rdd import bundle, captures, golden, pylxa
from rdd.scenario import ROOT, Scenario

PICTURES = os.path.join(ROOT, "tests", "pictures")
MORE_SCENARIOS = os.path.join(ROOT, "tests", "scenarios", "pictures")
# lxa's own look to be: the built-in one is still that of AmigaOS 3.1, which must
# not get into the repository.  Phase 294 makes this one the built-in look.
LOOK = os.path.join(ROOT, "tests", "look", "other.look")
# Free programs that draw artwork of AmigaOS 3.1 themselves, whatever lxa's look is.
HAS_ARTWORK = {"ProTracker4.1": "a copy of 3.1's pointer is in the program"}
CHUNKS = {b"IHDR", b"PLTE", b"IDAT", b"IEND"}
RED = [255, 0, 0]


def is_public(path):
    """Whether a scenario file has pictures that everybody may see: of a free program,
    with no font of the Workbench 3.1 (`fonts`) or other artwork of 3.1 in them."""
    scn = Scenario(path)
    artwork = scn.fonts or (scn.manifest_name or scn.sample) in HAS_ARTWORK
    return captures.runs_public(path) and not artwork and any(
        kind == "menus" or kind == "snapshot" and args.get("screen", True) for kind, args in scn.steps)


def scenarios():
    """{name: scenario file} of all that have pictures"""
    paths = [os.path.join(d, "scenario.yaml") for d in golden.all_goldens()]
    paths += sorted(glob.glob(os.path.join(MORE_SCENARIOS, "*.yaml")))
    return {Scenario(p).name: p for p in paths if is_public(p)}


class Unreadable(Exception):
    """A picture that is damaged; says which file."""


def _chunks(path):
    with open(path, "rb") as f:
        data = f.read()
    pos = 8
    while pos < len(data):
        size = int.from_bytes(data[pos:pos + 4], "big")
        yield data[pos + 4:pos + 8], data[pos + 8:pos + 8 + size]
        pos += 12 + size


def read(path):
    """(width, height, palette, pens) of a picture that bundle.write_palette_png() wrote"""
    try:
        colors = dict(_chunks(path))[b"PLTE"]
        w, h, pens = bundle.read_palette_png(path)
    except (OSError, KeyError, struct.error, zlib.error) as e:
        raise Unreadable("%s cannot be read" % path) from e
    if not w * h or len(pens) != w * h:
        raise Unreadable("%s cannot be read" % path)
    return w, h, [list(colors[i:i + 3]) for i in range(0, len(colors), 3)], pens


def differences(new, old):
    """What differs between two pictures of read(), in words, and at which pixels."""
    if new[:2] != old[:2]:
        return ["is %dx%d, was %dx%d" % (*new[:2], *old[:2])], []
    found = []
    if len(new[2]) != len(old[2]):
        found.append("has %d colors, had %d" % (len(new[2]), len(old[2])))
    changed = {pen for pen, (a, b) in enumerate(zip(new[2], old[2])) if a != b}
    found += ["pen %d is %r, was %r" % (pen, new[2][pen], old[2][pen]) for pen in sorted(changed)]
    at = [i for i, (a, b) in enumerate(zip(new[3], old[3])) if a != b or a in changed]
    if at:
        x, y = [i % new[0] for i in at], [i // new[0] for i in at]
        found.append("%d pixels differ, in %d,%d to %d,%d" % (len(at), min(x), min(y), max(x), max(y)))
    return found, at


def _write_difference(path, picture, at):
    """The picture in dark gray, and red where it differs."""
    w, h, palette, pens = picture
    gray = [sum(palette[p]) // 6 if p < len(palette) else 0 for p in range(256)]
    out = bytearray(gray[p] for p in pens)
    for i in at:
        out[i] = 255
    bundle.write_palette_png(path, w, h, [[g, g, g] for g in range(128)] + [RED] * 128, bytes(out))


def _snapshots(path, out, build):
    """Runs the scenario in lxa's own look -> ({snapshot: its picture}, error)"""
    env = dict(os.environ, LXA_TEST_LOOK=LOOK,
               PYTHONPATH=os.path.join(ROOT, "tools") + os.pathsep + os.environ.get("PYTHONPATH", ""))
    cmd = [sys.executable, "-m", "rdd.backend_lxa", path, out, "--look", "own"] + (["--build", build] if build else [])
    proc = subprocess.run(cmd, env=env, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          universal_newlines=True, errors="replace")
    try:
        with open(os.path.join(out, "result.json")) as f:
            result = json.load(f)
    except (OSError, ValueError):
        return {}, "lxa left no result: %s" % proc.stdout[-2000:]
    if not result.get("ok"):
        return {}, "lxa's run failed: %s" % ([s for s in result.get("steps", []) if not s.get("ok")] or result.get("error"))
    if result.get("look") != LOOK:
        return {}, "lxa ran with the look %s, not with %s" % (result.get("look"), LOOK)
    found = glob.glob(os.path.join(glob.escape(out), "*", "screen.png"))
    return {os.path.basename(os.path.dirname(p)): p for p in found}, None


def _names(directory):
    return {n[:-4] for n in os.listdir(directory) if n.endswith(".png")} if os.path.isdir(directory) else set()


def _is_as(place, picture):
    """Whether the picture is at `place` already: another zlib may pack it into other bytes."""
    try:
        return os.path.exists(place) and read(place) == picture
    except Unreadable:
        return False


def _update(name, found):
    lines, directory = [], os.path.join(PICTURES, name)
    os.makedirs(directory, exist_ok=True)
    for snap, path in sorted(found.items()):
        place, picture = os.path.join(directory, snap + ".png"), read(path)
        if not _is_as(place, picture):
            bundle.write_palette_png(place, *picture)
            lines.append("wrote %s" % place)
    for snap in sorted(_names(directory) - set(found)):
        os.unlink(os.path.join(directory, snap + ".png"))
        lines.append("removed %s" % os.path.join(directory, snap + ".png"))
    return lines


def _compare(name, found, failed):
    lines, directory = [], os.path.join(PICTURES, name)
    for snap in sorted(_names(failed)):         # of an earlier run
        os.unlink(os.path.join(failed, snap + ".png"))
    for snap in sorted(_names(directory) - set(found)):
        lines.append("FAIL %s/%s: the run has no such snapshot" % (name, snap))
    for snap, path in sorted(found.items()):
        place = os.path.join(directory, snap + ".png")
        try:
            new = read(path)
            if not os.path.exists(place):
                what, at = ["there is no picture of it (rdd pictures --update %s)" % name], []
            else:
                what, at = differences(new, read(place))
        except Unreadable as e:
            lines.append("FAIL %s/%s: %s" % (name, snap, e))
            continue
        if not what:
            continue
        kept = [os.path.join(failed, snap + ".png")]
        os.makedirs(failed, exist_ok=True)
        bundle.write_palette_png(kept[0], *new)
        if at:
            kept.append(os.path.join(failed, snap + "-diff.png"))
            _write_difference(kept[1], new, at)
        lines.append("FAIL %s/%s: %s" % (name, snap, "; ".join(what)))
        lines.append("  the picture: %s\n  now: %s" % (place, "\n  difference: ".join(kept)))
    return lines


def _one(name, path, update, build):
    """-> (exit code, lines to print)"""
    lacks = golden.not_installed(Scenario(path))
    if lacks:
        return 77, ["SKIP %s: %s" % (name, lacks)]
    with tempfile.TemporaryDirectory(prefix="rdd-pictures-") as out:
        found, error = _snapshots(path, out, build)
        if error:
            return 1, ["FAIL %s: %s" % (name, error)]
        if update:
            try:
                return 0, _update(name, found) or ["%s: as before" % name]
            except Unreadable as e:
                return 1, ["FAIL %s: %s" % (name, e)]
        lines = _compare(name, found, os.path.join(build or os.path.join(ROOT, "build"), "pictures-failed", name))
        return (1, lines) if lines else (0, ["PASS %s" % name])


def run(names, update=False, build=None, jobs=8):
    """Compares the pictures of the scenarios (all without `names`), or makes them."""
    known = scenarios()
    unknown = [n for n in names if n not in known]
    if unknown:
        print("\n".join("%s: is not a scenario with pictures" % n for n in unknown))
        return 1
    try:
        pylxa.check_look(LOOK, whole=True)          # what it leaves out would be the built-in look's
    except pylxa.LookError as e:
        print("FAIL %s" % e)
        return 1
    codes = []
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        for code, lines in pool.map(lambda n: _one(n, known[n], update, build), names or sorted(known)):
            codes.append(code)
            print("\n".join(lines), flush=True)
    return 1 if 1 in codes else 77 if codes and set(codes) == {77} else 0


def lint():
    """What is wrong with the files in tests/pictures, without a run."""
    known, here = set(scenarios()), {n for n in os.listdir(PICTURES) if os.path.isdir(os.path.join(PICTURES, n))}
    problems = ["%s: no public scenario has this name" % n for n in sorted(here - known)]
    problems += ["%s: has no pictures (rdd pictures --update %s)" % (n, n) for n in sorted(known - here)]
    for name in sorted(here):
        for snap in sorted(_names(os.path.join(PICTURES, name))):
            path = os.path.join(PICTURES, name, snap + ".png")
            try:
                read(path)
            except Unreadable as e:
                problems.append("%s/%s: %s" % (name, snap, e))
                continue
            more = {tag for tag, _ in _chunks(path)} - CHUNKS
            problems += ["%s/%s.png: has a %s chunk, only the picture belongs into it" % (name, snap, tag.decode("latin-1"))
                         for tag in sorted(more)]
    return problems + ["git does not track %s" % f for f in captures.unknown_to_git(ROOT, PICTURES)]


def main(a):
    if a.lint:
        problems = lint()
        print("\n".join(problems + ["%d scenarios with pictures, %d problems" % (len(scenarios()), len(problems))]))
        return 1 if problems else 0
    return run(a.names, a.update, a.build, a.jobs)
