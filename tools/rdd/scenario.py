"""Scenario DSL (Phase 213).

A scenario is one YAML file, executed unchanged on both backends:

    name: simplegtgadget-startup        # default: file name
    profile: aga                        # aga | rtg; default: rtg for an app
                                        # whose manifest says so in `start`
    coverage: workflow                  # startup (default) | workflow: what a
                                        # rating from this scenario was measured
                                        # on (rdd compat, Phase 280).  A file in
                                        # tests/scenarios/workflows/ rates its app
                                        # only with coverage: workflow
    fonts: wb31                         # optional: lxa gets the reference's
                                        # Workbench 3.1 FONTS: (user-supplied
                                        # media, never committed); none: not,
                                        # whatever the app's manifest says
    prefs: tests/prefs/fontpal          # optional: *.prefs files installed as
                                        # ENVARC:Sys (reference, applied by its
                                        # boot-time IPrefs) / ENV:Sys (lxa,
                                        # applied by C:IPrefs at boot) - Phase 236
    keymaps: wb31                       # optional: the Workbench 3.1 keymaps
                                        # (Storage/Keymaps of the reference
                                        # system) as KEYMAPS: on both sides
    wb31: true                          # optional: WB31: is the Workbench 3.1
                                        # system (reference: SYS:, lxa: the
                                        # reference's files, never committed)
                                        # - programs such as Exchange (Phase 251)
    reference: {warp: false, why: "..."}  # optional: the reference runs in real
                                        # time, not as fast as the host can, for a
                                        # program that polls without waiting.
                                        # `why` is required; lxa ignores it
    reference: {cpu: "68030", why: "..."}  # optional: the reference has a 68030
                                        # with a 68882, for programs that calculate
                                        # with mathieeesingbas.library: 3.1's uses
                                        # instructions that its 68040.library does
                                        # not know (Software Failure 8000000B)
    prints_look: {lines: "(?<=^matrix ).*", why: "..."}  # optional: what in the
                                        # lines of the program's output (a regular
                                        # expression) shows AmigaOS' artwork; a golden
                                        # compares it only together with its pictures
    wall_clock: "why"                   # optional: lxa runs on the host's clock, as
                                        # for the user.  Only for pictures of the app
                                        # gallery (golden --lint): no two runs are
                                        # the same.  Takes no step that adds vertical
                                        # blanks, by which programs measure: wait_idle
                                        # (use frames), menu, menus, type with burst
    # args, stack, before, fast, fonts and rtg of an app come from `start` in its manifest
    # (apps/README.md); here they stand only to say something else
    app:
      sample: SimpleGTGadget            # lxa sample/test binary (SYS:<path>)
      # manifest: DPaintV               # or an app from apps/<App>.json
      # program: Bin/make               # another program of the manifest's app
      #                                 # than its `executable`
      args: ""
      # stack: 65536                    # stack size of the program (as the
      #                                 # STACK command sets it; Phase 238)
      # priority: 0                     # that of a program the user starts, for
      #                                 # programs that poll without waiting and
      #                                 # starve their own processes, or the
      #                                 # agent, at its 5
      # before: ["Path M2: ADD"]        # AmigaDOS commands: the program is started
      #                                 # from a shell that has run them; its
      #                                 # output holds theirs, too
      # fast: false                     # without fast memory: Workbench 3.1's
      #                                 # System/NoFastMem runs first on the
      #                                 # reference, lxa's test program of that
      #                                 # name on lxa.  For programs that are
      #                                 # not 32 bit clean (AmigaBASIC)
      # writable: true                  # run from a private copy of the app
      #                                 # directory (RDDAPP:<dir>) because the
      #                                 # program writes into it (APPS: is
      #                                 # read-only on the reference)
      # seed: {"bin/KP2/hallo.p": "tests/scenarios/workflows/data/hallo.p"}
      #                                 # app path: repository file, copied
      #                                 # into the private copy before launch
      #                                 # (needs writable: true)
      # needs: [PSFonts/CSTimes/CSTimes]
      #                                 # files of the app that not every
      #                                 # installation has: without them the
      #                                 # golden check skips
    steps:
      - launch
      - wait_window: "GadTools"         # or {title: ..., timeout: ms}
      - wait_idle                       # or {timeout: ms}
      - frames: 25                      # let 25 frames (0.5 s) pass
      - click: {gadget_id: 3}           # {label: "OK"} | {xy: [x, y]}
                                        # + optional window: "title"
                                        # + optional qualifier: 1 (Shift is held
                                        # down; IEQUALIFIER_* bits 0-7), double: true
                                        # (two click steps are too slow for that)
      - click: {xy: [x, y], hold: 10, button: R}   # pressed on the machine's
                                        # own mouse for 10 frames: programs that
                                        # read $BFE001/$DFF016 see it too (button
                                        # L, the default, or R; the reference gets
                                        # a mouse in port 0 for such a scenario)
      - menu: "Project/Quit..."
      - type: "hello"                   # a fast typist: a key every 5 frames
                                        # (100 ms), held for 2, on both sides;
                                        # "\\n" is the Return key
      - type: {text: "hello", burst: "why"}   # lxa sends the keys as fast as the
                                        # program takes them (4 to 20 ms each),
                                        # to test that none is lost; the
                                        # reference types as without it
      - key: {rawkey: 0x44, qualifier: 0}   # an event for input.device
      - key: {rawkey: 0x45, hold: 10}   # pressed on the machine's own keyboard
                                        # for 10 frames: programs that read
                                        # CIA-A see it too (HOST_KEYS only)
      - snapshot: startup               # or {name: x, window: "title"}
                                        # + when_pixel: {xy: [x, y], pen: n}: take it
                                        # as soon as the front screen has that pen
                                        # there (a blinking cursor; Phase 237d)
                                        # + hide: [{xy: [x, y], size: [w, h],
                                        # why: "clock"}]: set the area to pen 0
                                        # on both sides, for what differs from
                                        # run to run on the reference itself
                                        # (when_pixel counts in the screen, hide
                                        # in the snapshot; both also with window)
                                        # + ignore_tick: "why": an IntuiTick may
                                        # be on its way or not (WFLG_WINDOWTICKED)
                                        # + by_colour: "why": compare colours, not
                                        # pens, whose numbers depend on time
                                        # (only for golden.BY_COLOUR)
      - press: {anchor: size_gadget, window: "x", button: L}   # mouse button down
      - move: {anchor: size_gadget, window: "x", xy: [40, 20]} # (anchor: title|inside|
      - release: {xy: [300, 200], button: L}                    #  size_gadget|center)
      - wait_output: "READY"            # until stdout contains the text ({text, timeout})
      - wait_pixel: {xy: [2, 18], pen: 1}   # until the front screen has that pen
                                        # there ({timeout: ms}); e.g. a blinking
                                        # cursor's on phase (Phase 237d)
      - menus                           # open every menu of the window (RMB held on
                                        # its title), snapshot "menu<N>", cancel
                                        # (or {window: "title"}) - Phase 231
      - snapshot:                       # also compare files the app saved
          name: saved                   # (needs a manifest app and writable)
          files:                        # relative to the app directory
            - bin/KP2/hallo.p
            - {path: bin/KP2/hallo, hash_only: true}   # no content is stored:
                                        # for programs the app compiled
            - {path: doc.x, ignore: [{offset: 12, length: 4, why: "date"}]}
                                        # bytes that are not compared
      - quit                            # or {timeout: ms}
      - restart                         # or {timeout: ms}, default 5000: end
                                        # the program as quit does if it still
                                        # runs, then launch it again with the
                                        # same files, assigns and arguments.
                                        # Nothing is switched off: the files
                                        # in the app directory, SYS: (S:,
                                        # LIBS:, ENVARC: ...) and RAM: (T:,
                                        # ENV:) stay on both sides and the
                                        # clock goes on; the next scenario
                                        # run starts afresh.  Only
                                        # the reference also keeps what the
                                        # program left in memory (assigns it
                                        # made, resident tasks, open screens,
                                        # the clipboard): on lxa the emulator
                                        # starts anew.
                                        # wait_output then sees the new run
                                        # only; snapshots keep all output
      # - trace: "graphics.library:Text,Move;dos.library:*"
      #   relay trace from here on (may precede launch) -> <bundle dir>/../trace.jsonl,
      #   compared with `python3 -m rdd tracediff` (Phase 233)

Steps run in order; a failing step fails the backend run (the bundles taken
so far are kept). See doc/rdd-snapshot.md for the bundle produced by
`snapshot`.
"""

