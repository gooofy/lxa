"""rdd - reference-driven development twin runner (Phases 213+).

    cd tools && python3 -m rdd run <scenario.yaml>... [--backend lxa|ref|both]
                                   [--out DIR] [-j N] [--no-cache]
               python3 -m rdd report [DIR] [--html FILE]
               python3 -m rdd promote <scenario.yaml>... --phase N [--run DIR]
               python3 -m rdd golden <golden-dir>... | --all | --lint
               python3 -m rdd pictures [--update] [<scenario> ...] | --lint
               python3 -m rdd cluster [DIR] [--findings F.yaml...]
               python3 -m rdd suite-ref [--filter RX] [--capture]
               python3 -m rdd sweep gen|run|rank [--md FILE]
               python3 -m rdd massrun crawl|lxa|ref|report [...]
               python3 -m rdd tracediff <run>/<scenario> | <lxa.jsonl> <ref.jsonl>
               python3 -m rdd loop [scenario.yaml...] [--out DIR] [--report FILE] [--no-compat]
               python3 -m rdd corpus [--check] [--list]
               python3 -m rdd compat [scenario.yaml...] [--out DIR] [--no-run] [--fail-on-drop]
               python3 -m rdd compat --relabel
               python3 -m rdd dashboard [--db FILE] [--html FILE]
               python3 -m rdd gallery [RUN_DIR] [--html FILE]
               python3 -m rdd appgallery capture|public|private [...]
               python3 -m rdd play <App> [--reset] [--rtg] [--rootless]

(or tools/rdd.sh run ...). Each scenario runs once per backend in its own
process; reference runs are cached (see rdd.backend_ref).  Output:

    <out>/<scenario>/<backend>/<snapshot>/   snapshot bundles
    <out>/<scenario>/<backend>/result.json   per-step results
    <out>/summary.json
"""

import argparse
import concurrent.futures
import json
import os
import subprocess
import sys

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.dirname(TOOLS)


def run_backend(backend, scenario, out, build, no_cache):
    from rdd.scenario import Scenario
    scn = Scenario(scenario)
    bout = os.path.join(out, scn.name, backend)
    cmd = [sys.executable, "-m", "rdd.backend_%s" % backend, scenario, bout]
    if build:
        cmd += ["--build", build]
    if no_cache and backend == "ref":
        cmd.append("--no-cache")
    env = dict(os.environ, PYTHONPATH=TOOLS + os.pathsep + os.environ.get("PYTHONPATH", ""))
    log = os.path.join(out, scn.name, "%s.log" % backend)
    os.makedirs(os.path.dirname(log), exist_ok=True)
    with open(log, "w") as lf:
        subprocess.run(cmd, stdout=lf, stderr=subprocess.STDOUT, env=env, cwd=ROOT)
    try:
        with open(os.path.join(bout, "result.json")) as f:
            res = json.load(f)
    except (OSError, ValueError):
        res = {"backend": backend, "scenario": scn.name, "ok": False,
               "error": "no result (see %s)" % os.path.relpath(log, out)}
    return res


def clear_earlier_results(out, scenarios, backends):
    """Nothing of an earlier run may pass for a result of this one.  Done once,
    before any backend starts; raises rundir.UnsafeOutput, with nothing
    changed, if any of it is not safe to delete."""
    from rdd import report, rundir
    from rdd.scenario import Scenario
    names = sorted({Scenario(s).name for s in scenarios})
    dirs = [os.path.join(out, n, b) for n in names for b in backends]
    for d in dirs:
        rundir.check(d, out)
    for n in names:
        report.result_files(os.path.join(out, n))
    for d in dirs:
        rundir.clear(d, out)
    for n in names:
        report.drop_results(os.path.join(out, n))
    for name in ("compare-summary.json", "report.html", os.path.join("clusters", "clusters.json")):
        if os.path.exists(os.path.join(out, name)):
            os.unlink(os.path.join(out, name))


