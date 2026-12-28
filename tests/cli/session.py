"""session.py COMMAND...: runs a test in front of a stand-in for the user's
session and fails if a program connects to it, whatever way it got there.  The
stand-in listens where the environment says that the session bus, the X server,
the compositor and the sound servers are; it answers nobody.  ctest starts the
tests with it, so not even a test that forgets hostenv.py reaches the user."""

import os
import socket
import struct
import subprocess
import sys
import tempfile
import threading

import guard
import hostenv


class Session:
    def __init__(self, runtime):
        self.guests = []                # who has connected to what
        display = socket.socket()
        display.bind(("127.0.0.1", 0))  # Linux takes one far above 6000, display 0
        self.sockets = [self.listen("the X server", display)]
        os.mkdir(os.path.join(runtime, "pulse"))
        for name in ("bus", "wayland-0", "pipewire-0", "pulse/native"):
            s = socket.socket(socket.AF_UNIX)
            s.bind(os.path.join(runtime, name))
            self.sockets.append(self.listen(name, s))
        self.env = {**{k: v for k, v in os.environ.items() if k not in hostenv.SESSION + ("GIO_USE_VFS",)},
                    "DISPLAY": "127.0.0.1:%d" % (display.getsockname()[1] - 6000), "WAYLAND_DISPLAY": "wayland-0",
                    "DBUS_SESSION_BUS_ADDRESS": "unix:path=%s/bus" % runtime, "XDG_RUNTIME_DIR": runtime}

    def listen(self, name, s):
        s.listen(64)
        threading.Thread(target=self.receive, args=(name, s), daemon=True).start()
        return s

    def receive(self, name, s):
        while True:
            try:
                guest = s.accept()[0]
            except OSError:             # closed
                return
            who = "a program"
            if s.family == socket.AF_UNIX and hasattr(socket, "SO_PEERCRED"):
                pid = struct.unpack("3i", guest.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))[0]
                try:
                    with open("/proc/%d/cmdline" % pid) as f:
                        who = " ".join(f.read().replace("\0", " ").split())[:200]
                except OSError:
                    pass
            self.guests.append("%s: %s" % (name, who))
            guest.close()


def main():
    # a short path: the name of a socket has at most 107 bytes
    with tempfile.TemporaryDirectory(prefix="lxa-session-", dir="/tmp") as runtime:
        guard.watch(runtime)            # ctest kills a test that takes too long
        session = Session(runtime)
        test = subprocess.Popen(sys.argv[1:], env=session.env)
        guard.watch(test.pid)
        code = test.wait()
        for guest in session.guests:
            print("session.py: connected to the user's session, " + guest, file=sys.stderr)
    sys.exit(1 if session.guests else code if code >= 0 else 128 - code)


if __name__ == "__main__":
    main()
