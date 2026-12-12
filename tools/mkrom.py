#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - ROM image packer.
#
# Builds a PS2 boot ROM image: a RESET file at offset 0, followed by a
# ROMDIR directory, an EXTINFO file and any number of named files.
#
# Format (public sources: ps2tek BIOS pages, PS2 dev wiki "Bios",
# Linux MIPS rom0 driver patch):
#   ROMDIR is an array of 16-byte entries:
#     char     name[10]   NUL-padded file name
#     uint16   ext_size   bytes this file owns inside EXTINFO
#     uint32   size       file size in bytes
#   terminated by an all-zero entry. File data is laid out in entry order,
#   each file starting on a 16-byte boundary. RESET is the first file, so the
#   ROMDIR entry list begins right after the RESET data.
#
# Usage:
#   mkrom.py --out rom.bin --size 4M --romver 0010AC20261211 \
#            --reset build/reset.bin --file EEKERNEL=build/eekernel.bin ...

import argparse
import struct
import sys

ALIGN = 16
ENTRY = struct.Struct("<10sHI")


def align(n: int) -> int:
    return (n + ALIGN - 1) & ~(ALIGN - 1)


def parse_size(text: str) -> int:
    text = text.strip().upper()
    mult = 1
    if text.endswith("M"):
        mult, text = 1024 * 1024, text[:-1]
    elif text.endswith("K"):
        mult, text = 1024, text[:-1]
    return int(text, 0) * mult


def check_name(name: str) -> bytes:
    raw = name.encode("ascii")
    if not 1 <= len(raw) <= 9:
        sys.exit(f"mkrom: file name '{name}' must be 1-9 characters")
    return raw


def check_romver(text: str) -> bytes:
    # VVVV  version digits (major, minor)
    # R     region letter: J, A, E, H, C, T, X, P ...
    # T     console type: C (retail) or D (devkit)
    # YYYYMMDD build date
    if len(text) != 14 or not text[:4].isdigit() or not text[6:].isdigit():
        sys.exit(f"mkrom: ROMVER '{text}' must look like 0010AC20261211")
    return text.encode("ascii") + b"\n"


def build(args) -> bytes:
    files = []  # (name, data)
    with open(args.reset, "rb") as f:
        files.append((b"RESET", f.read()))

    extra = []
    for spec in args.file:
        if "=" not in spec:
            sys.exit(f"mkrom: --file expects NAME=path, got '{spec}'")
        name, path = spec.split("=", 1)
        with open(path, "rb") as f:
            extra.append((check_name(name), f.read()))

    romver = (b"ROMVER", check_romver(args.romver))
    names = [b"RESET", b"ROMDIR", b"EXTINFO", b"ROMVER"] + [n for n, _ in extra]
    if len(set(names)) != len(names):
        sys.exit("mkrom: duplicate file names")

    # ROMDIR holds one entry per file plus the terminator.
    romdir_size = (len(names) + 1) * ENTRY.size
    extinfo = b""  # No per-file extended info yet.

    files.append((b"ROMDIR", None))  # filled in below
    files.append((b"EXTINFO", extinfo))
    files.append(romver)
    files.extend(extra)

    entries = b""
    for name, data in files:
        size = romdir_size if data is None else len(data)
        entries += ENTRY.pack(name, 0, size)
    entries += bytes(ENTRY.size)
    assert len(entries) == romdir_size

    image = bytearray()
    for name, data in files:
        if data is None:
            data = entries
        image += data
        image += bytes(align(len(image)) - len(image))

    # Emulators find ROMDIR by scanning for the first 16-byte-aligned
    # "RESET" name (PCSX2 does). Make sure nothing in RESET looks like one.
    romdir_off = align(len(files[0][1]))
    for off in range(0, romdir_off, ALIGN):
        if image[off:off + 6] == b"RESET\0":
            sys.exit(f"mkrom: RESET data contains a 'RESET' string at 0x{off:x}; "
                     "emulators would misread ROMDIR")

    if len(image) > args.size:
        sys.exit(f"mkrom: contents ({len(image)} bytes) exceed ROM size {args.size}")
    image += bytes(args.size - len(image))
    return bytes(image)


def main() -> None:
    ap = argparse.ArgumentParser(description="Pack a HIKARI BIOS ROM image")
    ap.add_argument("--out", required=True)
    ap.add_argument("--size", type=parse_size, default=parse_size("4M"))
    ap.add_argument("--romver", required=True)
    ap.add_argument("--reset", required=True)
    ap.add_argument("--file", action="append", default=[])
    args = ap.parse_args()
    image = build(args)
    with open(args.out, "wb") as f:
        f.write(image)


if __name__ == "__main__":
    main()