def cmd_run(a):
    backends = ["lxa", "ref"] if a.backend == "both" else [a.backend]
    clear_earlier_results(a.out, a.scenarios, backends)
    os.makedirs(a.out, exist_ok=True)
    jobs = [(b, s) for s in a.scenarios for b in backends]
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as ex:
        futs = {ex.submit(run_backend, b, s, a.out, a.build, a.no_cache): (b, s) for b, s in jobs}
        for fut in concurrent.futures.as_completed(futs):
            r = fut.result()
            results.append(r)
            failed = [st for st in r.get("steps", []) if not st.get("ok")]
            print("%-32s %-4s %s %s%s" % (r.get("scenario"), r.get("backend"),
                                          "OK  " if r.get("ok") else "FAIL",
                                          ",".join(r.get("snapshots", [])),
                                          (" (cached)" if r.get("cached") else "") +
                                          ("  " + (failed[0].get("error") if failed else r.get("error", ""))
                                           if not r.get("ok") else "")))
    with open(os.path.join(a.out, "summary.json"), "w") as f:
        json.dump(sorted(results, key=lambda r: (r.get("scenario", ""), r.get("backend", ""))), f, indent=1)
    a.results = results
    return 0 if all(r.get("ok") for r in results) else 1


def cmd_report(a):
    from rdd import report
    rows = report.build(a.out, a.html)
    for r in rows:
        print("%-28s %-12s %-9s tree=%-3d pixels=%s" % (r["scenario"], r["snapshot"], r["verdict"],
                                                         r["tree_diffs"], r["diff_pixels"]))
        if "error" in r:
            print("    %s" % r["error"])
    print("report: %s" % (a.html or os.path.join(a.out, "report.html")))
    return 1 if any("error" in r for r in rows) else 0


def cmd_gallery(a):
    from rdd import gallery
    rows, path = gallery.build(a.out, a.html)
    for r in rows:
        print("%-26s %-14s %s" % (r["scenario"], r["snapshot"], r["verdict"]))
    print("gallery: %s" % path)
    return 0


def cmd_promote(a):
    from rdd import captures, golden
    for s in a.scenarios:
        gdir = golden.promote(s, a.run, a.phase, reason=a.note)
        print("promoted %s" % os.path.relpath(gdir, ROOT))
        if captures.keeps_outside(gdir):
            print("  its reference captures are in %s: commit them there, too" % captures.ref_dir(gdir))
        elif captures.pictures(captures.pictures_dir(gdir)):
            print("  its reference pictures are in %s: commit them there, too" % captures.pictures_dir(gdir))
        for where in sorted({captures.ref_dir(gdir), captures.pictures_dir(gdir)}):
            ignored = captures.ignored(where) if os.path.isdir(where) else []
            if ignored:
                print("  git ignores these captures, so a clone would fail; add them with git add -f %s:" % where)
                print("".join("    %s\n" % f for f in ignored), end="")
    return 0


def cmd_pictures(a):
    from rdd import pictures
    return pictures.main(a)


def cmd_golden(a):
    from rdd import captures, golden
    if a.lint:
        probs = golden.lint()
        for p in probs:
            print(p)
        goldens = golden.all_goldens()
        print("%d goldens, %d problems" % (len(goldens), len(probs)))
        without = sum(1 for d in goldens if captures.missing(d))
        if without:
            print("%d goldens have no reference captures here and are skipped (LXA_PRIVATE_GOLDENS)" % without)
        without = sum(1 for d in goldens if not captures.missing(d) and golden.no_pictures(d))
        if without:
            print("%d goldens are compared without their pictures (LXA_PRIVATE_GOLDENS)" % without)
        return 1 if probs else 0
    dirs = golden.all_goldens() if a.all else [os.path.abspath(d) for d in a.dirs]
    build = os.path.abspath(a.build) if a.build else None
    rcs = [golden.check(d, build, a.keep) for d in dirs]
    return 1 if 1 in rcs else (77 if rcs and all(rc == 77 for rc in rcs) else 0)


def _scenario_names(paths):
    from rdd.scenario import Scenario
    return {Scenario(p).name for p in paths}


