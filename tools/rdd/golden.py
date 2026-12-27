"""Reference goldens (Phase 215).

    python3 -m rdd promote <scenario.yaml> [--run DIR] --phase N
    python3 -m rdd golden <tests/golden/<app>/<scenario>> [--build DIR]
    python3 -m rdd golden --lint

A golden is a **reference** bundle with the scenario that made it:

    tests/golden/<app>/<scenario>/
        scenario.yaml        copy of the scenario (the golden replays this one)
        golden.json          ratchet: known divergences + pixel budget
        ref/<snapshot>/      reference bundle(s) (doc/rdd-snapshot.md)

The `ref/` of programs that are not freely licensed is kept outside of the
repository (rdd/captures.py finds it); without it the golden is skipped.
golden.json has the checksum of its `ref/`, other captures are a failure.

`golden` replays the scenario on lxa and compares every snapshot with the
reference bundle.  It passes when lxa is at least as close to the reference
as when the golden was promoted:

  * every tree difference must be listed in `known_tree_diffs` with the same
    lxa value (each one carries the roadmap phase that owns the fix - AGENTS
    "Every Remaining Gap Is Visible");
  * the pen-index pixel difference must stay within `pixel_budget` (owned by
    `pixel_phase`);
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
from rdd.compare import compare_bundles
from rdd.scenario import APPS_DIR, ROOT, Scenario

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


def _version():
    with open(os.path.join(ROOT, "src", "include", "lxa_version.h")) as f:
        m = re.search(r'LXA_VERSION_STRING\s+"([^"]+)"', f.read())
    return m.group(1) if m else "?"


# -- promote ----------------------------------------------------------------------

def promote(scenario_path, run_dir, phase, root=GOLDEN_ROOT, reason=None):
    """Copy the reference bundles of a twin run into a golden and record the
    current lxa divergence as the ratchet.  Returns the golden directory; the
    bundles are in captures.ref_dir() of it."""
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
        if captures.keeps_outside(new):
            problem = captures.promote_problem(app_name(scn), scn.name)
            if problem:
                raise PromoteRefused(problem)
            new_ref = os.path.join(os.path.dirname(ref), "%s%d" % (captures.PROMOTE, os.getpid()))
            swaps.insert(0, (new_ref, ref))
        _build_golden(scn, sdir, ref_res, old, new, new_ref or os.path.join(new, "ref"), phase, reason)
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


def _build_golden(scn, sdir, ref_res, old, gdir, ref, phase, reason):
    """Write golden.json of a twin run into `gdir` and its bundles into `ref`."""
    os.makedirs(ref)
    snaps = {}
    for snap in ref_res.get("snapshots", []):
        rdir = os.path.join(sdir, "ref", snap)
        with open(os.path.join(rdir, "meta.json")) as f:
            stray = appfiles.content_problems(rdir, json.load(f).get("app_files", []))
        if stray:
            raise RuntimeError("reference bundle %s: %s" % (rdir, ", ".join(stray)))
        shutil.copytree(rdir, os.path.join(ref, snap))
        lpath = os.path.join(sdir, "lxa", snap)
        entry = {"known_tree_diffs": [], "pixel_budget": 0, "pixel_phase": None, "stdout_known_diff": None,
                 "known_file_diffs": []}
        if os.path.exists(os.path.join(lpath, "meta.json")):
            res, mask = compare_bundles(lpath, os.path.join(ref, snap))
            old_entry = old.get("snapshots", {}).get(snap, {})
            if old_entry.get("ignore_regions"):
                entry["ignore_regions"] = old_entry["ignore_regions"]
                apply_ignore_regions(entry, res, mask)
            prev = {_key(d): d.get("phase") for d in
                    old.get("snapshots", {}).get(snap, {}).get("known_tree_diffs", [])}
            entry["known_tree_diffs"] = [dict(d, phase=prev.get(_key(d)) or phase) for d in res["tree"]]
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
            raise RuntimeError("no lxa bundle %s (run the twin runner with --backend both)" % lpath)
        snaps[snap] = entry
    doc = {"scenario": scn.name, "app": app_name(scn), "requires_apps": bool(scn.manifest),
           "promoted": datetime.date.today().isoformat(), "lxa_version": _version(),
           "reference": "AmigaOS 3.1 (KS 40.70), profile %s" % scn.profile,
           "ref_sha256": captures.checksum(ref), "snapshots": snaps, "disabled": old.get("disabled")}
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


def evaluate(golden, snap, res):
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


def check(gdir, build=None, keep=None):
    with open(os.path.join(gdir, "golden.json")) as f:
        golden = json.load(f)
    scn = Scenario(os.path.join(gdir, "scenario.yaml"))
    problem = captures.mismatch(gdir, golden)
    if problem:
        print("FAIL %s/%s: %s" % (golden["app"], golden["scenario"], problem))
        return 1
    if scn.manifest and not os.path.isdir(scn.app_host_dir()):
        print("SKIP %s: %s not installed (LXA_APPS=%s)" % (scn.name, scn.manifest["dir"], APPS_DIR))
        return 77
    if scn.missing_needs():
        print("SKIP %s: %s is installed without %s" % (scn.name, scn.manifest["dir"], ", ".join(scn.missing_needs())))
        return 77
    if scn.lxa_fonts_dir() and not os.path.isdir(scn.lxa_fonts_dir()):
        print("SKIP %s: reference fonts %s not built" % (scn.name, scn.lxa_fonts_dir()))
        return 77
    if scn.keymaps_dir() and not os.path.isdir(scn.keymaps_dir()):
        print("SKIP %s: reference keymaps %s not built" % (scn.name, scn.keymaps_dir()))
        return 77
    if scn.wb31_dir() and not os.path.isdir(scn.wb31_dir()):
        print("SKIP %s: reference system %s not built" % (scn.name, scn.wb31_dir()))
        return 77
    if captures.missing(gdir):
        print("SKIP %s: %s" % (scn.name, captures.missing(gdir)))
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
    """Runs the scenario on lxa into `out` and compares it with the golden."""
    env = dict(os.environ, PYTHONPATH=os.path.join(ROOT, "tools") + os.pathsep + os.environ.get("PYTHONPATH", ""))
    cmd = [sys.executable, "-m", "rdd.backend_lxa", scn.path, out]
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
            res, mask = compare_bundles(lpath, os.path.join(captures.ref_dir(gdir), snap))
        except appfiles.CompareError as e:
            fails.append("%s: %s" % (snap, e))
            continue
        apply_ignore_regions(golden["snapshots"][snap], res, mask)
        f, t = evaluate(golden, snap, res)
        fails += f
        tighten += t
    for t in tighten:
        print("tighten %s/%s: %s" % (golden["app"], golden["scenario"], t))
    for f in fails:
        print("FAIL %s/%s: %s" % (golden["app"], golden["scenario"], f))
    if fails:
        return 1
    print("PASS %s/%s" % (golden["app"], golden["scenario"]))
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


def lint(root=GOLDEN_ROOT, roadmap=os.path.join(ROOT, "roadmap.md")):
    """Every golden is well-formed, every phase it names is scheduled, no
    captures that are kept outside of the repository are in it, and those that
    are here are complete and known to git."""
    with open(roadmap) as f:
        phases = set(re.findall(r"^### Phase (\d+)", f.read(), re.M))
    problems = ["%s: must not be in the repository: captures of programs that are not freely licensed belong "
                "to %s, the others into ref/" % (f, captures.private_root()) for f in captures.strays(root)]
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
    if root == GOLDEN_ROOT:
        from rdd import cluster
        problems += cluster.lint_owners(roadmap=roadmap)
    return problems
