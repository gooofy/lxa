"""Run lxa's m68k test programs on the AmigaOS 3.1 reference (Phase 220).

    python3 -m rdd suite-ref [--filter REGEX] [--out DIR] [-j N] [--no-cache]
                             [--capture]      # write expected.ref.out files

Every test program listed in samples/CMakeLists.txt (`<src>|main|Tests/...`)
runs once on the reference (exit code + stdout) and once on lxa.  Reference
runs are batched: each pool instance boots once and runs a chunk of programs
with RUN + WAIT_EXIT; a hang or a crash reboots the instance.  Results are
cached per binary in ~/.cache/lxa/rdd/suite-ref/.

Classification per program (doc: roadmap Phase 220):
  pass         rc 0 on the reference and on lxa, output equal
  output       both rc 0, stdout differs (after normalisation)
  ref-fail     non-zero rc on the reference: the test's expectation is wrong
               (or it depends on lxa-only behaviour -> tests/ref_suite.yaml)
  ref-hang     no exit on the reference within the timeout (interactive /
               needs a host driver)
  ref-crash    the program crashed the reference (task held or system hang)
  interactive  needs a host-side driver (tests/ref_suite.yaml, owning phase)
  lxa-only     depends on lxa-only behaviour (tests/ref_suite.yaml, reason)
  lxa-fail     reference passes, lxa does not

API conformance probes (tests/probes/<lib>/<name>.c, Phase 222) are
included; `--capture-ref` writes their <name>.ref.out from the reference
alone, that of a marked probe (original_look()) with stars for what shows the
look of AmigaOS 3.1; the private captures get the whole one (rdd/captures.py).
`--capture` writes tests/<area>/<test>/expected.ref.out from the
**reference** output of every program classified pass/output whose output is
deterministic (identical on two reference runs).
"""

import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

from rdd.backend_ref import (CACHE as REF_CACHE, EPOCH, REFCTL, REFSYS, Agent, AgentError,
                             refsys_fingerprint, machine_state, say_restarts, take_instance)
from rdd import captures
from rdd.scenario import APPS_DIR, ROOT

CACHE = os.path.join(os.path.dirname(REF_CACHE), "suite-ref")
CONFIG = os.path.join(ROOT, "tests", "ref_suite.yaml")


FONTS_MARKER = "rdd: fonts wb31"


def wb31_fonts_dir(profile="aga"):
    refsys = os.environ.get("LXA_REFSYS_DIR", os.path.expanduser("~/.cache/lxa/refsys"))
    return os.path.join(refsys, "SYS-%s" % profile, "Fonts")


PROFILE_MARKER = "rdd: profile rtg"


def probe_profile(src):
    """A probe whose source contains "rdd: profile rtg" runs on the `rtg`
    reference profile (Picasso96 + uaegfx) and on lxa with the RTG board
    enabled (LXA_RTG=1, roadmap M4)."""
    with open(src, encoding="latin-1") as f:
        return "rtg" if PROFILE_MARKER in f.read() else "aga"


def probe_fonts(src):
    """A probe whose source contains "rdd: fonts wb31" runs on lxa with the
    reference system's Workbench 3.1 fonts as FONTS: (the reference has
    them in SYS:Fonts)."""
    with open(src, encoding="latin-1") as f:
        return wb31_fonts_dir() if FONTS_MARKER in f.read() else None


LOOK_MARKER = "rdd: original look"


LOOK_PART_MARKER = re.compile(r"rdd: the look is in (.+?)(?: under (.+))?$", re.M)


def original_look(src):
    """A probe whose source contains "rdd: original look" prints what the fonts or
    images of AmigaOS 3.1 look like.  On lxa it runs with the look of 3.1
    (captures.original_look()); all others run with lxa's own look, and so does this
    one without 3.1's.  What cannot be compared then says a line for each part of the
    output, "rdd: the look is in <regular expression>[ under <one for the heading>]"
    -> these for captures.hide_look(), or None for the other probes."""
    with open(src, encoding="latin-1") as f:
        text = f.read()
    parts = LOOK_PART_MARKER.findall(text)
    if (LOOK_MARKER in text) != bool(parts):
        raise ValueError('%s: "%s" and "rdd: the look is in" belong together' % (src, LOOK_MARKER))
    try:
        return [captures.look_part(pattern, under or None) for pattern, under in parts] or None
    except ValueError as e:
        raise ValueError("%s: %s" % (src, e)) from e


