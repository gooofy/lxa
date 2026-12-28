"""Programs that tests start do not reach the session of the user who runs them.
A private bus stands in for the user's."""

import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import guard
import hostenv
import test_cli
import test_clipboard

HERE = os.path.dirname(os.path.abspath(__file__))
TESTS = os.path.dirname(HERE)

# what a GTK program does: GLib's bus, and its files through the user's gvfsd
GLIB = ("from gi.repository import Gio\n"
        "print(type(Gio.Vfs.get_default()).__name__)\n"
        "try:\n"
        "    Gio.bus_get_sync(Gio.BusType.SESSION)\n"
        "    print('bus')\n"
        "except Exception as e:\n"
        "    print('no bus')\n")


def has_gio():
    return subprocess.run([sys.executable, "-c", "from gi.repository import Gio"], capture_output=True,
                          env={**os.environ, "GIO_USE_VFS": "local"}).returncode == 0


class HostEnvTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="test-hostenv-")
        self.addCleanup(shutil.rmtree, self.dir)
        guard.watch(self.dir)

    @unittest.skipUnless(shutil.which("dbus-daemon") and shutil.which("dbus-send"), "needs dbus-daemon and dbus-send")
    def test_no_way_to_the_bus(self):
        user = os.path.join(self.dir, "user")
        os.mkdir(user, 0o700)
        address = "unix:path=%s/bus" % user
        config = os.path.join(self.dir, "bus.conf")
        with open(config, "w") as f:            # it starts no services
            f.write("<busconfig><type>session</type><listen>%s</listen><policy context='default'>"
                    "<allow send_destination='*' eavesdrop='true'/><allow eavesdrop='true'/><allow own='*'/>"
                    "</policy></busconfig>" % address)
        bus = subprocess.Popen(["dbus-daemon", "--config-file=" + config, "--nofork", "--print-address"],
                               stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        guard.watch(bus.pid)
        self.addCleanup(bus.stdout.close)
        self.addCleanup(bus.wait, 20)
        self.addCleanup(bus.kill)
        self.assertTrue(bus.stdout.readline())

        def reached(env):
            """by libdbus, by GLib"""
            r = [subprocess.run(["dbus-send", "--session", "--print-reply", "--dest=org.freedesktop.DBus", "/",
                                 "org.freedesktop.DBus.ListNames"], env=env, capture_output=True, timeout=20).returncode == 0]
            if has_gio():
                r.append(subprocess.run([sys.executable, "-c", GLIB], env=env, capture_output=True, text=True,
                                        timeout=20).stdout.split("\n")[1] == "bus")
            return set(r)
        for name in ("DBUS_SESSION_BUS_ADDRESS", "XDG_RUNTIME_DIR"):    # each of them leads there
            session = {"DBUS_SESSION_BUS_ADDRESS": address, "XDG_RUNTIME_DIR": user}
            with mock.patch.dict(os.environ, {**session, "GIO_USE_VFS": "local"}):
                if name == "XDG_RUNTIME_DIR":
                    del os.environ["DBUS_SESSION_BUS_ADDRESS"]
                self.assertEqual(reached(dict(os.environ)), {True}, name)
                self.assertEqual(reached(hostenv.private(self.dir)), {False}, name)

    def test_what_the_tests_hand_on(self):
        """nothing of the session is left, neither the address nor a name for it"""
        user = {**dict.fromkeys(hostenv.SESSION, "/users/own"), "DBUS_SESSION_BUS_ADDRESS": "unix:path=/users/own/bus",
                "XDG_RUNTIME_DIR": "/users/own", "GIO_USE_VFS": "gvfs"}
        for case in (test_cli.CliTest, test_clipboard.Base):    # test_keyboard's and test_present's are of Base
            with mock.patch.dict(os.environ, user), mock.patch.object(subprocess, "run"):
                self.addCleanup(case.doClassCleanups)
                case.setUpClass()
            self.assertEqual([k for k, v in case.env.items() if "/users/own" in v], [])
            self.assertEqual((case.env["DBUS_SESSION_BUS_ADDRESS"], case.env["GIO_USE_VFS"]), ("disabled:", "local"))
            self.assertTrue(case.env["XDG_RUNTIME_DIR"].startswith(case.home + "/"))
            self.assertEqual(os.stat(case.env["XDG_RUNTIME_DIR"]).st_mode & 0o777, 0o700)

    def test_nobody_builds_one_of_his_own(self):
        """a home of the test's own comes with hostenv's environment"""
        for path in glob.glob(os.path.join(TESTS, "cli", "*.py")) + glob.glob(os.path.join(TESTS, "rdd", "*.py")):
            with open(path) as f:
                text = f.read()
            if os.path.basename(path) != "hostenv.py":
                self.assertIsNone(re.search(r"(?<!patch\.)dict\(os\.environ, HOME=|os\.environ\.items\(\)", text), path)


if __name__ == "__main__":
    unittest.main()
