"""pylxa - Python bindings for liblxa (Phase 212).

Drives the lxa emulator in-process through ctypes, with the same vocabulary
the reference agent (lxaprobe) offers, so tools/rdd can run one scenario on
both backends.

    from rdd.pylxa import Lxa
    with Lxa() as lxa:
        lxa.run("SYS:SimpleGad")
        lxa.wait_windows(1)
        lxa.dump_tree("tree.json")

liblxa keeps global state: one Lxa instance at a time per process
(use a subprocess per scenario for parallelism).
"""

import ctypes
import os
import shutil
import struct
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SYSTEM = os.path.join(ROOT, "share", "lxa", "System")      # checked in: programs must never write here


def _library(build):
    libpath = (_find(build, "host", "lib", "liblxa.so")
               or _find(build, "host", "lib", "liblxa.dylib"))
    if not libpath:
        raise RuntimeError("liblxa.so/.dylib not found in %s (build the liblxa_shared target)" % build)
    return ctypes.CDLL(libpath)


def _rom(build):
    return os.path.join(build, "target", "rom", "lxa.rom")


class LookError(RuntimeError):
    """lxa cannot use the look file that a test runs with; the text has lxa's reason."""

    def __init__(self, path, reason):
        super().__init__("the look %s cannot be used: %s" % (path, reason))


def check_look(path, whole=False, build=None):
    """Raises LookError if lxa cannot use the look file, or if it is not `whole`:
    it leaves something out that SaveLook saves on 3.1.  No emulator is started."""
    build = build or os.environ.get("LXA_BUILD", os.path.join(ROOT, "build"))
    install = _library(build).look_install
    install.restype = ctypes.c_bool
    install.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t]
    with open(_rom(build), "rb") as f:
        data = f.read()
    rom, reason = ctypes.create_string_buffer(data, len(data)), ctypes.create_string_buffer(256)
    if not install(rom, len(data), os.fsencode(path), reason, len(reason)) or whole and reason.value:
        raise LookError(path, reason.value.decode("utf-8", "replace"))


def own_look(build=None):
    """The look of every lxa that tests start: "own", lxa's own look, or the look
    file LXA_TEST_LOOK, which stands in for it (a relative path counts from the
    repository).  The user's LXA_LOOK never counts.  (The GTest drivers have the
    same rule in tests/drivers/lxa_test.h.)"""
    name = os.environ.get("LXA_TEST_LOOK")
    if name in (None, "", "own"):
        return "own"
    path = os.path.join(ROOT, name)
    if not os.path.isfile(path):
        raise RuntimeError("LXA_TEST_LOOK: there is no look file %s" % path)
    try:
        check_look(path, build=build)
    except LookError as error:
        error.args = ("LXA_TEST_LOOK: %s" % error,)
        raise
    return path


class LxaConfig(ctypes.Structure):
    _fields_ = [
        ("rom_path", ctypes.c_char_p),
        ("sys_drive", ctypes.c_char_p),
        ("config_path", ctypes.c_char_p),
        ("headless", ctypes.c_bool),
        ("rootless", ctypes.c_bool),
        ("verbose", ctypes.c_bool),
        ("realtime_clock", ctypes.c_bool),
        ("cpu_hz", ctypes.c_uint32),
        ("cycles_per_frame", ctypes.c_uint32),
        ("epoch_secs", ctypes.c_uint64),
        ("strict_unimplemented", ctypes.c_bool),
        ("rtg", ctypes.c_bool),
        ("look", ctypes.c_char_p),
    ]


class LxaWindowInfo(ctypes.Structure):
    _fields_ = [("x", ctypes.c_int), ("y", ctypes.c_int), ("width", ctypes.c_int),
                ("height", ctypes.c_int), ("title", ctypes.c_char * 256)]


class LxaUnimplemented(ctypes.Structure):
    _fields_ = [("lib", ctypes.c_char * 32), ("function", ctypes.c_char * 48),
                ("detail", ctypes.c_char * 128), ("first_task", ctypes.c_char * 64),
                ("count", ctypes.c_int)]


