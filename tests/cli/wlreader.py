"""A Wayland client that asks for the clipboard and reads the answers when the
test wants it, for test_clipboard.py: as many at once as it likes, without a
window (wlr-data-control)."""

import os
import socket
import struct


def string(text):
    data = text.encode() + b"\0"
    return struct.pack("I", len(data)) + data + b"\0" * (-len(data) % 4)


class Reader:
    REGISTRY, SEAT, MANAGER, DEVICE, SYNC = 2, 3, 4, 5, 6       # objects; 1 is the display

    def __init__(self, path):
        self.socket = socket.socket(socket.AF_UNIX)
        self.socket.settimeout(10)
        self.socket.connect(path)
        self.data = b""
        self.offer = None
        self.request(1, 1, struct.pack("I", self.REGISTRY))
        names = {}
        while not {"wl_seat", "zwlr_data_control_manager_v1"} <= names.keys():
            thing, number, args = self.event()
            if (thing, number) == (self.REGISTRY, 0):
                name, size = struct.unpack_from("II", args)
                names[args[8:8 + size - 1].decode()] = name
        for interface, thing in ("wl_seat", self.SEAT), ("zwlr_data_control_manager_v1", self.MANAGER):
            self.request(self.REGISTRY, 0, struct.pack("I", names[interface]) + string(interface) +
                         struct.pack("II", 1, thing))
        self.request(self.MANAGER, 1, struct.pack("II", self.DEVICE, self.SEAT))
        self.request(1, 0, struct.pack("I", self.SYNC))
        while (event := self.event())[0] != self.SYNC:
            if event[:2] == (self.DEVICE, 1):                   # selection
                self.offer = struct.unpack("I", event[2])[0]

    def request(self, thing, number, args, fds=()):
        socket.send_fds(self.socket, [struct.pack("II", thing, 8 + len(args) << 16 | number) + args], fds)

    def event(self):
        while len(self.data) < 8 or len(self.data) < struct.unpack_from("I", self.data, 4)[0] >> 16:
            more = self.socket.recv(65536)
            if not more:
                raise EOFError("the compositor has closed the connection")
            self.data += more
        thing, what = struct.unpack_from("II", self.data)
        args, self.data = self.data[8:what >> 16], self.data[what >> 16:]
        if thing == 1 and what & 0xffff == 0:
            raise RuntimeError("the compositor says: %r" % args)
        return thing, what & 0xffff, args

    def ask(self, kind):
        """a file with the answer"""
        read, write = os.pipe()
        self.request(self.offer, 0, string(kind), [write])
        os.close(write)
        return open(read, "rb")

    def close(self):
        self.socket.close()
