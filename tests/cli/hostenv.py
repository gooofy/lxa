"""The environment of the host programs that tests start: a home of its own, and
no way to the session of the user who runs the tests.

A GTK program with a temporary HOME but the user's session bus makes the user's
gvfsd-metadata open files in that home, which it never closes; after some
hundred tests it has no descriptors left, and the user's file managers hang."""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "tools"))

# the user's displays, and services that have an address of their own
SESSION = ("DISPLAY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "XAUTHORITY", "NIRI_SOCKET", "SWAYSOCK", "AT_SPI_BUS_ADDRESS",
           "DBUS_STARTER_ADDRESS", "DBUS_STARTER_BUS_TYPE", "PULSE_SERVER", "PIPEWIRE_REMOTE",
           "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME")


def cut(runtime):
    """the variables that lead to a session, leading nowhere; `runtime` is a
    directory of the test's own.  An unset address would not do: GLib and
    libdbus then look for $XDG_RUNTIME_DIR/bus, and libdbus starts a bus."""
    os.makedirs(runtime, mode=0o700, exist_ok=True)
    return {"DBUS_SESSION_BUS_ADDRESS": "disabled:", "XDG_RUNTIME_DIR": runtime, "GIO_USE_VFS": "local",
            "GVFS_DISABLE_FUSE": "1", "NO_AT_BRIDGE": "1"}


def private(home, **more):
    """the environment, without the user's settings of lxa and SDL, but with the
    look of the tests (LXA_TEST_LOOK).  Temporary files are in the home, too: an lxa
    that is killed cannot remove its RAM:."""
    from rdd.pylxa import own_look
    env = {k: v for k, v in os.environ.items()
           if k == "LXA_ROM_COVERAGE" or not k.startswith(("LXA_", "SDL_")) and k not in SESSION}
    temp = os.path.join(home, "tmp")
    os.makedirs(temp, exist_ok=True)
    return {**env, **cut(os.path.join(home, "run")), "HOME": home, "TMPDIR": temp, "LXA_LOOK": own_look(), **more}