class LxaPointer(ctypes.Structure):
    """lxa_pointer_t; kind: POINTER_*, `at(x, y)` is a pixel (0: transparent)"""
    _fields_ = [("kind", ctypes.c_int), ("window", ctypes.c_uint32), ("width", ctypes.c_int),
                ("height", ctypes.c_int), ("left", ctypes.c_int), ("top", ctypes.c_int),
                ("pixel_width", ctypes.c_double), ("pixel_height", ctypes.c_double),
                ("colors", ctypes.c_uint32 * 4), ("pixels", ctypes.c_uint8 * (64 * 255))]

    def at(self, x, y):
        return self.pixels[y * self.width + x]


POINTER_DEFAULT, POINTER_WINDOW, POINTER_BUSY, POINTER_OBJECT = range(4)

TEXT_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_void_p)

MOUSE_LEFT, MOUSE_RIGHT, MOUSE_MIDDLE = 1, 2, 4

# Workbench mode of the `rtg` reference profile: uaegfx 800x600, 8 bit
# (tools/refsys/install_p96.py RTG_WB_MODE)
RTG_WB_MODE = (0x50041000, 800, 600, 8)


def _find(build, *parts):
    p = os.path.join(build, *parts)
    return p if os.path.exists(p) else None


def copy_samples(source, to):
    """Copy the test programs of the build tree.  Those that a GTest driver
    runs there make and delete files at the same time: what is gone or cannot
    be read when its turn comes is one of those, and is named on stderr."""
    def left_out(error):
        if not isinstance(error, (FileNotFoundError, PermissionError)):
            raise error
        print("pylxa: not copied: %s" % error, file=sys.stderr)

    for directory, _, files in os.walk(source, onerror=left_out, followlinks=True):
        target = os.path.normpath(os.path.join(to, os.path.relpath(directory, source)))
        os.makedirs(target, exist_ok=True)
        for name in files:
            if name.endswith(".d"):
                continue
            path = os.path.join(target, name)
            try:
                shutil.copy2(os.path.join(directory, name), path)
            except OSError as error:
                left_out(error)
                if os.path.lexists(path):
                    os.unlink(path)


class LxaException(ctypes.Structure):
    _fields_ = [("vector", ctypes.c_int), ("pc", ctypes.c_uint32), ("task", ctypes.c_char * 64),
                ("count", ctypes.c_int)]


# The reference's agent has priority 5 (tools/refsys/agent/lxaprobe.c), and so
# have the programs it starts: a process gets its creator's.  A program that gives
# its own processes a priority sees the same here, then.
PROGRAM_PRIORITY = 5


