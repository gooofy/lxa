"""Reference goldens (Phase 215).

    python3 -m rdd promote <scenario.yaml> [--run DIR] --phase N
    python3 -m rdd golden <tests/golden/<app>/<scenario>> [--build DIR]
    python3 -m rdd golden --lint

A golden is a **reference** bundle with the scenario that made it:

    tests/golden/<app>/<scenario>/
        scenario.yaml        copy of the scenario (the golden replays this one)
        golden.json          ratchet: known divergences + pixel budget
        ref/<snapshot>/      reference bundle(s) (doc/rdd-snapshot.md)

All pictures of the reference and the whole `ref/` of programs that are not
freely licensed are kept outside of the repository (rdd/captures.py finds them).
Without that `ref/` the golden is skipped.  Without its pictures, or without the
original look, lxa runs with its own look, and all but the pictures is compared.
golden.json has checksums of both; other captures or pictures are a failure.

`golden` replays the scenario on lxa and compares every snapshot with the
reference bundle.  It passes when lxa is at least as close to the reference
as when the golden was promoted:

  * every tree difference must be listed in `known_tree_diffs` with the same
    lxa value (each one carries the roadmap phase that owns the fix - AGENTS
    "Every Remaining Gap Is Visible");
  * the pen-index pixel difference must stay within `pixel_budget` (owned by
    `pixel_phase`);
  * the screen's pens must have the reference's colours (which ones count:
    compare.counted_palette()); every difference must be listed in
    `known_palette_diffs` with the same pen, lxa colour and its phase;
  * stdout must equal the reference unless `stdout_known_diff` names a phase;
  * every difference of a saved file (`files` of a snapshot step) must be
    listed in `known_file_diffs` with the same path, kind and lxa value.

A known difference that disappears, or a pixel count below the budget, is
reported as `tighten` (re-run `promote` to ratchet the golden).  Goldens are
never edited to match lxa (RDD principle 4): only the lxa side of the ratchet
is recorded.

A golden may be quarantined only by a phase whose objective is equivalence:
`"disabled": {"phase": N, "reason": "..."}` (CTest marks it DISABLED; the
lint checks that the phase exists in roadmap.md).

Exit codes of `golden`: 0 pass, 1 regression, 77 skipped (app, a file of it
that the scenario needs, or the private captures not installed).
"""

import datetime
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

from rdd import appfiles, captures, rundir
from rdd.compare import compare_bundles, counted_palette
from rdd.scenario import APPS_DIR, ROOT, Scenario

# Scenarios that may have `by_colour` snapshots, and so pens that do not count
# (compare.counted_palette()).  A new one needs runs on the reference that show why.
BY_COLOUR = {"workflow-protracker41"}

GOLDEN_ROOT = os.path.join(ROOT, "tests", "golden")
BUNDLE_FILES = None   # copy the whole bundle directory


class PromoteRefused(RuntimeError):
    """promote would lose captures or has no place for them."""


def app_name(scn):
    return scn.manifest_name or os.path.basename(scn.sample)


def golden_dir(scn, root=GOLDEN_ROOT):
    return os.path.join(root, app_name(scn), scn.name)


def _key(d):
    return (d["kind"], d["where"], d["field"], json.dumps(d["lxa"], sort_keys=True))


def _file_key(d):
    return (d["path"], d["kind"], json.dumps(d["lxa"], sort_keys=True))


def _colour_key(d):
    return (d["pen"], json.dumps(d["lxa"]))


def _colour_name(d):
    return "number of colours" if d["pen"] is None else "colour of pen %d" % d["pen"]


def racing_pens(scn):
    """Do the program's pens depend on time? (compare.counted_palette())"""
    return any(kind == "snapshot" and args.get("by_colour") for kind, args in scn.steps)


def _version():
    with open(os.path.join(ROOT, "src", "include", "lxa_version.h")) as f:
        m = re.search(r'LXA_VERSION_STRING\s+"([^"]+)"', f.read())
    return m.group(1) if m else "?"


# -- promote ----------------------------------------------------------------------