import hashlib
import json
import os
import re

import yaml

from rdd import appfiles, corpus

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
APPS_META = os.path.join(ROOT, "apps")
APPS_DIR = os.environ.get("LXA_APPS", os.path.normpath(os.path.join(ROOT, "..", "lxa-apps")))

STEP_KINDS = {"launch", "wait_window", "wait_idle", "frames", "click", "menu", "type",
              "key", "snapshot", "quit", "trace", "menus", "move", "press", "release",
              "wait_output", "wait_pixel", "restart"}

# raw keys that `hold` can press on the reference: the X key FS-UAE maps to them
HOST_KEYS = {0x40: "space", 0x44: "Return", 0x45: "Escape",
             0x4C: "Up", 0x4D: "Down", 0x4E: "Right", 0x4F: "Left"}

# assigns that exist on a stock system and are extended, not replaced
SYSTEM_ASSIGNS = {"LIBS", "FONTS", "DEVS", "S", "L", "C", "KEYMAPS", "LOCALE", "HELP",
                  "PRINTERS", "REXX", "ENVARC"}


class ScenarioError(Exception):
    pass


def normalise_step(step):
    """-> (kind, args dict)"""
    if isinstance(step, str):
        kind, arg = step, None
    elif isinstance(step, dict) and len(step) == 1:
        kind, arg = next(iter(step.items()))
    else:
        raise ScenarioError("bad step %r" % (step,))
    if kind not in STEP_KINDS:
        raise ScenarioError("unknown step %r" % kind)
    if arg is None:
        args = {}
    elif isinstance(arg, dict):
        args = dict(arg)
    elif kind == "wait_window":
        args = {"title": arg}
    elif kind == "frames":
        args = {"count": int(arg)}
    elif kind == "menu":
        args = {"path": arg}
    elif kind == "type":
        args = {"text": str(arg)}
    elif kind == "snapshot":
        args = {"name": str(arg)}
    elif kind == "key":
        args = {"rawkey": int(arg)}
    elif kind == "trace":
        args = {"spec": str(arg)}
    elif kind == "wait_output":
        args = {"text": str(arg)}
    else:
        raise ScenarioError("step %s takes a mapping, got %r" % (kind, arg))
    return kind, args