def compat_refresh(run_dir, scenarios, clusters=None, html=None):
    """Re-derive apps/compat.yaml from a twin run of `scenarios` and render
    the dashboard (Phase 230).  -> (db, drops)."""
    from rdd import compat
    db, drops = compat.refresh(run_dir, compat.app_scenarios(scenarios), clusters=clusters)
    path = compat.render_dashboard(db, html or os.path.join(run_dir, "dashboard.html"))
    print("compat: %s -> %s" % (", ".join("%s %d" % kv for kv in db["ratings"].items()),
                                os.path.relpath(compat.DB_PATH, ROOT)))
    print("compat: workflow coverage: %s" % ", ".join("%s %d" % kv for kv in db["workflow_ratings"].items()))
    print("dashboard: %s" % path)
    for app, old, new in drops:
        print("RATING DROP %s: %s -> %s" % (app, old, new))
    return db, drops


def cmd_compat(a):
    """Twin-run the app scenarios and rewrite apps/compat.yaml (Phase 230)."""
    from rdd import cluster, compat, corpus, report
    import glob
    if a.relabel:
        db, changed = compat.relabel(compat.load_db(), corpus.apps(corpus.load()))
        compat.write_db(db)
        print("compat: names and versions of %s" % (", ".join(changed) or "no app changed"))
        return 0
    scen = a.scenarios or compat.scenario_files()
    a.scenarios = [os.path.abspath(s) for s in scen]
    if not a.no_run:
        a.backend = "both"
        cmd_run(a)
        report.build(a.out, None)
        findings = sorted(glob.glob(os.path.join(ROOT, "doc", "findings", "*.yaml")))
        cl = cluster.cluster_run(a.out, findings)
        os.makedirs(os.path.join(a.out, "clusters"), exist_ok=True)
        with open(os.path.join(a.out, "clusters", "clusters.json"), "w") as f:
            json.dump(cl, f, indent=1)
    _, drops = compat_refresh(a.out, a.scenarios, html=a.html)
    return 1 if drops and a.fail_on_drop else 0


def cmd_dashboard(a):
    from rdd import compat
    print("dashboard: %s" % compat.render_dashboard(compat.load_db(a.db), a.html))
    return 0