def promote(scenario_path, run_dir, phase, root=GOLDEN_ROOT, reason=None):
    """Copy the reference bundles of a twin run into a golden and record the
    current lxa divergence as the ratchet.  Returns the golden directory; the
    bundles are in captures.ref_dir() of it, their pictures in pictures_dir()."""
    scn = Scenario(scenario_path)
    sdir = os.path.join(run_dir, scn.name)
    with open(os.path.join(sdir, "ref", "result.json")) as f:
        ref_res = json.load(f)
    if not ref_res.get("ok"):
        raise RuntimeError("reference run of %s failed; not promoting" % scn.name)
    gdir = golden_dir(scn, root)
    old = {}
    if os.path.exists(os.path.join(gdir, "golden.json")):
        with open(os.path.join(gdir, "golden.json")) as f:
            old = json.load(f)
    ref = os.path.join(captures.private_root(), app_name(scn), scn.name, "ref")
    left = (glob.glob(glob.escape(os.path.join(os.path.dirname(gdir), captures.PROMOTE + scn.name)) + "-*") +
            glob.glob(glob.escape(os.path.join(os.path.dirname(ref), captures.PROMOTE)) + "*"))
    if left:
        raise PromoteRefused(_left_over(left[0]))
    # build the new golden beside the old one: a failure leaves that untouched
    new = os.path.join(os.path.dirname(gdir), "%s%s-%d" % (captures.PROMOTE, scn.name, os.getpid()))
    new_ref = None
    try:
        os.makedirs(new)
        shutil.copyfile(scn.path, os.path.join(new, "scenario.yaml"))
        swaps = [(new, gdir)]
        outside = captures.keeps_outside(new)
        pictures = any(os.path.exists(os.path.join(sdir, "ref", snap, "screen.png")) for snap in ref_res.get("snapshots", []))
        if outside or pictures:
            problem = captures.promote_problem(app_name(scn), scn.name)
            if problem:
                raise PromoteRefused(problem)
            new_ref = os.path.join(os.path.dirname(ref), "%s%d" % (captures.PROMOTE, os.getpid()))
            swaps.insert(0, (new_ref, ref))
        _build_golden(scn, sdir, ref_res, old, new, new_ref if outside else os.path.join(new, "ref"), new_ref, phase, reason)
        _put_in_place(swaps)
    finally:
        for left in filter(None, (new, new_ref)):
            shutil.rmtree(left, ignore_errors=True)
    return gdir


def _left_over(path):
    return ("%s is left over from an interrupted promote and may be the only copy of the old captures: "
            "look what is missing beside it, move that back, then delete it" % path)


def _put_in_place(swaps):
    """Rename every (new, place) pair; if one fails or the user interrupts, all
    places are as before."""
    try:
        for new, place in swaps:
            if os.path.exists(place):
                os.rename(place, new + "-old")
            os.rename(new, place)
    except BaseException:       # Ctrl-C, too: what is on the disk says how far it got
        for new, place in swaps:
            if not os.path.exists(new):
                os.rename(place, new)
            if os.path.exists(new + "-old"):
                os.rename(new + "-old", place)
        raise
    for new, _ in swaps:
        shutil.rmtree(new + "-old", ignore_errors=True)


def _lxa_error(sdir):
    """Why lxa's part of a twin run did not even start, or None."""
    try:
        with open(os.path.join(sdir, "lxa", "result.json")) as f:
            return json.load(f).get("error")
    except (OSError, ValueError):
        return None