def reads_pixels(src):
    """Does a program look at what is drawn, in its source or in a header that it has in
    quotation marks?  Then its output may show what glyphs and images look like, which
    only a marked one may (original_look()): all others have to print the same with
    another look."""
    seen, todo = set(), [src]
    while todo:
        path = os.path.normpath(todo.pop())
        if path in seen or not os.path.exists(path):
            continue
        seen.add(path)
        with open(path, encoding="latin-1") as f:
            text = f.read()
        if re.search(r"\bReadPixel|\bPlanes\b", text):
            return True
        for name in re.findall(r'^\s*#\s*include\s+"([^"]+)"', text, re.M):
            todo += [os.path.join(d, name) for d in (os.path.dirname(path), os.path.join(ROOT, "tests", "probes"))]
    return False


BEFORE_MARKER = "rdd: before the agent"
AGENT_LINE = "Run >NIL: C:lxaprobe"


def probe_before(src):
    """A probe whose source contains "rdd: before the agent" runs in the
    reference's Startup-Sequence, before the agent takes the serial port."""
    with open(src, encoding="latin-1") as f:
        return BEFORE_MARKER in f.read()


def with_program(startup, command, rc_file):
    """The Startup-Sequence that runs `command` before the agent starts and
    writes its return code to `rc_file`."""
    lines = startup.splitlines(keepends=True)
    at = [i for i, ln in enumerate(lines) if ln.strip() == AGENT_LINE]
    if len(at) != 1:
        raise ValueError("the Startup-Sequence does not start the agent once")
    lines[at[0]:at[0]] = ["    %s\n" % command, "    Echo >%s $RC\n" % rc_file]
    return "".join(lines)


APP_LIBRARY_MARKER = re.compile(r"rdd: app library (\S+)")


def probe_libs(src):
    """The third-party libraries of a probe, which neither lxa nor a Workbench
    3.1 has -> host paths.  "rdd: app library <dir>/<path>": from an installed
    app; without the file the probe is skipped.  The reference gets them at the
    end of LIBS:, in a run of its own."""
    with open(src, encoding="latin-1") as f:
        return [os.path.join(APPS_DIR, n) for n in APP_LIBRARY_MARKER.findall(f.read())]


NEEDS_APP_MARKER = re.compile(r"rdd: needs app (\S+)")


def program_app(src):
    """The installed application that a test program starts ("rdd: needs app
    <dir>/<path>" in its source), or None: it is skipped without it."""
    with open(src, encoding="latin-1") as f:
        m = NEEDS_APP_MARKER.search(f.read())
    return os.path.join(APPS_DIR, m.group(1)) if m else None


def missing(p):
    """Why the program cannot run here, or None."""
    if p.get("fonts") and not os.path.isdir(p["fonts"]):
        return "Workbench 3.1 fonts missing (%s; build the reference system)" % p["fonts"]
    for f in p.get("libs", ()):
        if not os.path.isfile(f):
            return "%s missing (a third-party library that lxa does not ship)" % f
    if p.get("app") and not os.path.isfile(p["app"]):
        return "%s missing (the application is not installed)" % p["app"]
    return None


def programs(build):
    out = []
    with open(os.path.join(ROOT, "samples", "CMakeLists.txt")) as f:
        for m in re.finditer(r'"\.\./(tests/[^|"]+)\|main\|(Tests/[^"]+)"', f.read()):
            src, rel = m.group(1), m.group(2)
            host = os.path.join(build, "target", "samples", "Samples", rel)
            if os.path.exists(host):
                out.append({"name": rel, "src": src, "host": host, "source": os.path.join(ROOT, src, "main.c"),
                            "app": program_app(os.path.join(ROOT, src, "main.c")),
                            "look": original_look(os.path.join(ROOT, src, "main.c")),
                            "expected": os.path.join(ROOT, src, "expected.ref.out")})
    # API conformance probes (Phase 222): tests/probes/<lib>/<name>.c
    pdir = os.path.join(ROOT, "tests", "probes")
    for lib in sorted(os.listdir(pdir)) if os.path.isdir(pdir) else []:
        if not os.path.isdir(os.path.join(pdir, lib)):
            continue
        for fn in sorted(os.listdir(os.path.join(pdir, lib))):
            if fn.endswith(".c"):
                name = fn[:-2]
                rel = "Tests/Probes/%s/%s" % (lib, name)
                host = os.path.join(build, "target", "samples", "Samples", rel)
                if os.path.exists(host):
                    out.append({"name": rel, "src": "tests/probes/%s" % lib, "host": host, "probe": True,
                                "source": os.path.join(pdir, lib, fn),
                                "expected": os.path.join(pdir, lib, name + ".ref.out"),
                                "fonts": probe_fonts(os.path.join(pdir, lib, fn)),
                                "libs": probe_libs(os.path.join(pdir, lib, fn)),
                                "before": probe_before(os.path.join(pdir, lib, fn)),
                                "look": original_look(os.path.join(pdir, lib, fn)),
                                "profile": probe_profile(os.path.join(pdir, lib, fn))})
    # Shell parity scripts (Phase 221): tests/shell_parity/<name>.script runs
    # as "SYS:Tests/ShellParity/Run <name>" on both backends (the reference
    # uses its own WB 3.1 C: commands, lxa its sys/C commands and shell).
    sdir = os.path.join(ROOT, "tests", "shell_parity")
    runner = os.path.join(build, "target", "samples", "Samples", "Tests", "ShellParity", "Run")
    if os.path.isdir(sdir) and os.path.exists(runner):
        fixtures = os.path.join(sdir, "fixtures")
        fx = sorted(os.path.join(fixtures, f) for f in os.listdir(fixtures)) if os.path.isdir(fixtures) else []
        for fn in sorted(os.listdir(sdir)):
            if fn.endswith(".script"):
                name = fn[:-7]
                # "; parity: numbers" in a script: its numbers are machine
                # dependent (Avail) and compared as "N"
                with open(os.path.join(sdir, fn), encoding="latin-1") as f:
                    numbers = "parity: numbers" in f.read()
                out.append({"name": "Tests/ShellParity/" + name, "src": "tests/shell_parity", "host": runner,
                            "prog": "Tests/ShellParity/Run", "args": name,
                            "shell": "numbers" if numbers else True,
                            "deps": [os.path.join(sdir, fn)] + fx,
                            "expected": os.path.join(sdir, name + ".ref.out")})
    return out


