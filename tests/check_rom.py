#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - check a ROM image the way emulators detect a BIOS.
#
# PCSX2 accepts a file of 4-8 MiB whose ROMDIR (found by scanning for the
# first 16-byte-aligned "RESET" entry) lists RESET and ROMVER; ROMVER gives
# the version and region it shows. Exit status is non-zero on failure.

import struct
import sys

REGIONS = {"J": "Japan", "A": "USA", "E": "Europe", "H": "Asia", "C": "China",
           "T": "T10K", "X": "Test", "P": "Free"}


def fail(msg):
    print(f"FAIL: {msg}")
    sys.exit(1)


def main(path):
    data = open(path, "rb").read()
    if not 4 << 20 <= len(data) <= 8 << 20:
        fail(f"size {len(data)} is outside 4-8 MiB")

    start = next((o for o in range(0, min(len(data), 1 << 20), 16)
                  if data[o:o + 6] == b"RESET\0"), None)
    if start is None:
        fail("no RESET entry")

    files, offset, o = {}, 0, start
    while data[o] != 0:
        name, ext, size = struct.unpack_from("<10sHI", data, o)
        name = name.rstrip(b"\0").decode("ascii")
        files[name] = (offset, size)
        offset += (size + 15) & ~15
        o += 16
    if offset > len(data):
        fail("ROMDIR describes more data than the image holds")

    if files["RESET"][1] == 0 or (files["RESET"][1] + 15) & ~15 != start:
        fail("ROMDIR does not start right after the RESET data")
    for need in ("RESET", "ROMDIR", "ROMVER"):
        if need not in files:
            fail(f"ROMDIR has no {need}")
    if files["ROMDIR"][0] != start:
        fail("ROMDIR entry does not point at the directory itself")

    off, size = files["ROMVER"]
    romver = data[off:off + 14].decode("ascii", "replace")
    major, minor = int(romver[0:2]), int(romver[2:4])
    region = REGIONS.get(romver[4], f"unknown '{romver[4]}'")
    print(f"ROMVER {romver}: v{major}.{minor:02d}, region {region}, "
          f"type {romver[5]}, date {romver[6:10]}-{romver[10:12]}-{romver[12:14]}")
    for name, (off, size) in files.items():
        print(f"  {name:<10} offset 0x{off:06x} size {size}")
    print("OK")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "build/hikari-bios.bin")