def _build_golden(scn, sdir, ref_res, old, gdir, ref, pictures, phase, reason):
    """Write golden.json of a twin run into `gdir`, its bundles into `ref` and
    their pictures into `pictures` (None: there are none)."""
    os.makedirs(ref)
    snaps = {}
    for snap in ref_res.get("snapshots", []):
        rdir = os.path.join(sdir, "ref", snap)
        with open(os.path.join(rdir, "meta.json")) as f:
            stray = appfiles.content_problems(rdir, json.load(f).get("app_files", []))
        if stray:
            raise RuntimeError("reference bundle %s: %s" % (rdir, ", ".join(stray)))
        shutil.copytree(rdir, os.path.join(ref, snap))
        shot = os.path.join(ref, snap, "screen.png")
        if pictures and pictures != ref and os.path.exists(shot):
            os.makedirs(os.path.join(pictures, snap))
            shutil.move(shot, os.path.join(pictures, snap))
        lpath = os.path.join(sdir, "lxa", snap)
        entry = {"known_tree_diffs": [], "known_palette_diffs": [], "pixel_budget": 0, "pixel_phase": None, "stdout_known_diff": None,
                 "known_file_diffs": []}
        if os.path.exists(os.path.join(lpath, "meta.json")):
            with open(os.path.join(lpath, "meta.json")) as f:
                if json.load(f).get("look") != "original" and os.path.exists(os.path.join(rdir, "screen.png")):
                    raise PromoteRefused("%s was not taken with the original look, so its pixels say nothing: %s"
                                         % (lpath, captures.no_original_look() or "repeat the run on lxa"))
            res, mask = compare_bundles(lpath, rdir)
            old_entry = old.get("snapshots", {}).get(snap, {})
            if old_entry.get("ignore_regions"):
                entry["ignore_regions"] = old_entry["ignore_regions"]
                apply_ignore_regions(entry, res, mask)
            prev = {_key(d): d.get("phase") for d in
                    old.get("snapshots", {}).get(snap, {}).get("known_tree_diffs", [])}
            entry["known_tree_diffs"] = [dict(d, phase=prev.get(_key(d)) or phase) for d in res["tree"]]
            prev = {_colour_key(d): d.get("phase") for d in old_entry.get("known_palette_diffs", [])}
            entry["known_palette_diffs"] = [{"pen": d["pen"], "lxa": d["lxa"], "ref": d["ref"],
                                             "phase": prev.get(_colour_key(d)) or phase}
                                            for d in counted_palette(res, racing_pens(scn))]
            entry["pixel_budget"] = res.get("pixels", {}).get("diff_pixels") or 0
            if res.get("pixels", {}).get("size_mismatch"):
                entry["known_lxa_size"] = res["pixels"]["lxa_size"]
            entry["pixel_phase"] = (old.get("snapshots", {}).get(snap, {}).get("pixel_phase") or phase
                                    if entry["pixel_budget"] else None)
            if not res["stdout_equal"]:
                entry["stdout_known_diff"] = phase
            prev = {_file_key(d): d.get("phase") for d in old_entry.get("known_file_diffs", [])}
            entry["known_file_diffs"] = [{"path": d["path"], "kind": d["kind"], "lxa": d["lxa"],
                                          "phase": prev.get(_file_key(d)) or phase} for d in res["files"]]
        else:
            raise PromoteRefused("no lxa bundle %s: %s" % (lpath, _lxa_error(sdir) or "run the twin runner with --backend both"))
        snaps[snap] = entry
    doc = {"scenario": scn.name, "app": app_name(scn), "requires_apps": bool(scn.manifest),
           "promoted": datetime.date.today().isoformat(), "lxa_version": _version(),
           "reference": "AmigaOS 3.1 (KS 40.70), profile %s" % scn.profile,
           "ref_sha256": captures.checksum(ref), "snapshots": snaps, "disabled": old.get("disabled")}
    if pictures and captures.pictures(pictures):
        doc["pictures_sha256"] = captures.checksum(pictures, of_pictures=True)
    if reason:
        doc["note"] = reason
    with open(os.path.join(gdir, "golden.json"), "w") as f:
        json.dump(doc, f, indent=1, sort_keys=True)
        f.write("\n")


# -- check ------------------------------------------------------------------------

def apply_ignore_regions(entry, res, mask):
    """golden.json "ignore_regions": [{x, y, w, h, phase, why}] - pixels in
    these rectangles are not counted (environment-dependent content such as
    host directory listings; each region is owned by a phase)."""
    regs = entry.get("ignore_regions") or []
    px = res.get("pixels")
    if not regs or not px or mask is None:
        return res
    w = px["width"]
    count = 0
    for i, v in enumerate(mask):
        if v:
            x, y = i % w, i // w
            if not any(r["x"] <= x < r["x"] + r["w"] and r["y"] <= y < r["y"] + r["h"] for r in regs):
                count += 1
    px["diff_pixels"] = count
    return res