def _hash(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()[:16]


def _flat(name):
    return name.replace("/", "_")


# Shell parity: the expected outputs were captured with "System:" written as
# "SYS:" (lxa names its boot volume "System" too since Phase 238),
# and times of day printed by Date differ (the reference clock runs).
SHELL_NORMALISE = [
    (re.compile(r"\bSystem:"), "SYS:"),
    (re.compile(r"\b\d\d:\d\d:\d\d\b"), "hh:mm:ss"),
]

NORMALISE = [
    (re.compile(r"0x[0-9a-fA-F]{6,8}\b"), "0xADDR"),
    (re.compile(r"\$[0-9a-fA-F]{6,8}\b"), "$ADDR"),
    (re.compile(r"\r"), ""),
]


def normalise(text, probe=False, shell=False):
    """Probes print values, never pointers: only line endings are normalised."""
    if shell:
        for rx, rep in SHELL_NORMALISE:
            text = rx.sub(rep, text)
        if shell == "numbers":
            text = re.sub(r" *\d+", " N", text)
    for rx, rep in NORMALISE[2:] if (probe or shell) else NORMALISE:
        text = rx.sub(rep, text)
    return text.rstrip() + "\n" if text.strip() else ""


# -- reference --------------------------------------------------------------------

def _key(p):
    """Cache key: the binary, plus the script, fixtures and libraries it reads."""
    h = _hash(p["host"])
    if p.get("deps") or p.get("libs"):
        d = hashlib.sha256(h.encode())
        for f in (p.get("deps") or []) + (p.get("libs") or []):
            d.update(open(f, "rb").read())
        h = d.hexdigest()[:16]
    return h + "-before" if p.get("before") else h


def ref_cache_path(p, fp):
    return os.path.join(CACHE, "%s-%s-%s-v2.json" % (_flat(p["name"]), _key(p), fp))


WOKEN_MS = 3000


def wait_exit(agent, timeout_ms):
    """Wait until the program has ended -> (its return code, whether it had to be
    woken); AgentError if it has not in `timeout_ms`, or crashed.

    FS-UAE loses the answer of a host directory at times (once in 100 programs
    with ten machines at work): the program then waits for its own output for
    ever.  The next access to a host directory, by whomever, brings the answer,
    so a timeout counts only if the program does not go on after one.  It has
    WOKEN_MS for the rest then: a program that is only slow stays a hang."""
    def once(ms):
        lines = agent.cmd("WAIT_EXIT %d" % ms, timeout=ms / 1000 + 30)
        return int([ln for ln in lines if ln.startswith("RC ")][0].split()[1])
    try:
        return once(timeout_ms), False
    except AgentError as e:
        if "ERR timeout" not in str(e):     # crashed, or the agent itself is silent
            raise
    agent.cmd("TEXT_DUMP out/wake.txt")
    return once(WOKEN_MS), True


def before_overlay(p, exch, profile):
    """The S: directory whose Startup-Sequence runs the probe before the agent."""
    out = "LXAREF:out/%s" % _flat(p["name"])
    d = os.path.join(exch, "startup")
    os.makedirs(d)
    with open(os.path.join(REFSYS, "SYS-%s" % profile, "S", "Startup-Sequence"), encoding="latin-1") as f:
        text = with_program(f.read(), "SYS:%s >%s.txt" % (p["name"], out), out + ".rc")
    with open(os.path.join(d, "Startup-Sequence"), "w", encoding="latin-1") as f:
        f.write(text)
    return d


def before_result(p, exch):
    """What such a probe left; it has ended, or the agent would not run."""
    out = os.path.join(exch, "out", _flat(p["name"]))
    try:
        with open(out + ".rc") as f:
            rc = int(f.read())
        with open(out + ".txt", encoding="latin-1") as f:
            return {"name": p["name"], "rc": rc, "status": "exit", "stdout": f.read()}
    except (OSError, ValueError) as e:
        return {"name": p["name"], "status": "crash", "error": "no result before the agent: %s" % e, "stdout": ""}


def chunks_of(todo, size):
    """Lists of programs that share a machine.  Some change the system, or are
    part of its start: they are alone."""
    alone = [p for p in todo if p.get("libs") or p.get("before")]
    todo = [p for p in todo if p not in alone]
    return [[p] for p in alone] + [todo[i:i + size] for i in range(0, len(todo), size)]


def run_ref_chunk(chunk, timeout_ms, profile="aga", overlays=()):
    """Run a list of programs on one reference instance -> {name: result}.
    overlays: "HOSTDIR=SYSPATH", files that replace those of the system.
    A result with the status "crash" has the state of the emulator, "machine"."""
    results = {}
    todo = list(chunk)
    while todo:
        inst, lock = take_instance()
        exch = os.path.join(REFSYS, "inst", str(inst), "exchange")
        agent = None
        try:
            subprocess.run([REFCTL, "stop", "--id", str(inst)], stdout=subprocess.DEVNULL)
            shutil.rmtree(exch, ignore_errors=True)
            os.makedirs(os.path.join(exch, "out"))
            # the whole Tests tree at SYS:Tests, as on lxa (tests load siblings)
            host = todo[0]["host"]
            tests_dir = host[:host.rindex("/Tests/")] + "/Tests"
            boot = [REFCTL, "boot", "--id", str(inst), "--profile", profile, "--overlay", "%s=Tests" % tests_dir]
            for overlay in overlays:
                boot += ["--overlay", overlay]
            if todo[0].get("before"):       # alone in its chunk
                boot += ["--overlay", "%s=S" % before_overlay(todo[0], exch, profile)]
            r = subprocess.run(boot, capture_output=True, text=True)
            if r.returncode:
                raise AgentError("boot failed: %s%s" % (r.stdout[-300:], r.stderr[-300:]))
            say_restarts(inst, todo[0]["name"])
            agent = Agent(inst)
            agent.cmd("PING")
            agent.cmd("SETCLOCK %d" % EPOCH)
            if todo[0].get("before"):
                p = todo.pop(0)
                results[p["name"]] = before_result(p, exch)
                continue
            if todo[0].get("libs"):         # alone in its chunk
                os.makedirs(os.path.join(exch, "libs"))
                for f in todo[0]["libs"]:
                    shutil.copy(f, os.path.join(exch, "libs"))
                agent.cmd("ASSIGN LIBS LXAREF:libs ADD")
            while todo:
                p = todo[0]
                prog = "SYS:" + p.get("prog", p["name"])
                if p.get("args"):
                    prog += " " + p["args"]
                outf = "out/%s.txt" % _flat(p["name"])
                res = {"name": p["name"]}
                t0 = time.time()
                try:
                    try:
                        agent.cmd("RUN >%s %s" % (outf, prog))
                    except AgentError as e1:     # serial noise right after a reboot
                        if "unknown command" not in str(e1):
                            raise
                        agent.cmd("RUN >%s %s" % (outf, prog))
                    res["rc"], woken = wait_exit(agent, timeout_ms)
                    if woken:
                        res["woken"] = True
                    res["status"] = "exit"
                except AgentError as e:
                    if "held" in str(e):
                        res["status"] = "crash"
                        res["error"] = "task held (Software Failure)"
                    elif "timeout" in str(e) and "WAIT_EXIT" in str(e):
                        res["status"] = "hang"
                        try:
                            agent.cmd("PING", timeout=5)
                        except AgentError:
                            res["status"] = "crash"
                            res["error"] = "system hang (agent unresponsive)"
                        if res["status"] == "hang":
                            try:
                                agent.cmd("QUIT 2000", timeout=30)
                            except AgentError:
                                pass
                    else:
                        res["status"] = "crash"
                        res["error"] = str(e)
                res["seconds"] = round(time.time() - t0, 2)
                if res["status"] == "crash":
                    res["machine"] = machine_state(inst)
                op = os.path.join(exch, outf)
                res["stdout"] = ""
                if os.path.exists(op):
                    with open(op, encoding="latin-1") as f:
                        res["stdout"] = f.read()
                results[p["name"]] = res
                todo.pop(0)
                if res["status"] != "exit":
                    break          # reboot: the machine state is no longer clean
        except (AgentError, OSError) as e:
            if todo:
                p = todo.pop(0)
                results[p["name"]] = {"name": p["name"], "status": "crash", "error": str(e), "stdout": "",
                                      "machine": machine_state(inst)}
        finally:
            if agent:
                try:
                    agent.close()
                except OSError:
                    pass
            subprocess.run([REFCTL, "stop", "--id", str(inst)], stdout=subprocess.DEVNULL)
            lock.close()
    return results


def run_ref(progs, jobs, timeout_ms, use_cache=True, chunk=12):
    out, chunks, fps = {}, [], {}
    os.makedirs(CACHE, exist_ok=True)
    for profile in sorted({p.get("profile", "aga") for p in progs}):
        subprocess.run([os.path.join(ROOT, "tools", "refsys", "build_refsys.sh"), "--profile", profile],
                       check=True, stdout=subprocess.DEVNULL)
        fp = fps[profile] = refsys_fingerprint(profile)
        todo = []
        for p in progs:
            if p.get("profile", "aga") != profile:
                continue
            cp = ref_cache_path(p, fp)
            if use_cache and os.path.exists(cp):
                with open(cp) as f:
                    out[p["name"]] = json.load(f)
            else:
                todo.append(p)
        chunks += [(c, profile) for c in chunks_of(todo, chunk)]
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
        for res in ex.map(lambda c: run_ref_chunk(c[0], timeout_ms, c[1]), chunks):
            for name, r in res.items():
                out[name] = r
                p = next(q for q in progs if q["name"] == name)
                if r["status"] in ("exit", "hang") or r.get("error", "").startswith(("task held", "system hang")):
                    with open(ref_cache_path(p, fps[p.get("profile", "aga")]), "w") as f:
                        json.dump(r, f)
    return out


# -- lxa --------------------------------------------------------------------------

def run_lxa_one(name, build, timeout_ms, prog=None, args="", fonts=None, profile="aga", libs=(), look=False):
    from rdd.pylxa import Lxa, RTG_WB_MODE
    if profile == "rtg":
        os.environ["LXA_RTG"] = "1"     # the uaegfx-like RTG board (roadmap M4)
    # the reference runs LoadWB: its Workbench screen has the backdrop window
    os.environ.setdefault("LXA_WB_WINDOW", "1")
    # ... and starts programs with RUN >file: input NIL:, output a file -
    # neither is interactive (Phase 237e, probe dos/fhport)
    os.environ.setdefault("LXA_STDIO_FILE", "1")
    lxa = Lxa(build=build, look=captures.original_look() if look else None, whole=look)
    try:
        if fonts:
            lxa.assign("FONTS", fonts)
        for d in libs:
            lxa.assign_add("LIBS", d)
        if profile == "rtg":
            # the rtg profile's Workbench: uaegfx 800x600, 8 bit
            lxa.screenmode_prefs(*RTG_WB_MODE)
        lxa.run("SYS:" + (prog or name), args or "")
        # like the reference agent's WAIT_EXIT: the launched program has
        # returned, even if tasks it started (an app window...) still run
        ok = lxa.wait_program_exit(timeout_ms)
        res = {"name": name, "status": "exit" if ok else "hang",
               "rc": lxa.exit_code() if ok else None, "stdout": lxa.output()}
    finally:
        lxa.close()
    return res


def died(r, result):
    """How the child process `r` ended, or None if it delivered `result`."""
    if r.returncode == 0 and result is not None:
        return None
    if r.returncode < 0:
        try:
            how = "killed by %s" % signal.Signals(-r.returncode).name
        except ValueError:
            how = "killed by signal %d" % -r.returncode
    else:
        how = "return code %d" % r.returncode
    how += ", result written" if result is not None else ", no result written"
    return "\n".join([how] + ["%s: %s" % (name, text.rstrip()) for name, text in
                              (("stderr", r.stderr), ("stdout", r.stdout)) if text.strip()])


def run_lxa(progs, build, jobs, timeout_ms):
    env = dict(os.environ, PYTHONPATH=os.path.join(ROOT, "tools"))

    def one(p):
        fd_, tmp = tempfile.mkstemp(prefix="suite-ref-", suffix=".json")
        os.close(fd_)
        try:
            extra = ["--prog", p["prog"], "--args", p["args"]] if p.get("prog") else []
            if p.get("fonts"):
                extra += ["--fonts", p["fonts"]]
            for d in sorted({os.path.dirname(f) for f in p.get("libs", ())}):
                extra += ["--libs", d]
            if p.get("profile", "aga") != "aga":
                extra += ["--profile", p["profile"]]
            if p.get("look"):
                extra.append("--original-look")
            # faulthandler: a fatal signal leaves the Python stack on stderr
            r = subprocess.run([sys.executable, "-X", "faulthandler", "-m", "rdd.suite_ref", "--lxa-one", p["name"], "--build", build,
                                "--timeout", str(timeout_ms), "--result", tmp] + extra, capture_output=True,
                               encoding="latin-1", env=env, cwd=ROOT, timeout=timeout_ms / 1000 * 10 + 60)
        except subprocess.TimeoutExpired:
            os.unlink(tmp)
            return {"name": p["name"], "status": "hang", "stdout": "", "error": "wall-clock timeout"}
        try:
            with open(tmp) as f:
                res = json.load(f)
        except (OSError, ValueError):
            res = None
        finally:
            if os.path.exists(tmp):
                os.unlink(tmp)
        error = died(r, res)
        if error:
            res = dict(res or {"name": p["name"], "stdout": ""}, status="crash", error=error)
        return res

    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
        return {r["name"]: r for r in ex.map(one, progs)}


# -- classification ---------------------------------------------------------------

def load_config():
    """tests/ref_suite.yaml: {program: {lxa_only|interactive: reason, phase: N}}"""
    if not os.path.exists(CONFIG):
        return {}
    import yaml
    with open(CONFIG) as f:
        return yaml.safe_load(f) or {}


def lint_config(cfg, names, roadmap=os.path.join(ROOT, "roadmap.md")):
    with open(roadmap) as f:
        phases = set(re.findall(r"^### Phase (\d+)", f.read(), re.M))
    probs = []
    for name, e in cfg.items():
        if name not in names:
            probs.append("%s: not a test program" % name)
        kinds = [k for k in ("lxa_only", "interactive") if e.get(k)]
        if len(kinds) != 1:
            probs.append("%s: needs exactly one of lxa_only / interactive (with a reason)" % name)
        if e.get("interactive"):
            v = e.get("validated_by")
            if v:
                if not os.path.exists(os.path.join(ROOT, v)):
                    probs.append("%s: validated_by %s does not exist" % (name, v))
            elif str(e.get("phase")) not in phases:
                probs.append("%s: interactive entry needs a scheduled owning phase or validated_by" % name)
    return probs


def _nothing_drawn(text, pattern):
    """The text with 0 for each number that `pattern` finds, but for hashes and rows of pixels."""
    def zero(m):
        a, b = m.span("look" if "look" in m.re.groupindex else 0)
        return m.string[m.start():a] + re.sub(r"(?<![\w:])[1-9]\d{0,4}(?![0-9a-f:])", "0", m.string[a:b]) + m.string[b:m.end()]
    return "\n".join(pattern.sub(zero, line) for line in text.split("\n"))


def _read(path):
    """The text of an expected output, or None"""
    if not os.path.exists(path):
        return None
    with open(path, encoding="latin-1") as f:
        return f.read()


def write_expected(p, text):
    """Writes the expected output of a program.  Of a marked one the repository gets only what does
    not show the look of 3.1, and the private captures all of it."""
    if p.get("look") and captures.private_root_problem():
        raise RuntimeError(captures.private_root_problem())
    for path, t in ([(captures.whole_output(p["expected"]), text), (p["expected"], captures.hide_look(text, p["look"])[0])]
                    if p.get("look") else [(p["expected"], text)]):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="latin-1") as f:
            f.write(t)


