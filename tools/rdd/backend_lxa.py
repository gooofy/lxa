"""Run a scenario on lxa (Phase 213).

    python3 -m rdd.backend_lxa <scenario.yaml> <out_dir> [--build DIR] [--look original|own]

lxa has the look of AmigaOS 3.1, so that its pixels can be compared with the
reference's; without that look (captures.original_look()) or with `--look own`
its own one.  meta.json of each bundle says which.

Runs in its own process because liblxa is a per-process singleton; the twin
runner starts one process per scenario.  Writes <out_dir>/<snapshot>/
bundles and <out_dir>/result.json.  LXA_RDD_KEEP=1 leaves the temporary
directory (a writable app's copy, the last tree and trace) for a look.
"""

import argparse
import json
import os
import shutil
import sys
import tempfile
import time

from rdd import appfiles, bundle, captures, fd, geometry, rundir, tracediff
from rdd.pylxa import LookError, Lxa, MOUSE_LEFT, MOUSE_RIGHT, RTG_WB_MODE
from rdd.scenario import Scenario

RAWKEY_MAP = {}
RUN_SCRIPT = "SYS:Tests/Dos/RunScript"       # runs commands and then the program from a shell
NO_FAST_MEM = "SYS:Tests/Dos/NoFastMem"      # runs its argument with chip memory only


def boot(scn, tmp, app_dir, build, epoch=0, look=None):
    """A new emulator set up for the scenario, for `launch` and `restart`.
    `app_dir` is the host directory of the app (the private copy when
    writable).  SYS: and RAM: are kept in `tmp`: a restart finds the files
    of the runs before it, as on the reference, which goes on running, and
    `epoch` lets its clock go on from there.  `look` is the original look, with
    nothing left out, or None: lxa's own (pylxa.own_look())."""
    lxa = Lxa(build=build, home=os.path.join(tmp, "home"), epoch=epoch, look=look, whole=look is not None,
              wall_clock=bool(scn.wall_clock))
    # the reference's agent sends its events to input.device: only a click with
    # `hold` is one of the machine's own mouse there
    lxa.mouse_in_hardware(False)
    try:
        if scn.profile == "rtg" and lxa.first_session:
            lxa.screenmode_prefs(*RTG_WB_MODE)
        fonts = scn.lxa_fonts_dir()
        if fonts:
            if not os.path.isdir(fonts):
                raise RuntimeError("fonts: %s missing (build the reference system)" % fonts)
            lxa.assign("FONTS", fonts)
        if scn.keymaps:
            if not os.path.isdir(scn.keymaps_dir()):
                raise RuntimeError("keymaps: %s missing (build the reference system)" % scn.keymaps_dir())
            lxa.assign("KEYMAPS", scn.keymaps_dir())
        if scn.wb31:
            if not os.path.isdir(scn.wb31_dir()):
                raise RuntimeError("wb31: %s missing (build the reference system)" % scn.wb31_dir())
            lxa.assign("WB31", scn.wb31_dir())
        for f in scn.prefs_files() if lxa.first_session else []:
            # ENV:Sys/*.prefs - applied by C:IPrefs when the program boots
            lxa.install_prefs(os.path.join(scn.prefs_dir(), f))
        if scn.writable:
            # the reference's names: the exchange directory is the volume
            # LXAREF in drive DH2 (tools/refsys/lxa-ref.fs-uae.in).  Programs
            # list the drives, and NameFromLock() gives LXAREF:rddapp/<dir>,
            # which they show and keep in the files they save
            lxa.drive("DH2", os.path.join(tmp, "LXAREF"), "LXAREF")
            lxa.assign("RDDAPP", os.path.join(tmp, "LXAREF", "rddapp"))
        for name, rel, add in scn.assigns():
            path = appfiles.locate_dir(app_dir, rel) or os.path.join(app_dir, rel)
            (lxa.assign_add if add else lxa.assign)(name, path)
        lxa.text_start()
    except BaseException:
        lxa.close()
        raise
    return lxa