def evaluate(golden, snap, res, racing_pens=False):
    """Apply one snapshot's ratchet to a compare result -> (failures, tighten)."""
    entry = golden["snapshots"][snap]
    known = {_key(d): d for d in entry.get("known_tree_diffs", [])}
    fails, tighten = [], []
    seen = set()
    for d in res["tree"]:
        k = _key(d)
        if k in known:
            seen.add(k)
        else:
            fails.append("%s: new tree diff %s.%s lxa=%r ref=%r" % (snap, d["where"], d["field"], d["lxa"], d["ref"]))
    for k, d in known.items():
        if k not in seen:
            tighten.append("%s: known diff gone: %s.%s (phase %s)" % (snap, d["where"], d["field"], d.get("phase")))
    px = res.get("pixels")
    budget = entry.get("pixel_budget", 0)
    if px is not None:
        if px.get("size_mismatch") and px["lxa_size"] != entry.get("known_lxa_size"):
            fails.append("%s: screen size %s vs reference %s" % (snap, px["lxa_size"], px["ref_size"]))
        elif not px.get("size_mismatch") and entry.get("known_lxa_size"):
            tighten.append("%s: snapshot size now equals the reference" % snap)
        if px["diff_pixels"] > budget:
            fails.append("%s: %d pixels differ, budget %d" % (snap, px["diff_pixels"], budget))
        elif px["diff_pixels"] < budget:
            tighten.append("%s: %d pixels differ, budget %d" % (snap, px["diff_pixels"], budget))
    known = {_colour_key(d): d for d in entry.get("known_palette_diffs", [])}
    seen = set()
    for d in counted_palette(res, racing_pens):
        k = _colour_key(d)
        if k in known:
            seen.add(k)
        else:
            fails.append("%s: new %s lxa=%r ref=%r" % (snap, _colour_name(d), d["lxa"], d["ref"]))
    for k, d in known.items():
        if k not in seen:
            tighten.append("%s: known colour difference gone: %s (phase %s)"
                           % (snap, "number" if d["pen"] is None else "pen %d" % d["pen"], d.get("phase")))
    if not res["stdout_equal"] and not entry.get("stdout_known_diff"):
        fails.append("%s: stdout differs from the reference" % snap)
    known = {_file_key(d): d for d in entry.get("known_file_diffs", [])}
    seen = set()
    for d in res.get("files", []):
        k = _file_key(d)
        if k in known:
            seen.add(k)
        else:
            fails.append("%s: new file diff %s %s lxa=%r ref=%r" % (snap, d["path"], d["kind"], d["lxa"], d["ref"]))
    for k, d in known.items():
        if k not in seen:
            tighten.append("%s: known file diff gone: %s %s (phase %s)" % (snap, d["path"], d["kind"], d.get("phase")))
    return fails, tighten


def not_installed(scn):
    """What this machine lacks to run the scenario on lxa, or None."""
    if scn.manifest and not os.path.isdir(scn.app_host_dir()):
        return "%s not installed (LXA_APPS=%s)" % (scn.manifest["dir"], APPS_DIR)
    if scn.missing_needs():
        return "%s is installed without %s" % (scn.manifest["dir"], ", ".join(scn.missing_needs()))
    for what, path in (("fonts", scn.lxa_fonts_dir()), ("keymaps", scn.keymaps_dir()), ("system", scn.wb31_dir())):
        if path and not os.path.isdir(path):
            return "reference %s %s not built" % (what, path)
    return None


def check(gdir, build=None, keep=None):
    with open(os.path.join(gdir, "golden.json")) as f:
        golden = json.load(f)
    scn = Scenario(os.path.join(gdir, "scenario.yaml"))
    problem = captures.mismatch(gdir, golden)
    if problem:
        print("FAIL %s/%s: %s" % (golden["app"], golden["scenario"], problem))
        return 1
    lacks = not_installed(scn) or captures.missing(gdir)
    if lacks:
        print("SKIP %s: %s" % (scn.name, lacks))
        return 77
    out = os.path.abspath(keep) if keep else tempfile.mkdtemp(prefix="rdd-golden-")
    if keep:        # results of an earlier run in there must not count
        try:
            rundir.check_marked(out)
            rundir.create(out)
            for name in ["result.json", *golden["snapshots"]]:
                rundir.remove(out, name)
        except rundir.UnsafeOutput as e:
            print("FAIL %s: --keep: %s" % (scn.name, e))
            return 1
    try:
        return check_run(gdir, golden, scn, out, build)
    finally:
        if not keep:
            shutil.rmtree(out, ignore_errors=True)