def cmd_loop(a):
    """One autonomous iteration (Phase 216): twin-run, compare, replay the
    goldens, cluster divergences, refresh the compat DB (Phase 230), write a
    sweep report."""
    import datetime
    import glob
    from rdd import cluster, compat, golden, report
    scen = a.scenarios or sorted(glob.glob(os.path.join(ROOT, "tests", "scenarios", "*.yaml")) +
                                 ([] if a.no_compat else compat.scenario_files()))
    a.scenarios = [os.path.abspath(s) for s in scen]
    a.backend, a.no_cache = "both", False
    rated = [s for s in a.scenarios if compat.rates(s)]
    app_names = _scenario_names(rated)
    cmd_run(a)
    # app scenarios may fail by design (their outcome is the rating); the
    # loop fails on a rating drop instead
    run_rc = 1 if any(not r.get("ok") for r in a.results if r.get("scenario") not in app_names) else 0
    rows = report.build(a.out, None)
    gres = {}
    for d in golden.all_goldens():
        gres[os.path.relpath(d, golden.GOLDEN_ROOT)] = golden.check(d, a.build)
    findings = sorted(glob.glob(os.path.join(ROOT, "doc", "findings", "*.yaml")))
    cl = cluster.cluster_run(a.out, findings)
    cdir = os.path.join(a.out, "clusters")
    os.makedirs(cdir, exist_ok=True)
    with open(os.path.join(cdir, "clusters.json"), "w") as f:
        json.dump(cl, f, indent=1)
    stubs = cluster.phase_stubs(cl, a.first_phase)
    with open(os.path.join(cdir, "phase-stubs.md"), "w") as f:
        f.write(stubs)
    drops = []
    db = None
    if not a.no_compat:
        db, drops = compat_refresh(a.out, rated, clusters=cl)
    today = datetime.date.today().isoformat()
    md = ["# RDD loop %s" % today, "",
          "Generated by `python3 -m rdd loop` (Phase 216). Twin run of %d scenarios." % len(scen), "",
          "## Scenarios", "", "| scenario | snapshot | verdict | tree diffs | pixel diffs |", "|---|---|---|---|---|"]
    md += ["| %s | %s | %s | %d | %s |" % (r["scenario"], r["snapshot"], r["verdict"], r["tree_diffs"],
                                          r["diff_pixels"]) for r in rows]
    md += ["", "## Goldens", "", "| golden | result |", "|---|---|"]
    md += ["| %s | %s |" % (k, {0: "pass", 1: "**FAIL**", 77: "skipped"}.get(v, v)) for k, v in sorted(gres.items())]
    md += ["", "## Divergence clusters (>= 2 scenarios)", "", "| scenarios | owner | signature | suspect |",
           "|---|---|---|---|"]
    md += ["| %d | %s | %s | %s |" % (len(c["apps"]), ", ".join(map(str, c["phases"])) or "**unowned**",
                                     c["signature"].replace("|", "/"), " / ".join(c["suspect"] or []))
           for c in cl if len(c["apps"]) >= 2]
    if db is not None:
        md += ["", "## Compatibility DB (apps/compat.yaml)", "",
               "Ratings: " + ", ".join("%s %d" % kv for kv in db["ratings"].items()), "",
               "On workflow coverage: " + ", ".join("%s %d" % kv for kv in db["workflow_ratings"].items()), ""]
        md += ["- **rating drop** %s: %s -> %s" % d for d in drops] or ["No rating dropped."]
    md += ["", "## Phase stubs", "", stubs.split("\n", 3)[-1]]
    path = a.report or os.path.join(a.out, "loop-%s.md" % today)
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w") as f:
        f.write("\n".join(md))
    print("loop report: %s" % path)
    failed_goldens = [k for k, v in gres.items() if v == 1]
    unowned = [c for c in cl if not c["owned"] and len(c["apps"]) >= 2]
    print("goldens failing: %d, unowned clusters: %d, rating drops: %d" % (len(failed_goldens), len(unowned),
                                                                          len(drops)))
    errors = any("error" in r for r in rows)
    return 1 if failed_goldens or unowned or run_rc or drops or errors else 0


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "suite-ref":
        from rdd import suite_ref
        return suite_ref.main(sys.argv[2:])
    if len(sys.argv) > 1 and sys.argv[1] == "sweep":
        from rdd import sweep
        return sweep.main(sys.argv[2:])
    if len(sys.argv) > 1 and sys.argv[1] == "massrun":
        from rdd import massrun
        return massrun.main(sys.argv[2:])
    if len(sys.argv) > 1 and sys.argv[1] == "tracediff":
        from rdd import tracediff
        return tracediff.main(sys.argv[2:])
    if len(sys.argv) > 1 and sys.argv[1] == "cluster":
        from rdd import cluster
        return cluster.main(sys.argv[2:])
    if len(sys.argv) > 1 and sys.argv[1] == "corpus":
        from rdd import corpus
        return corpus.main(sys.argv[2:])
    if len(sys.argv) > 1 and sys.argv[1] == "play":
        from rdd import play
        return play.main(sys.argv[2:])
    if len(sys.argv) > 1 and sys.argv[1] == "appgallery":
        from rdd import appgallery
        return appgallery.main(sys.argv[2:])
    ap = argparse.ArgumentParser(prog="rdd")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("run", help="run scenarios on lxa and/or the reference")
    p.add_argument("scenarios", nargs="+")
    p.add_argument("--backend", default="both", choices=["lxa", "ref", "both"])
    p.add_argument("--out", default=os.path.join(ROOT, "build", "rdd"))
    p.add_argument("--build", default=None)
    p.add_argument("-j", "--jobs", type=int, default=8)
    p.add_argument("--no-cache", action="store_true")
    p.set_defaults(fn=cmd_run)
    p = sub.add_parser("report", help="compare lxa and reference bundles of a run")
    p.add_argument("out", nargs="?", default=os.path.join(ROOT, "build", "rdd"))
    p.add_argument("--html")
    p.set_defaults(fn=cmd_report)
    p = sub.add_parser("gallery", help="render the gallery goldens with their verdicts (Phase 223)")
    p.add_argument("out", nargs="?", default=os.path.join(ROOT, "build", "rdd-gal"))
    p.add_argument("--html")
    p.set_defaults(fn=cmd_gallery)
    p = sub.add_parser("promote", help="turn reference bundles of a run into goldens")
    p.add_argument("scenarios", nargs="+")
    p.add_argument("--run", default=os.path.join(ROOT, "build", "rdd"))
    p.add_argument("--phase", type=int, required=True, help="phase owning the current divergence")
    p.add_argument("--note")
    p.set_defaults(fn=cmd_promote)
    p = sub.add_parser("loop", help="run, compare, check goldens, cluster, report")
    p.add_argument("scenarios", nargs="*")
    p.add_argument("--out", default=os.path.join(ROOT, "build", "rdd"))
    p.add_argument("--build", default=None)
    p.add_argument("-j", "--jobs", type=int, default=8)
    p.add_argument("--report")
    p.add_argument("--first-phase", type=int, default=290)
    p.add_argument("--no-compat", action="store_true", help="skip the app scenarios and the compat DB refresh")
    p.set_defaults(fn=cmd_loop)
    p = sub.add_parser("compat", help="twin-run the app scenarios and rewrite apps/compat.yaml")
    p.add_argument("scenarios", nargs="*", help="default: the app and workflow scenarios that rate apps")
    p.add_argument("--out", default=os.path.join(ROOT, "build", "rdd-apps"))
    p.add_argument("--build", default=None)
    p.add_argument("-j", "--jobs", type=int, default=6)
    p.add_argument("--no-cache", action="store_true")
    p.add_argument("--no-run", action="store_true", help="only consume an existing run in --out")
    p.add_argument("--relabel", action="store_true",
                   help="run nothing: take the names and versions from the manifests, the ratings stay")
    p.add_argument("--fail-on-drop", action="store_true", help="exit 1 when an app's rating dropped")
    p.add_argument("--html", default=os.path.join(ROOT, "build", "rdd", "dashboard.html"))
    p.set_defaults(fn=cmd_compat)
    p = sub.add_parser("dashboard", help="render apps/compat.yaml as HTML")
    p.add_argument("--db", default=os.path.join(ROOT, "apps", "compat.yaml"))
    p.add_argument("--html", default=os.path.join(ROOT, "build", "rdd", "dashboard.html"))
    p.set_defaults(fn=cmd_dashboard)
    p = sub.add_parser("golden", help="replay goldens on lxa")
    p.add_argument("dirs", nargs="*")
    p.add_argument("--all", action="store_true")
    p.add_argument("--lint", action="store_true")
    p.add_argument("--build")
    p.add_argument("--keep", help="keep the lxa bundles in this directory")
    p.set_defaults(fn=cmd_golden)
    p = sub.add_parser("pictures", help="compare lxa's own look with the pictures in tests/pictures")
    p.add_argument("names", nargs="*", metavar="scenario", help="default: all")
    p.add_argument("--update", action="store_true", help="write what differs into tests/pictures")
    p.add_argument("--lint", action="store_true")
    p.add_argument("--build")
    p.add_argument("-j", "--jobs", type=int, default=8)
    p.set_defaults(fn=cmd_pictures)
    a = ap.parse_args()
    a.scenarios = [os.path.abspath(s) for s in getattr(a, "scenarios", [])]
    if getattr(a, "build", None):
        a.build = os.path.abspath(a.build)
    if getattr(a, "report", None):
        a.report = os.path.abspath(a.report)
    if hasattr(a, "out"):
        a.out = os.path.abspath(a.out)
    if hasattr(a, "run"):
        a.run = os.path.abspath(a.run)
    if getattr(a, "keep", None):
        a.keep = os.path.abspath(a.keep)
    from rdd import golden, rundir
    try:
        return a.fn(a)
    except (rundir.UnsafeOutput, golden.PromoteRefused) as e:
        print("rdd: %s" % e, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