def lint_looks(progs):
    """The expected output of a marked probe (original_look()) must not show the look and has to be that
    of the private captures.  What the probe says about it has to be in there, and a number that is not 0
    on 3.1 must not be 0 on lxa unseen."""
    probs = []
    for p in progs:
        if p.get("look"):
            shown, path = _read(p["expected"]), captures.whole_output(p["expected"])
            text = _read(path)
            if shown is not None and captures.hide_look(shown, p["look"])[0] != shown:
                probs.append("%s: %s shows the look of AmigaOS 3.1, which only %s may" % (p["name"], p["expected"], path))
            if text is None:
                if captures.original_look():
                    probs.append("%s: no %s, but the look of AmigaOS 3.1 is there" % (p["name"], path))
                continue
            if captures.hide_look(text, p["look"])[0] != shown:
                probs.append("%s: %s and %s are not of the same run (suite-ref --capture-ref writes both)"
                             % (p["name"], p["expected"], path))
            for part in p["look"]:
                none = _nothing_drawn(text, part[0])
                if none != text and captures.hide_look(none, [part]) == captures.hide_look(text, [part]):
                    probs.append('%s: "rdd: the look is in %s": 0 is taken for any number' % (p["name"], part[0].pattern))
            probs += ['%s: "rdd: the look is in %s": nothing in the expected output is like that' % (p["name"], part[0].pattern)
                      for part in p["look"] if not captures.hide_look(text, [part])[1]]
    return probs