def merge_unimplemented(a, b):
    """The stub hits of two runs, counts added."""
    out = {}
    for e in a + b:
        key = (e["lib"], e["function"])
        if key in out:
            out[key]["count"] += e["count"]
        else:
            out[key] = dict(e)
    return list(out.values())


def run(scn, out_dir, build=None, look=None):
    look = look or ("original" if captures.original_look() else "own")
    if look == "original" and not captures.original_look():
        raise RuntimeError(captures.no_original_look())
    look_file = captures.original_look() if look == "original" else None
    rundir.create(out_dir)
    result = {"backend": "lxa", "scenario": scn.name, "ok": True, "steps": [], "snapshots": []}
    t0 = time.time()
    tmp = tempfile.mkdtemp(prefix="rdd-lxa-")
    # the reference runner starts programs as `RUN >rdd-stdout.txt prog`:
    # stdout is a file and stdin NIL: there, so IsInteractive() of both
    # must be FALSE here
    os.environ["LXA_STDIO_FILE"] = "1"
    if scn.profile == "rtg":
        # the `rtg` reference profile: Picasso96 with a uaegfx board, the
        # Workbench in UAE 800x600 8 bit (Phase 243)
        os.environ["LXA_RTG"] = "1"
    lxa = None      # also while a restart is between two emulators
    try:
        app_dir = scn.app_host_dir()
        if scn.writable:
            # a private copy the program may write into (RDDAPP:<dir>)
            app_dir = os.path.join(tmp, "LXAREF", "rddapp", scn.manifest["dir"])
            shutil.copytree(scn.app_host_dir(), app_dir, symlinks=True)
            scn.seed_into(app_dir)
        lxa = boot(scn, tmp, app_dir, build, look=look_file)
        result["look"] = lxa.look
        # what the runs before a restart left behind
        earlier = {"output": "", "unimplemented": []}
        trace_path = os.path.join(out_dir, "trace.jsonl")
        # earlier: trace.jsonl holds runs before a restart, so the current
        # one is traced into `part` and appended when it ends
        trace = {"spec": None, "earlier": False, "part": None}

        def output():
            return earlier["output"] + (lxa.output() if lxa else "")

        def unimplemented():
            return merge_unimplemented(earlier["unimplemented"], lxa.unimplemented() if lxa else [])

        def trace_start():
            """(Re)start the log of the current run."""
            part = os.path.join(tmp, "trace-part.jsonl") if trace["earlier"] else None
            if not lxa.trace_start(trace["spec"], part or trace_path):
                raise RuntimeError("cannot start the relay trace")
            trace["part"] = part

        def trace_stop():
            lxa.trace_stop()
            if trace["part"]:
                with open(trace["part"]) as src, open(trace_path, "a") as dst:
                    dst.write(src.read())
                trace["part"] = None

        def start():
            prog, prog_args = scn.lxa_program(), scn.args
            if not scn.fast:
                prog, prog_args = NO_FAST_MEM, ('"%s" %s' % (prog, prog_args)).rstrip()
            if scn.before:
                prog, prog_args = RUN_SCRIPT, scn.shell_commands(prog)
            lxa.run(prog, prog_args, stack=scn.stack, priority=scn.priority)
            lxa.frames(1)

        def close_window():
            found = geometry.find_window(tree())
            if found:
                pt = geometry.close_gadget_point(found[2])
                if pt:
                    lxa.click(pt[0], pt[1], MOUSE_LEFT)

        def tree():
            p = os.path.join(tmp, "tree.json")
            lxa.dump_tree(p)
            with open(p) as f:
                return json.load(f)

        def snapshot(snap_name, args, t=None):
            t = t or tree()
            window = None
            origin = (0, 0)
            if "window" in args:
                found = geometry.find_window(t, args["window"])
                if not found:
                    raise RuntimeError("no window %r" % args["window"])
                window = found[1]
                origin = (found[2]["left"], found[2]["top"])
            tp = os.path.join(tmp, "tree-snap.json")
            with open(tp, "w") as f:
                json.dump(t, f)
            sp = os.path.join(tmp, "snap.bin")
            xp = os.path.join(tmp, "text.jsonl")
            snap = None
            if args.get("screen", True):
                lxa.snap(sp, window)
                with open(sp, "rb") as f:
                    snap = f.read()
                when = args.get("when_pixel")
                if when and bundle.snap_pen(snap, when["xy"], origin) is None:
                    raise RuntimeError("when_pixel %s is outside of the snapshot" % when["xy"])
                snap = bundle.hide(snap, args.get("hide", ()))
            lxa.text_dump(xp)
            saved = None
            if "files" in args:
                saved = appfiles.collect(app_dir, args["files"], os.path.join(out_dir, snap_name),
                                         require=False)
            bundle.write_bundle(os.path.join(out_dir, snap_name), "lxa", scn.name, snap_name,
                                snap, tp, text_path=xp, stdout=output(),
                                unimplemented=unimplemented(), window=window,
                                extra_meta={"profile": scn.profile, "look": "original" if lxa.look == look_file else "own"},
                                app_files=saved,
                                hidden=args.get("hide"), ignore_tick=args.get("ignore_tick"),
                                by_colour=args.get("by_colour"))
            result["snapshots"].append(snap_name)

        held = [0]   # mouse buttons held by press/release steps
        gesture_tree = [None]

        for kind, args in scn.steps:
            step = {"step": kind, "args": args, "ok": True}
            try:
                if kind == "trace":
                    trace["spec"] = fd.lxa_spec(args["spec"])
                    trace_start()
                elif kind == "launch":
                    start()
                elif kind == "wait_window":
                    if lxa.wait_window_title(args.get("title", ""), args.get("timeout", 10000)) < 0:
                        raise RuntimeError("no window %r" % args.get("title"))
                elif kind == "wait_pixel":
                    if not lxa.wait_pixel(args["xy"][0], args["xy"][1], args["pen"], args.get("timeout", 10000),
                                          args.get("hold", 1)):
                        raise RuntimeError("pixel %r never had pen %d" % (args["xy"], args["pen"]))
                elif kind == "wait_idle":
                    lxa.wait_settled(args.get("timeout", 10000))
                elif kind == "frames":
                    lxa.frames(args["count"])
                elif kind == "click":
                    x, y = geometry.click_point(tree(), args)
                    if "hold" in args:
                        lxa.mouse_in_hardware(True)
                        lxa.hold_button(x, y, MOUSE_RIGHT if args.get("button") == "R" else MOUSE_LEFT, args["hold"])
                        lxa.frames(1)       # the release is delivered
                        lxa.mouse_in_hardware(False)
                    for _ in range(0 if "hold" in args else 2 if args.get("double") else 1):
                        lxa.click(x, y, MOUSE_LEFT, args.get("qualifier", 0))
                    lxa.wait_idle()
                elif kind in ("move", "press", "release"):
                    # a gesture stays anchored where it started: while a
                    # verify/menu state is active the window may be missing
                    # from the tree, so fall back to the last tree that had it
                    try:
                        t = tree()
                        x, y = geometry.click_point(t, args)
                        gesture_tree[0] = t
                    except LookupError:
                        if gesture_tree[0] is None:
                            raise
                        x, y = geometry.click_point(gesture_tree[0], args)
                    bit = MOUSE_RIGHT if args.get("button", "L") == "R" else MOUSE_LEFT
                    if kind == "press":
                        held[0] |= bit
                    elif kind == "release":
                        held[0] &= ~bit
                    lxa.lib.lxa_inject_mouse(x, y, held[0], 2 if kind == "move" else 1)
                    lxa.frames(2)
                elif kind == "wait_output":
                    deadline = args.get("timeout", 10000) // 20
                    while args["text"] not in lxa.output() and deadline > 0:
                        lxa.frames(1)
                        deadline -= 1
                    if args["text"] not in lxa.output():
                        raise RuntimeError("output never contained %r (output ends: %r)" % (args["text"], lxa.output()[-300:]))
                elif kind == "menu":
                    if not lxa.menu(args["path"]):
                        raise RuntimeError("menu %r not found" % args["path"])
                    lxa.wait_idle()
                elif kind == "type":
                    lxa.type(args["text"], burst="burst" in args)
                    lxa.wait_idle()
                elif kind == "key":
                    if "hold" in args:
                        lxa.hold_key(args["rawkey"], args["hold"])
                    else:
                        lxa.key(args["rawkey"], args.get("qualifier", 0))
                    lxa.wait_idle()
                elif kind == "snapshot":
                    when = args.get("when_pixel")
                    if when and not lxa.wait_pixel(when["xy"][0], when["xy"][1], when["pen"],
                                                   when.get("timeout", 10000), when.get("hold", 1)):
                        raise RuntimeError("pixel %r never had pen %d" % (when["xy"], when["pen"]))
                    snapshot(args["name"], args)
                elif kind == "menus":
                    t = tree()
                    pts = geometry.menu_title_points(t, args.get("window"))
                    step["menus"] = [p[0] for p in pts]
                    for i, (_, x, y) in enumerate(pts):
                        lxa.lib.lxa_inject_drag_begin(x, y, MOUSE_RIGHT)
                        lxa.wait_idle()
                        snapshot("menu%d" % i, {"screen": True}, t)
                        lxa.lib.lxa_inject_drag_end(x, y)
                        lxa.wait_idle()
                elif kind == "quit":
                    close_window()
                    lxa.wait_exit(args.get("timeout", 5000))
                    step["survivor"] = bool(lxa.running())
                elif kind == "restart":
                    if not lxa.program_exited():
                        close_window()
                        if not lxa.wait_program_exit(args.get("timeout", 5000)):
                            raise RuntimeError("program did not exit")
                    if trace["spec"]:
                        trace_stop()
                    earlier.update(output=output(), unimplemented=unimplemented())
                    # the new emulator starts at a whole second: the clock
                    # is cut, so it is up to a second behind here
                    epoch = lxa.lib.lxa_get_time_us() // 1000000
                    lxa.close()
                    lxa = None
                    lxa = boot(scn, tmp, app_dir, build, epoch, look_file)
                    held[0], gesture_tree[0] = 0, None
                    if trace["spec"]:
                        with open(trace_path, "a") as f:
                            f.write(tracediff.RESTART_MARK)
                        trace["earlier"] = True
                        trace_start()
                    start()
            except Exception as e:  # noqa: BLE001 - reported per step
                step["ok"] = False
                step["error"] = str(e)
                result["ok"] = False
            result["steps"].append(step)
            if not step["ok"]:
                break
        if lxa:
            trace_stop()
        result["exit_code"] = lxa.exit_code() if lxa and not lxa.running() else None
        result["unimplemented"] = unimplemented()
    except LookError as e:
        result.update(ok=False, error=str(e))
    finally:
        try:
            if lxa:
                lxa.close()
        finally:
            if os.environ.get("LXA_RDD_KEEP"):
                print("kept: %s" % tmp)
            else:
                shutil.rmtree(tmp, ignore_errors=True)
    result["seconds"] = round(time.time() - t0, 2)
    with open(os.path.join(out_dir, "result.json"), "w") as f:
        json.dump(result, f, indent=1)
    return result


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("scenario")
    ap.add_argument("out")
    ap.add_argument("--build")
    ap.add_argument("--look", choices=("original", "own"))
    a = ap.parse_args()
    r = run(Scenario(a.scenario), a.out, a.build, a.look)
    return 0 if r["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
