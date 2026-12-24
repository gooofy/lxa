#!/usr/bin/env python3
"""Print how many bytes of the ROM image are free (Phase 281).

    tools/rom_room.py <lxa.rom.bin> [--size 524288] [--min BYTES]

The build prints it every time (target rom-room); with --min it fails when
less is free (ctest rom_room_check, 16 KB).  The last 20 bytes of the image
are the trailer that src/rom/romfinish.py writes.
"""
import argparse
import os
import sys

TRAILER = 20


def free_bytes(path, size):
    return size - TRAILER - os.path.getsize(path)


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("rom_bin")
    ap.add_argument("--size", type=int, default=512 * 1024)
    ap.add_argument("--min", type=int, default=0)
    a = ap.parse_args(argv)
    free = free_bytes(a.rom_bin, a.size)
    print("ROM: %d of %d bytes free (%.1f KB)" % (free, a.size, free / 1024))
    if free < a.min:
        print("FAIL: fewer than %d bytes free. Libraries that AmigaOS 3.1 loads from LIBS: belong on disk "
              "(add_disk_library() in sys/CMakeLists.txt)." % a.min)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
