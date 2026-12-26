"""A GTK program that copies, for test_clipboard.py: one command per line on
stdin, "ok" when it has been obeyed.

    copy TEXT           into the clipboard
    busy SECONDS TEXT   does nothing else for a while, then copies TEXT
    freeze SECONDS TEXT copies TEXT, and at once does nothing for a while
    flood SECONDS TEXT  copies TEXT, again and again

With the argument "window" it has a window, and says "ok" when that is shown.
"""
import sys
import time

import gi

gi.require_version("Gdk", "3.0")
gi.require_version("Gtk", "3.0")
from gi.repository import Gdk, GLib, Gtk  # noqa: E402

clipboard = Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD)


def obey(_channel, _condition):
    command, _, rest = sys.stdin.readline().rstrip("\n").partition(" ")
    if not command:
        Gtk.main_quit()
    if command != "copy":
        seconds, _, rest = rest.partition(" ")
    if command in ("busy", "flood"):
        print("ok", flush=True)
    if command == "busy":
        time.sleep(float(seconds))
    if command == "flood":
        end = time.monotonic() + float(seconds)
        while time.monotonic() < end:
            clipboard.set_text(rest, -1)
            Gdk.Display.get_default().sync()
    if rest:
        clipboard.set_text(rest, -1)
    if command not in ("busy", "flood"):
        Gdk.Display.get_default().sync()
        print("ok", flush=True)
    if command == "freeze":
        time.sleep(float(seconds))
    return True


if sys.argv[1:] == ["window"]:
    window = Gtk.Window(title="gtk_owner")
    window.connect("map-event", lambda *_: print("ok", flush=True))
    window.show()
GLib.io_add_watch(0, GLib.IO_IN | GLib.IO_HUP, obey)
Gtk.main()
