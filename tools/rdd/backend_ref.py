"""Run a scenario on the real AmigaOS 3.1 reference (Phase 213).

    python3 -m rdd.backend_ref <scenario.yaml> <out_dir> [--build DIR] [--no-cache]

Takes a free reference instance from the pool (ids 20-39, flock), boots it
(fresh system copy), drives the lxaprobe agent and turns the artefacts in
the instance's LXAREF: exchange directory into bundles.  Results are cached
by (scenario, files of the app, reference-system checksum, agent source) in
~/.cache/lxa/rdd/ref/<key>/ - the reference is deterministic enough for that
and booting it is the expensive part.
"""

import argparse
import fcntl
import hashlib
import json
import os
import shutil
import socket
import subprocess
import sys
import time

from rdd import appfiles, bundle, fd, geometry, rundir, tracediff
from rdd.scenario import HOST_KEYS, Scenario

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REFSYS_TOOLS = os.path.join(ROOT, "tools", "refsys")
sys.path.insert(0, REFSYS_TOOLS)
import refproc  # noqa: E402
REFCTL = os.path.join(REFSYS_TOOLS, "refctl")
REFSYS = os.environ.get("LXA_REFSYS_DIR", os.path.expanduser("~/.cache/lxa/refsys"))
CACHE = os.environ.get("LXA_RDD_CACHE", os.path.expanduser("~/.cache/lxa/rdd/ref"))
def _pool():
    """Reference instances to use: the twin-runner pool 20-39, or
    LXA_REF_POOL="a-b" (e.g. while other agents hold the pool)."""
    spec = os.environ.get("LXA_REF_POOL")
    if spec:
        lo, _, hi = spec.partition("-")
        return range(int(lo), int(hi or lo) + 1)
    return range(20, 40)


POOL = _pool()
EPOCH = 1704067200   # lxa's deterministic boot time (2024-01-01 00:00)
WHEN_PIXEL_TRIES = 10


class AgentError(Exception):
    pass


class Agent:
    def __init__(self, inst):
        self.inst = inst
        self.sock = socket.create_connection(("127.0.0.1", 47100 + inst), timeout=5)
        self.sock.settimeout(1.0)
        self.buf = b""

    def cmd(self, line, timeout=60):
        self.sock.sendall(line.encode("latin-1") + b"\n")
        lines = []
        deadline = time.time() + timeout
        while time.time() < deadline:
            while b"\n" in self.buf:
                ln, self.buf = self.buf.split(b"\n", 1)
                text = ln.decode("latin-1").rstrip("\r")
                if text == "OK":
                    return lines
                if text.startswith("ERR"):
                    raise AgentError("%s -> %s" % (line, text))
                lines.append(text)
            try:
                chunk = self.sock.recv(65536)
                if not chunk:
                    raise AgentError("connection closed")
                self.buf += chunk
            except socket.timeout:
                continue
        raise AgentError("%s -> timeout" % line)

    def close(self):
        self.sock.close()


def say_restarts(inst, what):
    """Print it when the instance hung while it booted and was started again."""
    try:
        with open(os.path.join(REFSYS, "inst", str(inst), "state.json")) as f:
            n = json.load(f).get("restarts", 0)
    except (OSError, ValueError):
        return
    if n:
        print("reference machine %d hung while it booted for %s and was started again "
              "(its log: logs/fs-uae.*.hung)" % (inst, what))


def machine_state(inst, wait=2.0):
    """Was the emulator lost, or is only its Amiga in trouble?  In words: whether its
    process runs or how it ended (looked at for `wait` seconds), and the end of its log."""
    d = os.path.join(REFSYS, "inst", str(inst))
    try:
        with open(os.path.join(d, "state.json")) as f:
            st = json.load(f)
    except (OSError, ValueError):
        st = {}
    deadline = time.time() + wait
    while True:
        state = refproc.emulator_state(st, os.path.join(d, "ended"))
        # one that has just been lost is noted in a moment
        if (state and "runs" not in state) or time.time() > deadline:
            break
        time.sleep(0.1)
    state = state or "how the emulator ended is not known"
    try:
        with open(os.path.join(d, "logs", "fs-uae.stdout"), encoding="latin-1") as f:
            log = f.read().splitlines()[-8:]
    except OSError as e:
        log = ["no log: %s" % e]
    return "\n  ".join(["machine %d: %s; the end of its log:" % (inst, state)] + log)