class Lxa:
    """One emulator session.

    `home` is a host directory for the session's private SYS: and RAM: (with
    S:, LIBS:, ENVARC:, T:, ENV: ...).  It outlives the session: a second one
    with the same `home` finds what programs left there, as on a machine that
    was not switched off.  Without it both are temporary.  `epoch` is the Unix
    time the machine starts at (0: 2024-01-01).  `look` is a look file
    (doc/look.md) or "own", without it own_look(): LookError if lxa cannot use it,
    or if it must be `whole` and leaves something out.  An empty one leaves the
    choice to liblxa, which asks LXA_LOOK and goes on with lxa's own look, as for
    the user.  `self.look` is the file that lxa really uses, or "own".
    `wall_clock`: time passes as for the user, for a program that measures how
    fast it runs; no two runs are the same then."""

    def __init__(self, build=None, rootless=False, strict_unimplemented=False,
                 apps=None, extra_assigns=None, home=None, epoch=0, look=None, whole=False,
                 wall_clock=False):
        self.build = build or os.environ.get("LXA_BUILD", os.path.join(ROOT, "build"))
        self.lib = _library(self.build)
        self._prototypes()
        look = own_look(self.build) if look is None else look
        # same prefix the GTest drivers use (LXA_TEST_PREFIX in lxa_test.h)
        os.environ.setdefault("LXA_PREFIX", os.path.normpath(os.path.join(ROOT, "..", "..", "usr")))
        self._rom = _rom(self.build).encode()
        cfg = LxaConfig(rom_path=self._rom, headless=True, rootless=rootless,
                        strict_unimplemented=strict_unimplemented, epoch_secs=epoch, realtime_clock=wall_clock,
                        rtg=os.environ.get("LXA_RTG") == "1", look=os.fsencode(look))
        if self.lib.lxa_init(ctypes.byref(cfg)) != 0:
            raise RuntimeError("lxa_init failed")
        reason = ctypes.c_char_p()
        self.look = os.fsdecode(self.lib.lxa_get_look(ctypes.byref(reason)))
        if look and reason.value and (whole or self.look == "own"):
            self.lib.lxa_shutdown()
            raise LookError(look, reason.value.decode("utf-8", "replace"))
        self._open = True
        self.wall_clock = wall_clock        # not with LXA_REALTIME_CLOCK: such a run waits as others do
        # same standard assigns as the GTest fixtures (tests/drivers/lxa_test.h)
        # LXA_SYSTEM_DIR: a system directory the caller made for untrusted
        # programs (mass runs); what installers write into its LIBS: stays
        # for the next session
        shared = os.environ.get("LXA_SYSTEM_DIR")
        system = shared or SYSTEM
        self._keep = home is not None
        self._tmp = home or tempfile.mkdtemp(prefix="pylxa-")
        # SYS: (the boot volume "System") is laid out like the reference's
        # Workbench 3.1 partition.  Everything in it is a copy of this
        # session: programs write their settings and libraries there, and
        # delete or replace what they find, so no path may lead to the
        # checked-in share/lxa/System or into the build tree.
        # The samples (and with LXA_SYSTEM_DIR lxa's disk libraries) follow
        # as further SYS: paths, so SYS:SimpleGad resolves.
        root = os.path.join(self._tmp, "SYS")
        ram = os.path.join(self._tmp, "RAM")
        built = os.path.join(self._tmp, "BUILT")
        samples = os.path.join(built, "Samples")
        self.first_session = not os.path.isdir(root)
        if self.first_session:
            self._make_sys(root, system, shared, built)
            for d in ("T", "ENV"):
                os.makedirs(os.path.join(ram, d))
        # Outside of it lie the drives liblxa starts with: HOME: and CWD:, which
        # the reference does not have, and SYS: itself, the current directory
        for name in ("HOME", "CWD"):
            self.lib.lxa_remove_drive(name.encode())
        self.drive("SYS", root, "System")
        self.assign("SYS", root)
        self.assign_add("SYS", samples)
        libs = os.path.join(root, "Libs")
        if shared and os.path.isdir(os.path.join(system, "Libs")):
            libs = os.path.join(system, "Libs")
        self.assign("LIBS", libs)
        if shared:
            self.assign_add("SYS", shared)
            self.assign_add("SYS", os.path.join(built, "sys"))
            self.assign_add("LIBS", os.path.join(built, "sys", "Libs"))
        self.assign("C", os.path.join(root, "C"))
        for name, rel in (("S", "S"), ("REXX", "S"), ("L", "L"), ("DEVS", "Devs"), ("ENVARC", "Prefs/Env-Archive"),
                          ("LOCALE", "Locale"), ("HELP", "Locale/Help"),
                          ("KEYMAPS", "Devs/Keymaps"), ("PRINTERS", "Devs/Printers")):
            self.assign(name, os.path.join(root, rel))
        apps = apps or os.environ.get("LXA_APPS") or os.path.normpath(os.path.join(ROOT, "..", "lxa-apps"))
        if os.path.isdir(apps):
            self.drive("DH1", apps, "APPS")     # as on the reference
        for gadgets in (os.path.join(libs, "gadgets"), os.path.join(built, "sys", "Libs", "gadgets")):
            if os.path.isdir(gadgets):
                self.assign("GADGETS", gadgets)
                break
        # RAM: is the volume "Ram Disk"; T: and ENV: are drawers in it (3.1)
        self.drive("RAM", ram, "Ram Disk")
        self.assign("T", os.path.join(ram, "T"))
        self.assign("ENV", os.path.join(ram, "ENV"))
        # FONTS: always exists on AmigaOS (disk fonts; topaz is in ROM)
        self.assign("FONTS", os.path.join(root, "Fonts"))
        for name, path in (extra_assigns or {}).items():
            self.assign(name, path)
        self._text_cb = None

    def _make_sys(self, root, system, shared, built):
        """The private root of SYS:, and the private copies in `built`."""
        target = os.path.join(self.build, "target")
        sysbuild = os.path.join(target, "sys")
        disklibs = os.path.join(sysbuild, "Libs")   # lxa's disk libraries
        diskdevs = os.path.join(sysbuild, "Devs")   # and devices
        samples = os.path.join(built, "Samples")
        os.makedirs(root)
        os.makedirs(samples)

        def copy(source, to):
            if os.path.isdir(source):
                shutil.copytree(source, to, dirs_exist_ok=True, ignore=shutil.ignore_patterns("*.d"))

        source = os.path.join(target, "samples", "Samples")
        if os.path.isdir(source):
            copy_samples(source, samples)
        copies = {"S": [os.path.join(system, "S")], "Fonts": [os.path.join(system, "Fonts")],
                  "Devs": [diskdevs]}
        for name in ("C", "System", "Rexxc", "Tools"):
            copies[name] = [os.path.join(sysbuild, name)]
        links = {"Tests": os.path.join(samples, "Tests")}
        if shared:
            links["Libs"] = os.path.join(shared, "Libs")
            copy(disklibs, os.path.join(built, "sys", "Libs"))
        else:
            copies["Libs"] = [disklibs, os.path.join(system, "Libs")]
        for name in ("C", "Classes", "Devs", "Expansion", "Fonts", "L", "Libs", "Locale", "Prefs",
                     "Rexxc", "S", "Storage", "System", "T", "Tests", "Tools", "Utilities", "WBStartup"):
            link = links.get(name)
            if link and os.path.isdir(link):
                os.symlink(link, os.path.join(root, name))
            elif name != "Tests":
                os.makedirs(os.path.join(root, name))
                for source in copies.get(name, []):
                    copy(source, os.path.join(root, name))
        # the drawers of a Workbench 3.1 DEVS: (Fish KeyMapEd locks DEVS:Keymaps)
        for sub in ("DataTypes", "DOSDrivers", "Keymaps", "Monitors", "Printers"):
            os.makedirs(os.path.join(root, "Devs", sub))
        os.makedirs(os.path.join(root, "Locale", "Help"))
        envarc = os.path.join(root, "Prefs", "Env-Archive")
        if os.path.isdir(os.path.join(system, "Prefs", "Env-Archive")):
            shutil.copytree(os.path.join(system, "Prefs", "Env-Archive"), envarc)
        else:
            os.makedirs(envarc)

    # -- plumbing ------------------------------------------------------------
    def _prototypes(self):
        L = self.lib
        sig = {
            "lxa_init": (ctypes.c_int, [ctypes.POINTER(LxaConfig)]),
            "lxa_shutdown": (None, []),
            "lxa_get_pointer": (ctypes.c_bool, [ctypes.POINTER(LxaPointer)]),
            "lxa_get_look": (ctypes.c_char_p, [ctypes.POINTER(ctypes.c_char_p)]),
            "lxa_load_program": (ctypes.c_int, [ctypes.c_char_p, ctypes.c_char_p]),
            "lxa_set_program_stack": (None, [ctypes.c_uint32]),
            "lxa_set_program_priority": (None, [ctypes.c_int]),
            "lxa_add_assign": (ctypes.c_bool, [ctypes.c_char_p, ctypes.c_char_p]),
            "lxa_add_assign_path": (ctypes.c_bool, [ctypes.c_char_p, ctypes.c_char_p]),
            "lxa_add_drive": (ctypes.c_bool, [ctypes.c_char_p, ctypes.c_char_p]),
            "lxa_remove_drive": (ctypes.c_bool, [ctypes.c_char_p]),
            "lxa_set_volume_name": (ctypes.c_bool, [ctypes.c_char_p, ctypes.c_char_p]),
            "lxa_get_exception_log": (ctypes.c_int, [ctypes.c_void_p, ctypes.c_int]),
            "lxa_is_idle": (ctypes.c_bool, []),
            "lxa_is_deterministic": (ctypes.c_bool, []),
            "lxa_program_exited": (ctypes.c_bool, []),
            "lxa_program_loaded": (ctypes.c_bool, []),
            "lxa_wait_program_exit": (ctypes.c_bool, [ctypes.c_int]),
            "lxa_trace_start": (ctypes.c_bool, [ctypes.c_char_p, ctypes.c_char_p]),
            "lxa_trace_stop": (None, []),
            "lxa_run_cycles": (ctypes.c_int, [ctypes.c_int]),
            "lxa_run_frames": (ctypes.c_int, [ctypes.c_int]),
            "lxa_is_running": (ctypes.c_bool, []),
            "lxa_get_exit_code": (ctypes.c_int, []),
            "lxa_wait_windows": (ctypes.c_bool, [ctypes.c_int, ctypes.c_int]),
            "lxa_wait_window_drawn": (ctypes.c_bool, [ctypes.c_int, ctypes.c_int]),
            "lxa_wait_exit": (ctypes.c_bool, [ctypes.c_int]),
            "lxa_run_until_idle": (ctypes.c_int, [ctypes.c_int, ctypes.c_int]),
            "lxa_get_window_count": (ctypes.c_int, []),
            "lxa_get_window_info": (ctypes.c_bool, [ctypes.c_int, ctypes.POINTER(LxaWindowInfo)]),
            "lxa_inject_mouse": (ctypes.c_bool, [ctypes.c_int] * 4),
            "lxa_set_mouse_in_hardware": (None, [ctypes.c_bool]),
            "lxa_inject_mouse_click": (ctypes.c_bool, [ctypes.c_int] * 3),
            "lxa_inject_key": (ctypes.c_bool, [ctypes.c_int, ctypes.c_int, ctypes.c_bool]),
            "lxa_inject_keypress": (ctypes.c_bool, [ctypes.c_int, ctypes.c_int]),
            "lxa_inject_string": (ctypes.c_bool, [ctypes.c_char_p]),
            "lxa_type_string": (ctypes.c_bool, [ctypes.c_char_p]),
            "lxa_inject_drag_begin": (ctypes.c_bool, [ctypes.c_int] * 3),
            "lxa_inject_drag_step": (ctypes.c_bool, [ctypes.c_int] * 2),
            "lxa_inject_drag_end": (ctypes.c_bool, [ctypes.c_int] * 2),
            "lxa_get_active_window_index": (ctypes.c_int, []),
            "lxa_select_menu_path": (ctypes.c_bool, [ctypes.c_int, ctypes.c_char_p]),
            "lxa_get_output": (ctypes.c_int, [ctypes.c_char_p, ctypes.c_int]),
            "lxa_clear_output": (None, []),
            "lxa_dump_tree_json": (ctypes.c_int, [ctypes.c_char_p]),
            "lxa_capture_screen_indexed": (ctypes.c_bool, [ctypes.c_char_p]),
            "lxa_capture_window_indexed": (ctypes.c_bool, [ctypes.c_int, ctypes.c_char_p]),
            "lxa_text_log_start": (None, []),
            "lxa_text_log_stop": (None, []),
            "lxa_text_log_dump": (ctypes.c_int, [ctypes.c_char_p]),
            "lxa_get_unimplemented_log": (ctypes.c_int, [ctypes.POINTER(LxaUnimplemented), ctypes.c_int]),
            "lxa_get_emulated_cycles": (ctypes.c_uint64, []),
            "lxa_get_time_us": (ctypes.c_uint64, []),
            "lxa_peek32": (ctypes.c_uint32, [ctypes.c_uint32]),
            "lxa_get_dos_use": (ctypes.c_int, [ctypes.POINTER(ctypes.c_int)] * 2),
        }
        for name, (res, args) in sig.items():
            fn = getattr(L, name)
            fn.restype = res
            fn.argtypes = args

    def close(self):
        if self._open:
            self.lib.lxa_shutdown()
            self._open = False
            if not self._keep:
                shutil.rmtree(self._tmp, ignore_errors=True)

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    # -- environment -----------------------------------------------------------
    def assign(self, name, path):
        return self.lib.lxa_add_assign(name.encode(), path.encode())

    def assign_add(self, name, path):
        return self.lib.lxa_add_assign_path(name.encode(), path.encode())

    def install_prefs(self, path):
        """Copy a prefs file to ENV:Sys/ (applied by C:IPrefs when the next
        program is started)."""
        d = os.path.join(self._tmp, "RAM", "ENV", "Sys")
        os.makedirs(d, exist_ok=True)
        shutil.copy2(path, d)

    def screenmode_prefs(self, display_id, width, height, depth, control=1):
        """ENV:Sys and ENVARC:Sys screenmode.prefs (IFF FORM PREF, PRHD +
        SCRM) as the reference's tools/refsys/install_p96.py writes them:
        the Workbench opens in that mode when the next program starts."""
        prhd = struct.pack(">BBI", 0, 0, 0)
        scrm = struct.pack(">4IIHHHH", 0, 0, 0, 0, display_id, width, height, depth, control)
        body = b"PREF" + b"PRHD" + struct.pack(">I", len(prhd)) + prhd + b"\0" * (len(prhd) & 1) \
            + b"SCRM" + struct.pack(">I", len(scrm)) + scrm
        data = b"FORM" + struct.pack(">I", len(body)) + body
        for d in (os.path.join(self._tmp, "RAM", "ENV", "Sys"),
                  os.path.join(self._tmp, "SYS", "Prefs", "Env-Archive", "Sys")):
            os.makedirs(d, exist_ok=True)
            with open(os.path.join(d, "screenmode.prefs"), "wb") as f:
                f.write(data)

    def trace_start(self, spec, path):
        """Relay trace (Phase 233): spec "graphics.library:-60,-66;dos.library:*"."""
        return self.lib.lxa_trace_start(spec.encode(), path.encode())

    def trace_stop(self):
        self.lib.lxa_trace_stop()

    def drive(self, name, path, volume=None):
        """A drive; `volume` names the volume in it (without: like the drive)."""
        return self.lib.lxa_add_drive(name.encode(), path.encode()) \
            and self.lib.lxa_set_volume_name(name.encode(), volume.encode() if volume else None)

    # -- execution -------------------------------------------------------------
    def run(self, program, args="", stack=0, priority=None):
        self.lib.lxa_set_program_stack(stack)
        self.lib.lxa_set_program_priority(PROGRAM_PRIORITY if priority is None else priority)
        if self.lib.lxa_load_program(program.encode(), args.encode()) != 0:
            raise RuntimeError("cannot load %s" % program)

    def frames(self, n):
        return self.lib.lxa_run_frames(n)

    def running(self):
        return self.lib.lxa_is_running()

    def exit_code(self):
        return self.lib.lxa_get_exit_code()

    def wait_windows(self, count=1, timeout_ms=10000):
        return self.lib.lxa_wait_windows(count, timeout_ms)

    def wait_pixel(self, x, y, pen, timeout_ms=10000, hold=1):
        """Like lxaprobe WAIT_PIXEL: until the front screen has had `pen` at
        (x, y) for `hold` frames in a row, checked once per frame."""
        start = self.lib.lxa_get_time_us()
        p = ctypes.c_int()
        seen = 0
        while self.lib.lxa_get_time_us() - start < timeout_ms * 1000:
            self.lib.lxa_flush_display()
            seen = seen + 1 if self.lib.lxa_read_pixel(x, y, ctypes.byref(p)) and p.value == pen else 0
            if seen >= hold:
                return True
            if not self.running():
                break
            self.frames(1)
        return False

    def wait_window_title(self, substr, timeout_ms=10000):
        """Like lxaprobe WAIT_WINDOW: index of the first window whose title
        contains substr, or -1."""
        start = self.lib.lxa_get_time_us()
        polls = 0
        if substr == "*":       # any window of the program, also untitled
            while self.lib.lxa_get_time_us() - start < timeout_ms * 1000:
                if self.lib.lxa_get_window_count() > 0:
                    return 0
                if not self.running():
                    break
                self.frames(1)
            return 0 if self.lib.lxa_get_window_count() > 0 else -1
        while self.lib.lxa_get_time_us() - start < timeout_ms * 1000:
            for i in range(self.lib.lxa_get_window_count()):
                info = LxaWindowInfo()
                if self.lib.lxa_get_window_info(i, ctypes.byref(info)) and substr.encode() in info.title:
                    return i
            # also search the Intuition tree, as lxaprobe's WAIT_WINDOW does
            # (e.g. windows liblxa does not track)
            if polls % 5 == 0 and self._tree_has_title(substr):
                return 0
            polls += 1
            if not self.running():
                break
            self.frames(2)
        return 0 if self._tree_has_title(substr) else -1

    def _tree_has_title(self, substr):
        import json
        import tempfile
        fd, p = tempfile.mkstemp(suffix=".json", prefix="pylxa-tree-")
        os.close(fd)
        try:
            self.dump_tree(p)
            with open(p, encoding="utf-8", errors="replace") as f:
                tree = json.load(f)
        except (RuntimeError, OSError, ValueError):
            return False
        finally:
            os.unlink(p)
        return any(substr in (w.get("title") or "") for s in tree.get("screens", []) for w in s.get("windows", [])
                   if w.get("title") is not None)

    def wait_idle(self, iterations=50, timeout_ms=10000):
        """Run until every task waits (like lxaprobe WAIT_IDLE), at most
        timeout_ms of emulated time; a program that draws for longer than
        one batch of `iterations` slices is waited for, not cut short.
        With `wall_clock` it runs 5 frames, whatever the program does."""
        if self.wall_clock:
            # lxa_run_until_idle() adds vertical blanks, and a frame mostly ends
            # within an interrupt here, when lxa_is_idle() says no
            self.frames(5)
            return
        start = self.lib.lxa_get_time_us()
        while True:
            n = self.lib.lxa_run_until_idle(iterations, 100000)
            if n < iterations or self.lib.lxa_get_time_us() - start >= timeout_ms * 1000:
                return

    def wait_settled(self, timeout_ms=10000, frames=5):
        """The scenario step `wait_idle`, by the rule of lxaprobe's WAIT_IDLE:
        every task waits for `frames` frames in a row.  A program that opens
        its window pauses for a moment now and then."""
        start = self.lib.lxa_get_time_us()
        stable = 0
        while stable < frames and self.lib.lxa_get_time_us() - start < timeout_ms * 1000:
            if self.lib.lxa_run_frames(1):
                return      # the emulator has stopped: no time passes any more
            stable = stable + 1 if self.lib.lxa_is_idle() else 0

    def program_exited(self):
        """the launched program returned (its other tasks may still run)"""
        return self.lib.lxa_program_exited()

    def program_loaded(self):
        """the launched program was loaded and is about to start (where the
        reference agent's RUN returns)"""
        return self.lib.lxa_program_loaded()

    def wait_program_exit(self, timeout_ms=5000):
        return self.lib.lxa_wait_program_exit(timeout_ms)

    def wait_exit(self, timeout_ms=5000):
        return self.lib.lxa_wait_exit(timeout_ms)

    # -- input -------------------------------------------------------------
    def click(self, x, y, button=MOUSE_LEFT, qualifier=0):
        """`qualifier`: its keys (Shift for 1) are held down during the click."""
        bits = [n for n in range(8) if qualifier & 1 << n]
        held = 0
        for n in bits:
            held |= 1 << n
            self.lib.lxa_inject_key(0x60 + n, held, True)
        if self.wall_clock:     # lxa_inject_mouse_click() adds vertical blanks
            done = self.hold_button(x, y, button, 2)
            self.frames(2)
        else:
            done = self.lib.lxa_inject_mouse_click(x, y, button)
        for n in bits:
            held &= ~(1 << n)
            self.lib.lxa_inject_key(0x60 + n, held, False)
        return done

    def key(self, rawkey, qualifier=0):
        return self.lib.lxa_inject_keypress(rawkey, qualifier)

    def hold_key(self, rawkey, frames):
        self.lib.lxa_inject_key(rawkey, 0, True)
        self.frames(frames)
        self.lib.lxa_inject_key(rawkey, 0, False)

    def mouse_in_hardware(self, on):
        """Whether programs that read the mouse from the hardware see it, too."""
        self.lib.lxa_set_mouse_in_hardware(on)

    def hold_button(self, x, y, button, frames):
        self.lib.lxa_inject_mouse(x, y, 0, 2)
        self.frames(2)
        self.lib.lxa_inject_mouse(x, y, button, 1)
        self.frames(frames)
        return self.lib.lxa_inject_mouse(x, y, 0, 1)

    def type(self, text, burst=False):
        """A key every 5 frames, like lxaprobe's TYPE; `burst`: as fast as the
        program takes them."""
        send = self.lib.lxa_inject_string if burst else self.lib.lxa_type_string
        return send(text.encode("latin-1"))

    def menu(self, path, window=None):
        """Select an entry of the window's menus; None: of the active window."""
        if window is None:
            window = self.lib.lxa_get_active_window_index()
        return self.lib.lxa_select_menu_path(window, path.encode("latin-1"))

    def drag(self, points, button=MOUSE_RIGHT):
        (x0, y0), rest = points[0], points[1:]
        self.lib.lxa_inject_drag_begin(x0, y0, button)
        for x, y in rest[:-1]:
            self.lib.lxa_inject_drag_step(x, y)
        x1, y1 = rest[-1] if rest else (x0, y0)
        return self.lib.lxa_inject_drag_end(x1, y1)

    # -- observation ---------------------------------------------------------
    def dos_use(self):
        """(locks, files) that are open"""
        locks, files = ctypes.c_int(), ctypes.c_int()
        self.lib.lxa_get_dos_use(ctypes.byref(locks), ctypes.byref(files))
        return locks.value, files.value

    def free_memory(self):
        """what AvailMem(MEMF_ANY) says"""
        peek = self.lib.lxa_peek32
        node, total = peek(peek(4) + 322), 0        # ExecBase.MemList
        while peek(node):
            total += peek(node + 28)                # mh_Free
            node = peek(node)
        return total

    def output(self):
        buf = ctypes.create_string_buffer(1 << 20)
        n = self.lib.lxa_get_output(buf, len(buf))
        # binary-safe: programs may print NUL bytes (buf.value stops there)
        return buf.raw[:max(0, n)].decode("latin-1")

    def clear_output(self):
        self.lib.lxa_clear_output()

    def dump_tree(self, path):
        if self.lib.lxa_dump_tree_json(path.encode()) != 0:
            raise RuntimeError("lxa_dump_tree_json failed")

    def snap(self, path, window=None):
        ok = (self.lib.lxa_capture_screen_indexed(path.encode()) if window is None
              else self.lib.lxa_capture_window_indexed(window, path.encode()))
        if not ok:
            raise RuntimeError("indexed capture failed")

    def pointer(self):
        """The mouse pointer that Intuition shows (LxaPointer), None without a screen.
        Pictures do not have it."""
        p = LxaPointer()
        return p if self.lib.lxa_get_pointer(ctypes.byref(p)) else None

    def text_start(self):
        self.lib.lxa_text_log_start()

    def text_stop(self):
        self.lib.lxa_text_log_stop()

    def text_dump(self, path):
        return self.lib.lxa_text_log_dump(path.encode())

    def exceptions(self):
        """CPU exceptions raised by emulated tasks (Phase 232)"""
        n = self.lib.lxa_get_exception_log(None, 0)
        arr = (LxaException * max(n, 1))()
        n = self.lib.lxa_get_exception_log(arr, n)
        return [{"vector": e.vector, "pc": e.pc, "task": e.task.decode("latin-1"), "count": e.count}
                for e in arr[:n]]

    def unimplemented(self):
        n = self.lib.lxa_get_unimplemented_log(None, 0)
        arr = (LxaUnimplemented * max(n, 1))()
        n = self.lib.lxa_get_unimplemented_log(arr, n)
        return [{"lib": e.lib.decode(), "function": e.function.decode(), "detail": e.detail.decode(),
                 "first_task": e.first_task.decode(), "count": e.count} for e in arr[:n]]