def classify(ref, lxa, cfg_entry=None):
    if cfg_entry and cfg_entry.get("interactive"):
        return "interactive"
    if cfg_entry and cfg_entry.get("lxa_only"):
        return "lxa-only" if lxa["status"] == "exit" and not lxa.get("rc") else "lxa-fail"
    if ref["status"] == "crash":
        return "ref-crash"
    if ref["status"] == "hang":
        return "ref-hang"
    if ref.get("rc"):
        return "ref-fail"
    if lxa["status"] != "exit" or lxa.get("rc"):
        return "lxa-fail"
    probe = ref.get("name", "").startswith("Tests/Probes/")
    shell = ref.get("shell") or ref.get("name", "").startswith("Tests/ShellParity/")
    return "pass" if normalise(ref["stdout"], probe, shell) == normalise(lxa["stdout"], probe, shell) else "output"


def expected_path(p):
    return p["expected"]


def _runnable(progs, twin=False):
    """`progs` without those that cannot run here, which are named; in a twin run
    also those whose output shows the look, without that of 3.1."""
    out = []
    for p in progs:
        why = missing(p) or (captures.no_original_look() if twin and p.get("look") else None)
        if why:
            print("SKIP %s: %s" % (p["name"], why))
        else:
            out.append(p)
    return out