def check_run(gdir, golden, scn, out, build):
    """Runs the scenario on lxa into `out` and compares it with the golden.
    That is with the original look, if its pictures can be compared here."""
    without = captures.without_pictures(gdir, golden)
    look = "original" if golden.get("pictures_sha256") and not without else "own"
    env = dict(os.environ, PYTHONPATH=os.path.join(ROOT, "tools") + os.pathsep + os.environ.get("PYTHONPATH", ""))
    cmd = [sys.executable, "-m", "rdd.backend_lxa", scn.path, out, "--look", look]
    if build:
        cmd += ["--build", build]
    # the emulator log carries the program's Latin-1 output
    proc = subprocess.run(cmd, env=env, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          universal_newlines=True, errors="replace")
    try:
        with open(os.path.join(out, "result.json")) as f:
            result = json.load(f)
    except (OSError, ValueError):
        print(proc.stdout[-4000:])
        print("FAIL %s: lxa run produced no result" % scn.name)
        return 1
    fails, tighten = [], []
    if not result.get("ok"):
        bad = [s for s in result["steps"] if not s.get("ok")]
        fails.append("lxa run failed: %s" % (bad[0] if bad else result.get("error")))
    for snap in golden["snapshots"]:
        lpath = os.path.join(out, snap)
        if not os.path.exists(os.path.join(lpath, "meta.json")):
            fails.append("%s: no lxa snapshot" % snap)
            continue
        try:
            res, mask = compare_bundles(lpath, os.path.join(captures.ref_dir(gdir), snap),
                                        False if without else os.path.join(captures.pictures_dir(gdir), snap))
        except appfiles.CompareError as e:
            fails.append("%s: %s" % (snap, e))
            continue
        apply_ignore_regions(golden["snapshots"][snap], res, mask)
        if without and scn.look_lines and not res["stdout_equal"]:
            res["stdout_equal"] = len({captures.hide_look(text or "", scn.look_lines)[0]
                                        for text in res["stdout"].values()}) == 1
        f, t = evaluate(golden, snap, res, racing_pens(scn))
        fails += f
        tighten += t
    for t in tighten:
        print("tighten %s/%s: %s" % (golden["app"], golden["scenario"], t))
    for f in fails:
        print("FAIL %s/%s: %s" % (golden["app"], golden["scenario"], f))
    if fails:
        return 1
    left_out = ["its pictures"]
    if racing_pens(scn):
        left_out.append("all colors")           # counted_palette(): only those that the pictures show would count
    if scn.look_lines:
        left_out.append("the output that shows the look")
    print("PASS %s/%s%s" % (golden["app"], golden["scenario"],
                            " without %s: %s" % (" and ".join(left_out), without) if without else ""))
    return 0


# -- lint -------------------------------------------------------------------------

def all_goldens(root=GOLDEN_ROOT):
    out = []
    if os.path.isdir(root):
        for app in sorted(os.listdir(root)):
            for scn in sorted(os.listdir(os.path.join(root, app))):
                d = os.path.join(root, app, scn)
                if not scn.startswith(".") and os.path.exists(os.path.join(d, "golden.json")):
                    out.append(d)
    return out


def no_pictures(gdir):
    """captures.without_pictures() of a golden that is not read yet"""
    with open(os.path.join(gdir, "golden.json")) as f:
        return captures.without_pictures(gdir, json.load(f))


def _by_colour_problems(paths):
    problems = []
    for path in paths:
        try:
            with open(path) as f:
                if "by_colour" not in f.read():
                    continue
        except FileNotFoundError:
            continue
        scn = Scenario(path)
        if racing_pens(scn) and scn.name not in BY_COLOUR:
            problems.append("%s: `by_colour` takes the pens of %s out of the comparison; show why on the "
                            "reference, then add it to BY_COLOUR in tools/rdd/golden.py"
                            % (os.path.relpath(path, ROOT), scn.name))
    return problems