def take_instance():
    os.makedirs(os.path.join(REFSYS, "locks"), exist_ok=True)
    while True:
        for n in POOL:
            f = open(os.path.join(REFSYS, "locks", "%d.lock" % n), "w")
            try:
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
                return n, f
            except OSError:
                f.close()
        time.sleep(0.5)


def refsys_fingerprint(profile):
    parts = []
    try:
        with open(os.path.join(REFSYS, "SYS-%s" % profile, ".refsys-checksum")) as f:
            parts.append(f.read().strip())
    except OSError:
        parts.append("unbuilt")
    with open(os.path.join(REFSYS_TOOLS, "agent", "lxaprobe.c"), "rb") as f:
        parts.append(hashlib.sha256(f.read()).hexdigest()[:12])
    return "-".join(parts)


def xdotool(inst, *args):
    """Work the instance's keyboard or mouse on its private X display: the
    agent hands input.device events and does not touch the hardware."""
    env = dict(os.environ, DISPLAY=":%d" % (100 + inst))
    try:
        subprocess.run(["xdotool"] + list(args), env=env, check=True, capture_output=True)
    except (OSError, subprocess.CalledProcessError) as e:
        raise AgentError("xdotool %s: %s" % (" ".join(args), e)) from e
    time.sleep(0.1)     # FS-UAE takes it with its next frames


def hold_key(inst, agent, rawkey, frames):
    xdotool(inst, "search", "--name", "FS-UAE", "windowfocus")
    xdotool(inst, "keydown", HOST_KEYS[rawkey])
    agent.cmd("DELAY %d" % frames)
    xdotool(inst, "keyup", HOST_KEYS[rawkey])


def hold_button(inst, agent, x, y, button, frames):
    """The agent places the pointer, exactly; the X pointer stays where it is."""
    agent.cmd("MOVE %d %d" % (x, y))
    agent.cmd("DELAY 2")
    xdotool(inst, "mousedown", {"L": "1", "R": "3"}[button])
    agent.cmd("DELAY %d" % frames)
    xdotool(inst, "mouseup", {"L": "1", "R": "3"}[button])


def store_cache(out_dir, cdir):
    shutil.rmtree(cdir, ignore_errors=True)
    shutil.copytree(out_dir, cdir, ignore=shutil.ignore_patterns(rundir.MARKER))