def _ranges(numbers):
    """[1, 2, 3, 7] -> 1-3, 7"""
    out = []
    for n in numbers:
        if out and out[-1][1] == n - 1:
            out[-1][1] = n
        else:
            out.append([n, n])
    return ", ".join("%d" % a if a == b else "%d-%d" % (a, b) for a, b in out)


def lxa_check(a):
    """Every program with an expected.ref.out must exit 0 on lxa with the
    same normalised stdout (Phase 220).  Without the look of 3.1 what shows it is
    left out (original_look())."""
    progs = [p for p in programs(a.build) if os.path.exists(expected_path(p))]
    if a.filter:
        progs = [p for p in progs if re.search(a.filter, p["name"])]
    if a.pixels:
        progs = [p for p in progs if p.get("source") and not p.get("look") and reads_pixels(p["source"])]
    if a.shard:
        i, n = (int(v) for v in a.shard.split("/"))
        progs = progs[i::n]
    progs = _runnable(progs)
    parts = {}          # name: why it is compared in part
    for p in progs:
        path = p.get("look") and captures.whole_output(p["expected"])
        if path and (captures.no_original_look() or not os.path.exists(path)):
            parts[p["name"]] = captures.no_original_look() or "no %s" % path
    res = run_lxa([dict(p, look=None) if p["name"] in parts else p for p in progs], a.build, a.jobs, a.timeout)
    bad = 0
    for p in progs:
        x = res[p["name"]]
        whole = p.get("look") and p["name"] not in parts
        want = normalise(_read(captures.whole_output(p["expected"]) if whole else p["expected"]), p.get("probe"), p.get("shell"))
        got = normalise(x["stdout"], p.get("probe"), p.get("shell"))
        if p["name"] in parts:
            got, hidden = captures.hide_look(got, p["look"])
            print("PART %s: %s; not compared, or only in part: %d of %d lines (%s)"
                  % (p["name"], parts[p["name"]], len(hidden), want.count("\n"), _ranges(hidden)))
        if x["status"] != "exit" or x.get("rc") or got != want:
            bad += 1
            print("FAIL %s: status=%s rc=%s" % (p["name"], x["status"], x.get("rc")))
            for ln in (x.get("error") or "").splitlines():
                print("    " + ln)
            import difflib
            for ln in list(difflib.unified_diff(want.split("\n"), got.split("\n"), "expected.ref.out",
                                                "lxa", lineterm="", n=1))[:30]:
                print("    " + ln)
    print("%d programs checked against expected.ref.out, %d failed" % (len(progs), bad))
    return 1 if bad else 0