def _wall_clock_problems(paths):
    """Scenarios on the host's clock whose results would be compared: all but
    those for the pictures of the app gallery."""
    gallery = os.path.join(ROOT, "tests", "scenarios", "gallery")
    return ["%s: wall_clock is only for the pictures of the app gallery, because no two runs are the same"
            % os.path.relpath(p, ROOT) for p in paths
            if os.path.isfile(p) and os.path.dirname(p) != gallery and Scenario(p).wall_clock]


def lint(root=GOLDEN_ROOT, roadmap=os.path.join(ROOT, "roadmap.md")):
    """Every golden is well-formed, every phase it names is scheduled, no
    captures that are kept outside of the repository are in it, and those that
    are here are complete and known to git."""
    with open(roadmap) as f:
        phases = set(re.findall(r"^### Phase (\d+)", f.read(), re.M))
    problems = ["%s: must not be in the repository: pictures of AmigaOS and captures of programs that are not freely "
                "licensed belong to %s, the others into ref/" % (f, captures.private_root()) for f in captures.strays(root)]
    problems += captures.copies(os.path.dirname(os.path.dirname(root)))
    problems += [_left_over(p) for p in captures.left_overs(root)]
    problems += captures.untracked(os.path.dirname(os.path.dirname(root)), root)
    private = captures.private_root()
    if captures.private_root_problem():
        problems.append(captures.private_root_problem())
    elif os.path.isdir(private):
        problems += [_left_over(p) for p in captures.left_overs(private)]
        problems += captures.untracked(private, private)
        problems += captures.incomplete(root, all_goldens(root))
    for d in all_goldens(root):
        with open(os.path.join(d, "golden.json")) as f:
            g = json.load(f)
        rel = os.path.relpath(d, root)
        ref = captures.ref_dir(d)
        if captures.mismatch(d, g):
            problems.append("%s: %s" % (rel, captures.mismatch(d, g)))
        for snap, e in g["snapshots"].items():
            if os.path.isdir(ref) and not os.path.exists(os.path.join(ref, snap, "meta.json")):
                problems.append("%s: missing reference bundle %s" % (rel, snap))
            for reg in e.get("ignore_regions", []):
                if str(reg.get("phase")) not in phases or not reg.get("why"):
                    problems.append("%s: ignore region %r needs a scheduled phase and a why" % (rel, reg))
            for k in e.get("known_tree_diffs", []):
                if str(k.get("phase")) not in phases:
                    problems.append("%s: known diff %s.%s owned by unscheduled phase %s"
                                    % (rel, k["where"], k["field"], k.get("phase")))
            for k in e.get("known_palette_diffs", []):
                if str(k.get("phase")) not in phases:
                    problems.append("%s: %s owned by unscheduled phase %s" % (rel, _colour_name(k), k.get("phase")))
            if e.get("pixel_budget") and str(e.get("pixel_phase")) not in phases:
                problems.append("%s: pixel budget of %s owned by unscheduled phase %s"
                                % (rel, snap, e.get("pixel_phase")))
            if e.get("stdout_known_diff") and str(e["stdout_known_diff"]) not in phases:
                problems.append("%s: stdout diff owned by unscheduled phase %s" % (rel, e["stdout_known_diff"]))
            for k in e.get("known_file_diffs", []):
                if str(k.get("phase")) not in phases:
                    problems.append("%s: file diff %s owned by unscheduled phase %s" % (rel, k["path"], k.get("phase")))
        dis = g.get("disabled")
        if dis and str(dis.get("phase")) not in phases:
            problems.append("%s: disabled by unscheduled phase %s" % (rel, dis.get("phase")))
    scenarios = [os.path.join(d, "scenario.yaml") for d in all_goldens(root)]
    if root == GOLDEN_ROOT:
        scenarios += glob.glob(os.path.join(ROOT, "tests", "scenarios", "**", "*.yaml"), recursive=True)
    problems += _by_colour_problems(scenarios) + _wall_clock_problems(scenarios)
    if root == GOLDEN_ROOT:
        from rdd import cluster
        problems += cluster.lint_owners(roadmap=roadmap)
    return problems