def run(scn, out_dir, build=None, use_cache=True):
    build = build or os.environ.get("LXA_BUILD", os.path.join(ROOT, "build"))
    subprocess.run([os.path.join(REFSYS_TOOLS, "build_refsys.sh"), "--profile", scn.profile],
                   check=True, stdout=subprocess.DEVNULL)
    key = scn.cache_key(build, refsys_fingerprint(scn.profile))
    cdir = os.path.join(CACHE, "%s-%s" % (scn.name, key))
    if use_cache and os.path.exists(os.path.join(cdir, "result.json")):
        with open(os.path.join(cdir, "result.json")) as f:
            cached = json.load(f)
        if cached.get("ok"):
            if os.path.abspath(cdir) != os.path.abspath(out_dir):
                out_dir = os.path.abspath(out_dir)
                rundir.clear(out_dir, os.path.dirname(out_dir))
                shutil.copytree(cdir, out_dir, dirs_exist_ok=True,
                                ignore=shutil.ignore_patterns(rundir.MARKER))
            cached["cached"] = True
            return cached

    rundir.create(out_dir)
    result = {"backend": "ref", "scenario": scn.name, "ok": True, "steps": [], "snapshots": [],
              "cache_key": key}
    t0 = time.time()
    inst, lock = take_instance()
    exch = os.path.join(REFSYS, "inst", str(inst), "exchange")
    agent = None
    trace_cmds, trace_parts = [], []        # parts: the runs before a restart
    try:
        subprocess.run([REFCTL, "stop", "--id", str(inst)], stdout=subprocess.DEVNULL)
        shutil.rmtree(exch, ignore_errors=True)
        os.makedirs(os.path.join(exch, "bin"), exist_ok=True)
        if scn.sample:
            shutil.copy2(scn.sample_host_path(build), os.path.join(exch, "bin"))
        if scn.before:
            shutil.copy2(os.path.join(build, "target", "samples", "Samples", "Tests", "Dos", "RunScript"),
                         os.path.join(exch, "bin"))
        if scn.writable:
            # APPS: is read-only: the program runs from a copy in LXAREF:
            shutil.copytree(scn.app_host_dir(), os.path.join(exch, "rddapp", scn.manifest["dir"]),
                            symlinks=True)
            scn.seed_into(os.path.join(exch, "rddapp", scn.manifest["dir"]))
        boot = [REFCTL, "boot", "--id", str(inst), "--profile", scn.profile]
        if not scn.warp:
            boot.append("--no-warp")
        if scn.cpu:
            boot += ["--cpu", scn.cpu]
        if scn.holds_mouse():
            boot.append("--mouse")
        if scn.prefs:
            # the reference's Startup-Sequence copies ENVARC: to ENV: and runs
            # its own C:IPrefs before LoadWB
            pdir = os.path.join(exch, "prefs-overlay")
            os.makedirs(pdir, exist_ok=True)
            for f in scn.prefs_files():
                shutil.copy2(os.path.join(scn.prefs_dir(), f), pdir)
            boot += ["--overlay", "%s=Prefs/Env-Archive/Sys" % pdir]
        if scn.keymaps:
            # KEYMAPS: is DEVS:Keymaps on the reference
            boot += ["--overlay", "%s=Devs/Keymaps" % scn.keymaps_dir()]
        r = subprocess.run(boot, capture_output=True, text=True)
        if r.returncode:
            raise AgentError("boot failed: %s%s" % (r.stdout, r.stderr))
        say_restarts(inst, scn.name)
        agent = Agent(inst)
        agent.cmd("SETCLOCK %d" % EPOCH)

        def tree():
            agent.cmd("DUMP_TREE rdd-tree.json")
            with open(os.path.join(exch, "rdd-tree.json")) as f:
                return json.load(f)

        gesture_tree = [None]

        def settle():
            """after input: wait until idle, but a program that polls never
            looks idle - then a short delay is enough"""
            try:
                agent.cmd("WAIT_IDLE 5000", timeout=40)
            except AgentError as e:
                if "not idle" not in str(e) and "timeout" not in str(e):
                    raise
                agent.cmd("DELAY 10")

        earlier = [""]      # stdout of the runs before a restart

        def output():
            """stdout of the running program (RUN truncates the file)"""
            path = os.path.join(exch, "rdd-stdout.txt")
            if not os.path.exists(path):
                return ""
            with open(path, encoding="latin-1") as f:
                return f.read()

        def start():
            agent.cmd("TEXT_START")
            prog, prog_args = scn.ref_program(), scn.args
            if scn.before:
                prog, prog_args = "LXAREF:bin/RunScript", scn.shell_commands(prog)
            if " " in prog:
                prog = '"%s"' % prog
            how = "" if scn.priority is None else " PRI %d" % scn.priority
            how += (" STACK %d" % scn.stack) if scn.stack else ""
            agent.cmd(("RUN >rdd-stdout.txt%s %s %s" % (how, prog, prog_args)).rstrip())
            agent.cmd("DELAY 1")

        def trace_dump():
            agent.cmd("TRACE_DUMP rdd-trace.jsonl")
            with open(os.path.join(exch, "rdd-trace.jsonl"), encoding="latin-1") as f:
                trace = f.read()
            agent.cmd("TRACE_STOP")
            return trace

        def snapshot(snap_name, args, t):
            window = None
            origin = (0, 0)
            cmd = "SNAP rdd-snap.bin"
            if "window" in args:
                found = geometry.find_window(t, args["window"])
                if not found:
                    raise AgentError("no window %r" % args["window"])
                window = found[1]
                origin = (found[2]["left"], found[2]["top"])
                cmd += " WINDOW %d" % window
            snap = None
            if args.get("screen", True):
                when = args.get("when_pixel")
                # the emulated machine is so fast that a cursor may blink
                # before the agent has read the pixels: then once more
                for _ in range(WHEN_PIXEL_TRIES):
                    if when:
                        agent.cmd("WAIT_PIXEL %d %d %d %d %d %s" % (when["xy"][0], when["xy"][1], when["pen"],
                                                                    when.get("timeout", 10000), when.get("hold", 1), cmd),
                                  timeout=when.get("timeout", 10000) / 1000 + 30)
                    else:
                        agent.cmd(cmd)
                    with open(os.path.join(exch, "rdd-snap.bin"), "rb") as f:
                        snap = f.read()
                    if not when:
                        break
                    pen = bundle.snap_pen(snap, when["xy"], origin)
                    if pen is None:
                        raise AgentError("when_pixel %s is outside of the snapshot" % when["xy"])
                    if pen == when["pen"]:
                        break
                else:
                    raise AgentError("pen %d at %s was gone in %d snapshots" % (when["pen"], when["xy"], WHEN_PIXEL_TRIES))
                snap = bundle.hide(snap, args.get("hide", ()))
            if t is None:
                tree()      # after the pixels: dumping the tree takes time
            agent.cmd("TEXT_DUMP rdd-text.jsonl")
            saved = None
            if "files" in args:
                saved = appfiles.collect(os.path.join(exch, "rddapp", scn.manifest["dir"]), args["files"],
                                         os.path.join(out_dir, snap_name), require=True,
                                         baseline=scn.original_file)
            bundle.write_bundle(os.path.join(out_dir, snap_name), "ref", scn.name, snap_name,
                                snap, os.path.join(exch, "rdd-tree.json"),
                                text_path=os.path.join(exch, "rdd-text.jsonl"),
                                stdout=earlier[0] + output(), window=window,
                                extra_meta={"profile": scn.profile,
                                            "refsys_checksum": refsys_fingerprint(scn.profile)},
                                app_files=saved, hidden=args.get("hide"), ignore_tick=args.get("ignore_tick"),
                                by_colour=args.get("by_colour"))
            result["snapshots"].append(snap_name)

        for kind, args in scn.steps:
            step = {"step": kind, "args": args, "ok": True}
            try:
                if kind == "trace":
                    for lib, lvos in fd.spec_to_lvos(args["spec"]):
                        if lvos is None:
                            lvos = sorted(fd.functions(lib), reverse=True)[:64]
                        trace_cmds.append("TRACE %s %s" % (lib, ",".join(str(-v) for v in lvos)))
                        agent.cmd(trace_cmds[-1])
                elif kind == "launch":
                    if scn.writable:
                        agent.cmd("ASSIGN RDDAPP LXAREF:rddapp")
                    if scn.wb31:
                        agent.cmd("ASSIGN WB31 SYS:")
                    for name, rel, add in scn.assigns():
                        path = scn.app_amiga_dir() + ("/" + rel if rel not in ("", ".") else "")
                        agent.cmd("ASSIGN %s %s%s" % (name, path, " ADD" if add else ""))
                    if not scn.fast:
                        # it goes on running and holds the memory, also over a restart
                        agent.cmd("RUN SYS:System/NoFastMem")
                        agent.cmd("DELAY 50")
                    start()
                elif kind == "wait_window":
                    agent.cmd("WAIT_WINDOW %s %d" % (args.get("title", ""), args.get("timeout", 10000)),
                              timeout=args.get("timeout", 10000) / 1000 + 30)
                elif kind == "wait_idle":
                    agent.cmd("WAIT_IDLE %d" % args.get("timeout", 10000))
                elif kind == "wait_pixel":
                    step["reply"] = agent.cmd("WAIT_PIXEL %d %d %d %d %d" % (args["xy"][0], args["xy"][1], args["pen"],
                                                                         args.get("timeout", 10000), args.get("hold", 1)),
                              timeout=args.get("timeout", 10000) / 1000 + 30)
                elif kind == "frames":
                    agent.cmd("DELAY %d" % args["count"])
                elif kind == "click":
                    x, y = geometry.click_point(tree(), args)
                    if "hold" in args:
                        hold_button(inst, agent, x, y, args.get("button", "L"), args["hold"])
                    else:
                        agent.cmd("CLICK %d %d L %x %d" % (x, y, args.get("qualifier", 0),
                                                           2 if args.get("double") else 1))
                    settle()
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
                    b = "R" if args.get("button", "L") == "R" else "L"
                    agent.cmd({"move": "MOVE %d %d", "press": "PRESS %d %d " + b,
                               "release": "RELEASE %d %d " + b}[kind] % (x, y))
                    agent.cmd("DELAY 2")
                elif kind == "wait_output":
                    waited = 0
                    while waited < args.get("timeout", 10000):
                        if args["text"] in output():
                            break
                        agent.cmd("DELAY 5")
                        waited += 100
                    else:
                        raise AgentError("output never contained %r (output ends: %r)" % (args["text"], output()[-300:]))
                elif kind == "menu":
                    agent.cmd("MENU %s" % args["path"])
                    settle()
                elif kind == "type":
                    # (`burst` is for lxa only)  A newline ends the command,
                    # so the Return key is byte 1
                    if args["text"]:
                        agent.cmd("TYPE %s" % args["text"].replace("\n", "\1"))
                    settle()
                elif kind == "key":
                    if "hold" in args:
                        hold_key(inst, agent, args["rawkey"], args["hold"])
                    else:
                        agent.cmd("KEY %x %x" % (args["rawkey"], args.get("qualifier", 0)))
                    settle()
                elif kind == "snapshot":
                    # the pixels first, then the tree (Phase 237d: a blinking
                    # cursor changed while DUMP_TREE ran)
                    snapshot(args["name"], args, tree() if "window" in args else None)
                elif kind == "menus":
                    t = tree()      # dumped before the menu opens (no LockIBase while it is held)
                    pts = geometry.menu_title_points(t, args.get("window"))
                    step["menus"] = [p[0] for p in pts]
                    for i, (_, x, y) in enumerate(pts):
                        agent.cmd("PRESS %d %d R" % (x, y))
                        agent.cmd("DELAY 10")
                        snapshot("menu%d" % i, {"screen": True}, t)
                        agent.cmd("RELEASE %d %d R" % (x, y))
                        agent.cmd("DELAY 10")     # MENUPICK(MENUNULL) handling; not WAIT_IDLE
                                                  # (apps polling input never look idle)
                elif kind == "quit":
                    lines = agent.cmd("QUIT %d" % args.get("timeout", 5000), timeout=60)
                    step["survivor"] = "SURVIVOR yes" in lines
                    for ln in lines:
                        if ln.startswith("MEMDELTA"):
                            step["memdelta"] = int(ln.split()[1])
                elif kind == "restart":
                    try:
                        lines = agent.cmd("QUIT %d" % args.get("timeout", 5000), timeout=60)
                    except AgentError as e:
                        if "nothing running" not in str(e):     # it already exited
                            raise
                        lines = []
                    if "SURVIVOR yes" in lines:
                        raise AgentError("program did not exit")
                    earlier[0] += output()
                    if trace_cmds:
                        # the patches outlive the program: take this run's log
                        # and start an empty one
                        trace_parts += [trace_dump(), tracediff.RESTART_MARK]
                        for c in trace_cmds:
                            agent.cmd(c)
                    gesture_tree[0] = None
                    start()
            except (AgentError, LookupError, OSError, ValueError) as e:
                step["ok"] = False
                step["error"] = str(e)
                result["ok"] = False
            result["steps"].append(step)
            if not step["ok"]:
                break
        if trace_cmds:
            trace_parts.append(trace_dump())
            with open(os.path.join(out_dir, "trace.jsonl"), "w", encoding="latin-1") as f:
                f.write("".join(trace_parts))
    except AgentError as e:
        result["ok"] = False
        result["error"] = str(e)
    finally:
        if agent:
            agent.close()
        subprocess.run([REFCTL, "stop", "--id", str(inst)], stdout=subprocess.DEVNULL)
        lock.close()
    result["seconds"] = round(time.time() - t0, 2)
    with open(os.path.join(out_dir, "result.json"), "w") as f:
        json.dump(result, f, indent=1)
    if result["ok"] and use_cache:
        store_cache(out_dir, cdir)
    return result


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("scenario")
    ap.add_argument("out")
    ap.add_argument("--build")
    ap.add_argument("--no-cache", action="store_true")
    a = ap.parse_args()
    r = run(Scenario(a.scenario), a.out, a.build, use_cache=not a.no_cache)
    return 0 if r["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
