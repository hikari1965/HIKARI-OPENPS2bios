#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - copy one file out of an ISO 9660 image.
# Used for local experiments with your own disc images; never commit the output.
#
# Usage: iso_extract.py IMAGE.iso PATH OUT   (e.g. SLUS_202.28 or
#        IOPMODULES/IOPRP242.IMG)

import struct
import sys

SECTOR = 2048


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__ or "usage: iso_extract.py IMAGE NAME OUT")
    image, want, out = sys.argv[1], sys.argv[2].upper(), sys.argv[3]
    with open(image, "rb") as f:
        def read(lba, count=1):
            f.seek(lba * SECTOR)
            return f.read(SECTOR * count)

        def find(lba, size, name):
            d = read(lba, (size + SECTOR - 1) // SECTOR)
            o = 0
            while o < len(d):
                length = d[o]
                if length == 0:  # records never cross sectors: skip the padding
                    o = (o // SECTOR + 1) * SECTOR
                    continue
                rec = d[o + 33:o + 33 + d[o + 32]].decode("ascii", "replace")
                if rec.split(";")[0].upper() == name:
                    return struct.unpack_from("<I", d, o + 2)[0], struct.unpack_from("<I", d, o + 10)[0], rec
                o += length
            return None

        root = read(16)[156:156 + 34]  # primary volume descriptor: root record
        lba, size = struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0]
        rec = None
        for part in want.split("/"):
            rec = find(lba, size, part)
            if not rec:
                sys.exit(f"{want} not found")
            lba, size = rec[0], rec[1]
        f.seek(lba * SECTOR)
        with open(out, "wb") as w:
            w.write(f.read(size))
        print(f"{want} {size} bytes -> {out}")
        return


if __name__ == "__main__":
    main()