def plain_name(name):
    return (isinstance(name, str) and name not in ("", ".", "..")
            and not any(c in name for c in "/\\\0"))


def manifest_assigns(manifest):
    """The assigns of an app manifest: [(name, path relative to the app dir, add?)]"""
    return [(n, p, n.upper() in SYSTEM_ASSIGNS) for n, p in (manifest.get("assigns") or {}).items()]


START = {"args": "", "stack": 0, "fonts": None, "fast": True, "rtg": False, "before": [], "files": {}}


def start_needs(manifest):
    """What the app needs to start (`start` of its manifest), all fields."""
    return {**START, **((manifest or {}).get("start") or {})}


def shell_commands(needs, program, args, drawer=None):
    """The argument of the test program RunScript that starts `program` (an
    Amiga path) from a shell, behind the commands of `start.before`."""
    lines = ['CD "%s"' % drawer] if drawer else []
    lines += needs["before"]
    if needs["stack"]:
        lines.append("Stack %d" % needs["stack"])
    return ";;".join(lines + [('"%s" %s' % (program, args)).rstrip()])


def refsys_dir():
    """The user's reference system (tools/refsys/), or where it would be."""
    return os.environ.get("LXA_REFSYS_DIR", os.path.expanduser("~/.cache/lxa/refsys"))