def main(argv=None):
    ap = argparse.ArgumentParser(prog="rdd suite-ref")
    ap.add_argument("--filter")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "rdd", "suite"))
    ap.add_argument("--build", default=os.path.join(ROOT, "build"))
    ap.add_argument("-j", "--jobs", type=int, default=8)
    ap.add_argument("--timeout", type=int, default=20000)
    ap.add_argument("--no-cache", action="store_true")
    ap.add_argument("--capture", action="store_true")
    ap.add_argument("--capture-ref", action="store_true",
                    help="probes and shell parity scripts: write <name>.ref.out from the reference whenever it exits 0 "
                         "(lxa must then be fixed to match)")
    ap.add_argument("--lxa-one")
    ap.add_argument("--result", help="--lxa-one: write the result JSON here")
    ap.add_argument("--prog", help="--lxa-one: program to run (default: the name)")
    ap.add_argument("--args", default="", help="--lxa-one: its arguments")
    ap.add_argument("--fonts", help="--lxa-one: host directory to assign as FONTS:")
    ap.add_argument("--libs", action="append", default=[], help="--lxa-one: host directory to add to LIBS:")
    ap.add_argument("--profile", default="aga", help="--lxa-one: reference profile (rtg: LXA_RTG=1)")
    ap.add_argument("--original-look", action="store_true", help="--lxa-one: with the look of AmigaOS 3.1")
    ap.add_argument("--lint", action="store_true", help="check tests/ref_suite.yaml and the probes' markers")
    ap.add_argument("--ref-only", action="store_true", help="skip the lxa runs")
    ap.add_argument("--lxa-check", action="store_true",
                    help="CTest mode: lxa output must equal every expected.ref.out (no reference needed)")
    ap.add_argument("--pixels", action="store_true",
                    help="with --lxa-check: only programs that read pixels and are not marked \"rdd: original look\"; with "
                         "LXA_TEST_LOOK=tests/look/other.look one fails that shows what glyphs or images look like")
    ap.add_argument("--shard", help="i/n: only every n-th program, starting at i (with --lxa-check)")
    a = ap.parse_args(argv)
    a.build = os.path.abspath(a.build)
    if a.lint:
        progs = programs(a.build)
        probs = lint_config(load_config(), {p["name"] for p in progs}) + lint_looks(progs)
        for pr in probs:
            print(pr)
        return 1 if probs else 0
    if a.lxa_check:
        return lxa_check(a)
    if a.lxa_one:
        res = run_lxa_one(a.lxa_one, a.build, a.timeout, a.prog, a.args, a.fonts, a.profile, a.libs, a.original_look)
        if a.result:                 # not stdout: the program writes there too
            with open(a.result, "w") as f:
                json.dump(res, f)
        else:
            sys.stdout.write(json.dumps(res, ensure_ascii=True) + "\n")
        return 0
    progs = programs(a.build)
    if a.filter:
        progs = [p for p in progs if re.search(a.filter, p["name"])]
    needy = [p for p in progs if p.get("libs") or p.get("app") or p.get("look") and not a.ref_only]     # fonts: the reference's own are made first
    progs = [p for p in progs if p not in needy] + _runnable(needy, twin=not a.ref_only)
    os.makedirs(a.out, exist_ok=True)
    t0 = time.time()
    ref = run_ref(progs, a.jobs, a.timeout, not a.no_cache)
    lxa = ({p["name"]: {"name": p["name"], "status": "skipped", "stdout": ""} for p in progs}
           if a.ref_only else run_lxa(progs, a.build, a.jobs, a.timeout))
    cfg = load_config()
    rows = []
    for p in progs:
        r, x = ref[p["name"]], lxa[p["name"]]
        cls = classify(dict(r, shell=p.get("shell")) if p.get("shell") else r, x, cfg.get(p["name"]))
        row = {"name": p["name"], "class": cls, "ref_status": r["status"], "ref_rc": r.get("rc"),
               "lxa_status": x["status"], "lxa_rc": x.get("rc"), "ref_error": r.get("error"),
               "ref_last": (r.get("stdout") or "").strip().split("\n")[-1][:120]}
        exp = expected_path(p)
        want = _read(captures.whole_output(exp) if p.get("look") else exp)
        if want is not None:
            row["expected_matches_lxa"] = (normalise(want, p.get("probe"), p.get("shell")) ==
                                           normalise(x["stdout"], p.get("probe"), p.get("shell")))
        rows.append(row)
        with open(os.path.join(a.out, _flat(p["name"]) + ".json"), "w") as f:
            json.dump({"ref": r, "lxa": x, "class": cls}, f, indent=1)
        capture = (a.capture and cls == "pass") or \
            (a.capture_ref and (p.get("probe") or p.get("shell")) and r["status"] == "exit" and not r.get("rc"))
        if capture and r["stdout"].strip():
            write_expected(p, normalise(r["stdout"], p.get("probe"), p.get("shell")))
    with open(os.path.join(a.out, "summary.json"), "w") as f:
        json.dump(rows, f, indent=1)
    counts = {}
    for row in rows:
        counts[row["class"]] = counts.get(row["class"], 0) + 1
    for row in rows:
        if ref[row["name"]].get("woken"):
            print("woken      %-40s waited for the host directory of FS-UAE until the next access" % row["name"])
    for row in rows:
        if row["class"] not in ("pass", "interactive", "lxa-only"):
            print("%-10s %-40s ref=%s/%s lxa=%s/%s  %s" % (row["class"], row["name"], row["ref_status"],
                                                          row["ref_rc"], row["lxa_status"], row["lxa_rc"],
                                                          row["ref_error"] or row["ref_last"]))
    print("%d programs in %.0f s: %s" % (len(rows), time.time() - t0,
                                         ", ".join("%s %d" % kv for kv in sorted(counts.items()))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