def workbench_fonts_dir(profile):
    """The Workbench 3.1 FONTS: of the reference system, from the user's ADFs."""
    return os.path.join(refsys_dir(), "SYS-%s" % profile, "Fonts")


class Scenario:
    def __init__(self, path):
        self.path = os.path.abspath(path)
        with open(path) as f:
            self.raw = f.read()
        doc = yaml.safe_load(self.raw) or {}
        self.name = doc.get("name") or os.path.splitext(os.path.basename(path))[0]
        if not plain_name(self.name):       # it names directories under --out
            raise ScenarioError("%s: name %r must be a single plain path component" % (path, self.name))
        self.coverage = doc.get("coverage", "startup")
        if self.coverage not in ("startup", "workflow"):
            raise ScenarioError("%s: coverage must be startup or workflow" % path)
        self.keymaps = doc.get("keymaps")
        if self.keymaps not in (None, "wb31"):
            raise ScenarioError("%s: keymaps must be wb31" % path)
        self.wb31 = bool(doc.get("wb31", False))
        self.look_lines = self._look_lines(path, doc["prints_look"]) if "prints_look" in doc else None
        self.wall_clock = doc.get("wall_clock")
        if "wall_clock" in doc and not (isinstance(self.wall_clock, str) and self.wall_clock.strip()):
            raise ScenarioError("%s: wall_clock needs a text that says why" % path)
        self.prefs = doc.get("prefs")
        if self.prefs and not os.path.isdir(self.prefs_dir()):
            raise ScenarioError("%s: prefs directory %s missing" % (path, self.prefs))
        ref = self._reference(path, doc["reference"]) if "reference" in doc else {}
        self.warp, self.cpu = ref.get("warp", True), ref.get("cpu")
        app = doc.get("app") or {}
        self.writable = bool(app.get("writable", False))
        self.sample = app.get("sample")
        self.manifest_name = app.get("manifest")
        if bool(self.sample) == bool(self.manifest_name):
            raise ScenarioError("%s: app needs exactly one of sample/manifest" % path)
        self.manifest = None
        self.seed = {}                  # app path -> host file
        if self.manifest_name:
            mpath = os.path.join(APPS_META, self.manifest_name + ".json")
            if not os.path.exists(mpath):
                raise ScenarioError("no manifest %s" % mpath)
            with open(mpath) as f:
                self.manifest = json.load(f)
        self.program = app.get("program")
        if self.program is not None:
            if not self.manifest:
                raise ScenarioError("%s: program needs a manifest app" % path)
            try:
                appfiles.check_path(self.program)
            except ValueError as e:
                raise ScenarioError("%s: program: %s" % (path, e)) from e
        # the app's needs, unless the scenario says something else
        needs = start_needs(self.manifest)
        self.profile = doc.get("profile", "rtg" if needs["rtg"] else "aga")
        if self.program is not None:
            needs.update(args="", before=[])    # those are for the `executable`
        self.args = app.get("args", needs["args"])
        self.stack = int(app.get("stack", needs["stack"]))
        self.priority = app.get("priority")
        if self.priority is not None and not (type(self.priority) is int and -128 <= self.priority <= 4):
            raise ScenarioError("%s: priority must be a number from -128 to 4, below the agent's 5" % path)
        self.fast = bool(app.get("fast", needs["fast"]))
        self.before = app.get("before", needs["before"])
        check, what = corpus.START_CHECKS["before"]
        if not check(self.before):
            raise ScenarioError("%s: before must be %s" % (path, what))
        if self.before and not (self.manifest and self.fast):
            raise ScenarioError("%s: before needs a manifest app with fast memory" % path)
        self.fonts = doc.get("fonts", needs["fonts"])
        if self.fonts not in (None, "none", "wb31"):
            raise ScenarioError("%s: fonts must be wb31 or none" % path)
        if self.fonts == "none":
            self.fonts = None
        if needs["files"] or "seed" in app:
            own = app.get("seed", {})
            if not isinstance(own, dict):
                raise ScenarioError("%s: seed must map app paths to repository files" % path)
            self.seed = self._seed(path, {**needs["files"], **own})
        self.needs = self._needs(path, app["needs"]) if "needs" in app else []
        self.steps = [normalise_step(s) for s in doc.get("steps", [])]
        first = [k for k, _ in self.steps if k != "trace"]
        if not first or first[0] != "launch":
            raise ScenarioError("%s: the first step must be launch (trace may precede it)" % path)
        if self.wall_clock:
            for k, args in self.steps:
                if k in ("wait_idle", "menu", "menus") or k == "type" and "burst" in args:
                    raise ScenarioError("%s: %s adds vertical blanks, by which a program measures: not on the "
                                        "wall_clock (wait with frames)" % (path, k))
        for kind, args in self.steps:
            if kind == "key" and "hold" in args and (args["rawkey"] not in HOST_KEYS or "qualifier" in args):
                raise ScenarioError("%s: key with hold takes one of the rawkeys %s and no qualifier"
                                    % (path, ", ".join("0x%02x" % k for k in HOST_KEYS)))
            if kind == "click" and ("hold" in args or "button" in args):
                if (type(args.get("hold")) is not int or args["hold"] < 1 or args.get("button", "L") not in ("L", "R")
                        or "double" in args or "qualifier" in args):
                    raise ScenarioError("%s: click with hold takes a number of frames, button L or R, and "
                                        "neither double nor qualifier; button needs hold" % path)
            if kind == "snapshot" and not plain_name(args.get("name")):
                raise ScenarioError("%s: snapshot name %r must be a single plain path component"
                                    % (path, args.get("name")))
            if kind == "snapshot" and "hide" in args:
                self._check_hide(path, args["hide"])
                if not args.get("screen", True):
                    raise ScenarioError("%s: hide needs the picture that screen: false leaves out" % path)
            if kind == "type":
                if not isinstance(args.get("text"), str) or set(args) - {"text", "burst"}:
                    raise ScenarioError("%s: type takes a text, or {text, burst}" % path)
                if "burst" in args and not (isinstance(args["burst"], str) and args["burst"].strip()):
                    raise ScenarioError("%s: burst needs a text that says why" % path)
            for option in ("ignore_tick", "by_colour"):
                if kind == "snapshot" and option in args:
                    if not (isinstance(args[option], str) and args[option].strip()):
                        raise ScenarioError("%s: %s needs a text that says why" % (path, option))
            if kind == "snapshot" and "files" in args:
                args["files"] = self._files(path, args["files"])

    @staticmethod
    def _look_lines(path, look):
        """The checked `prints_look`, for captures.hide_look()."""
        if (isinstance(look, dict) and set(look) == {"lines", "why"}
                and all(isinstance(v, str) and v.strip() for v in look.values())):
            try:
                pattern = re.compile(look["lines"])
                if not pattern.search(""):
                    return [(pattern, None)]
            except re.error:
                pass
        raise ScenarioError("%s: prints_look must be {lines: regular expression, why: text}" % path)

    @staticmethod
    def _reference(path, ref):
        """The checked `reference`: does it run faster than real time, and on which CPU?"""
        if not (isinstance(ref, dict) and {"why"} < set(ref) <= {"warp", "cpu", "why"}
                and type(ref.get("warp", True)) is bool and ref.get("cpu", "68030") == "68030"
                and isinstance(ref["why"], str) and ref["why"].strip()):
            raise ScenarioError('%s: reference must be {warp: true or false, cpu: "68030", why: text}' % path)
        return ref

    def holds_mouse(self):
        """Does a step press the buttons of the machine's own mouse?"""
        return any(kind == "click" and "hold" in args for kind, args in self.steps)

    @staticmethod
    def _check_hide(path, areas):
        def pair(v, least):
            return isinstance(v, list) and len(v) == 2 and all(type(n) is int and n >= least for n in v)
        if not (isinstance(areas, list) and areas and all(
                isinstance(a, dict) and set(a) == {"xy", "size", "why"} and pair(a["xy"], 0)
                and pair(a["size"], 1) and isinstance(a["why"], str) and a["why"].strip() for a in areas)):
            raise ScenarioError("%s: hide needs a list of {xy: [x, y], size: [w, h], why: text}" % path)

    def _seed(self, path, seed):
        """`app.seed` as {app path: host file of the repository}."""
        if not (self.manifest and self.writable):
            raise ScenarioError("%s: seed, and an app with start.files, needs writable: true" % path)
        if not (isinstance(seed, dict) and seed
                and all(isinstance(k, str) and isinstance(v, str) for k, v in seed.items())):
            raise ScenarioError("%s: seed must map app paths to repository files" % path)
        if len({k.casefold() for k in seed}) != len(seed):
            raise ScenarioError("%s: seed names a path twice" % path)
        out = {}
        for target, source in seed.items():
            try:
                appfiles.check_path(target)
            except ValueError as e:
                raise ScenarioError("%s: seed: %s" % (path, e)) from e
            host = os.path.realpath(os.path.join(ROOT, source))
            if os.path.isabs(source) or not host.startswith(os.path.join(os.path.realpath(ROOT), "")):
                raise ScenarioError("%s: seed source %r is not a path inside the repository" % (path, source))
            if not os.path.isfile(host):
                raise ScenarioError("%s: seed source %s is not a file" % (path, source))
            out[target] = host
        return out

    def _needs(self, path, needs):
        """The checked list `app.needs`."""
        if not self.manifest:
            raise ScenarioError("%s: needs needs a manifest app" % path)
        if not (isinstance(needs, list) and needs and all(isinstance(n, str) for n in needs)):
            raise ScenarioError("%s: needs must be a list of files of the app" % path)
        try:
            return [appfiles.check_path(n) for n in needs]
        except ValueError as e:
            raise ScenarioError("%s: needs: %s" % (path, e)) from e

    def missing_needs(self):
        """The files of `needs` that this installation of the app lacks."""
        return [n for n in self.needs if not appfiles.locate(self.app_host_dir(), n)]

    def seed_into(self, app_dir):
        """Put the seeded files into the private copy `app_dir`."""
        for target, source in self.seed.items():
            appfiles.place(app_dir, target, source)

    def original_file(self, rel):
        """The host file that is at `rel` before the program runs, or None."""
        for target, source in self.seed.items():
            if target.casefold() == rel.casefold():
                return source
        return appfiles.locate(self.app_host_dir(), rel)

    def _files(self, path, files):
        """The normalised `files` list of a snapshot step."""
        if not (self.manifest and self.writable):
            raise ScenarioError("%s: files needs a manifest app with writable: true" % path)
        if not isinstance(files, list):
            raise ScenarioError("%s: files must be a list" % path)
        try:
            out = [appfiles.normalise(f) for f in files]
        except ValueError as e:
            raise ScenarioError("%s: %s" % (path, e)) from e
        if len({f["path"] for f in out}) != len(out):
            raise ScenarioError("%s: files names a path twice" % path)
        return out

    # -- what to run on each backend ----------------------------------------------
    def app_amiga_dir(self):
        """The app directory as both backends see it: APPS:<dir>, or the
        private writable copy RDDAPP:<dir> (`writable: true`)."""
        return "%s:%s" % ("RDDAPP" if self.writable else "APPS", self.manifest["dir"])

    def lxa_program(self):
        if self.sample:
            return "SYS:" + self.sample
        return "%s/%s" % (self.app_amiga_dir(), self.program or self.manifest["executable"])

    def ref_program(self):
        """Samples are copied to LXAREF:bin/ by the reference backend."""
        if self.sample:
            return "LXAREF:bin/" + os.path.basename(self.sample)
        return "%s/%s" % (self.app_amiga_dir(), self.program or self.manifest["executable"])

    def shell_commands(self, program):
        """What RunScript runs instead of `program` (`before`), or None."""
        if not self.before:
            return None
        drawer = (program[:program.index(":") + 1] + os.path.dirname(program[program.index(":") + 1:]))
        return shell_commands({"before": self.before, "stack": self.stack}, program, self.args, drawer)

    def sample_host_path(self, build):
        return os.path.join(build, "target", "samples", "Samples", self.sample) if self.sample else None

    def assigns(self):
        """[(name, path relative to the app dir, add?)]"""
        return manifest_assigns(self.manifest) if self.manifest else []

    def lxa_fonts_dir(self):
        """Host directory lxa mounts as FONTS: (None: lxa's default FONTS:)."""
        return workbench_fonts_dir(self.profile) if self.fonts else None

    def keymaps_dir(self):
        """Host directory with the Workbench 3.1 keymaps (`keymaps: wb31`),
        built from the user's ADFs; None: no disk keymaps."""
        if not self.keymaps:
            return None
        return os.path.join(refsys_dir(), "SYS-%s" % self.profile, "Storage", "Keymaps")

    def wb31_dir(self):
        """Host directory lxa mounts as WB31: (`wb31: true`): the reference's
        Workbench 3.1 system, built from the user's ADFs; None: no WB31:."""
        if not self.wb31:
            return None
        return os.path.join(refsys_dir(), "SYS-%s" % self.profile)

    def prefs_dir(self):
        """Host directory with the scenario's ENV:Sys/*.prefs files (None: the
        default prefs), relative to the repository root."""
        return os.path.join(ROOT, self.prefs) if self.prefs else None

    def prefs_files(self):
        d = self.prefs_dir()
        return sorted(f for f in os.listdir(d) if f.lower().endswith(".prefs")) if d else []

    def app_host_dir(self):
        return os.path.join(APPS_DIR, self.manifest["dir"]) if self.manifest else None

    def cache_key(self, build, extra=""):
        h = hashlib.sha256()
        h.update(self.raw.encode())
        runs = self.manifest and {k: v for k, v in self.manifest.items() if k not in corpus.SHOWN_ONLY}
        h.update(json.dumps(runs, sort_keys=True).encode())
        if any("hide" in args for _, args in self.steps):
            h.update(b"hide in meta.json")      # older bundles do not name the areas
        sp = self.sample_host_path(build)
        if sp and os.path.exists(sp):
            with open(sp, "rb") as f:
                h.update(f.read())
        if self.manifest:
            for rel, st in appfiles.listing(self.app_host_dir()):
                h.update(("%s\0%d\0%d\0" % (rel, st.st_size, st.st_mtime_ns)).encode("utf-8", "surrogateescape"))
        for f in self.prefs_files():
            h.update(f.encode())
            with open(os.path.join(self.prefs_dir(), f), "rb") as pf:
                h.update(pf.read())
        for target, source in sorted(self.seed.items()):
            with open(source, "rb") as f:
                h.update(target.encode() + b"\0" + hashlib.sha256(f.read()).digest())
        h.update(extra.encode())
        return h.hexdigest()[:24]
