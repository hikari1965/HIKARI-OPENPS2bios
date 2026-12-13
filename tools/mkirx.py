#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - make an IOP module (IRX) from a relocatable MIPS ELF object
# (the output of `ld.lld -r`), for our own test modules.
#
# IRX layout (as our loader in src/iop/loadcore.c reads it; format facts
# from ps2sdk's open loadcore): ELF type 0xFF80, machine 8, two program
# headers: [0] type 0x70000080 -> the iopmod record (module id address,
# entry, gp, text/data/bss sizes, version, name), [1] PT_LOAD at address 0.
# Relocations are SHT_REL entries (offset, type) relative to address 0 that
# the loader applies for the real load address: R_MIPS_32, R_MIPS_26, and
# HI16 immediately followed by the LO16 that completes it.
#
# The compiler may share one LO16 between several HI16s. Each HI16 is then
# written as HI16 + an R_MIPS_NONE entry at the shared LO16 (the loader
# reads the low half from the next entry's address and ignores NONE), and
# the LO16 itself comes once, after all its HI16s.
#
# Usage: mkirx.py in.o out.irx --name NAME --version 0x0101

import argparse
import struct
import sys

SHT_PROGBITS, SHT_SYMTAB, SHT_NOBITS, SHT_REL = 1, 2, 8, 9
SHF_ALLOC, SHF_EXECINSTR = 2, 4
R_NONE, R_32, R_26, R_HI16, R_LO16, R_PC16 = 0, 2, 4, 5, 6, 10
SHN_UNDEF, SHN_ABS = 0, 0xFFF1


def s16(v):
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("input")
    ap.add_argument("output")
    ap.add_argument("--name", required=True)
    ap.add_argument("--version", default="0x0101")
    args = ap.parse_args()
    d = open(args.input, "rb").read()
    if d[:4] != b"\x7fELF" or d[4] != 1 or d[5] != 1:
        sys.exit("mkirx: not a 32-bit little-endian ELF")
    etype, machine = struct.unpack_from("<HH", d, 16)
    shoff = struct.unpack_from("<I", d, 32)[0]
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", d, 46)
    if etype != 1 or machine != 8:
        sys.exit("mkirx: expected a relocatable MIPS object")
    sh = [struct.unpack_from("<10I", d, shoff + i * shentsize) for i in range(shnum)]
    strtab = sh[shstrndx]

    def secname(i):
        o = strtab[4] + sh[i][0]
        return d[o:d.index(b"\0", o)].decode()

    # Lay out text, then data (incl. read-only data), then bss.
    base = {}
    groups = {"text": [], "data": [], "bss": []}
    for i, s in enumerate(sh):
        name, typ, flags = s[0], s[1], s[2]
        if not flags & SHF_ALLOC or s[5] == 0:
            continue
        if typ == SHT_PROGBITS:
            groups["text" if flags & SHF_EXECINSTR else "data"].append(i)
        elif typ == SHT_NOBITS:
            groups["bss"].append(i)
    image = bytearray()
    sizes = {}
    for g in ("text", "data", "bss"):
        start = len(image) if g != "bss" else None
        if g == "bss":
            bss_start = (len(image) + 15) & ~15
            pos = bss_start
            for i in groups[g]:
                al = max(sh[i][8], 1)
                pos = (pos + al - 1) // al * al
                base[i] = pos
                pos += sh[i][5]
            sizes["bss"] = pos - bss_start
            break
        image += b"\0" * ((-len(image)) % 16)
        start = len(image)
        for i in groups[g]:
            al = max(sh[i][8], 1)
            image += b"\0" * ((-len(image)) % al)
            base[i] = len(image)
            image += d[sh[i][4]:sh[i][4] + sh[i][5]]
        sizes[g] = len(image) - start
    # bss must start where data ends (the loader zeroes memsz - filesz).
    pad = bss_start - len(image)
    image += b"\0" * pad
    sizes["data"] += pad

    symtab = next(s for s in sh if s[1] == SHT_SYMTAB)
    symstr = sh[symtab[6]]
    syms = []
    for j in range(symtab[5] // 16):
        st_name, value, size, info, other, shndx = struct.unpack_from("<IIIBBH", d, symtab[4] + j * 16)
        o = symstr[4] + st_name
        name = d[o:d.index(b"\0", o)].decode()
        syms.append((name, value, shndx, info))

    def symval(j):
        name, value, shndx, info = syms[j]
        if shndx == SHN_ABS:
            return value, False
        if shndx == SHN_UNDEF:
            if info >> 4 == 2:  # weak
                return 0, False
            sys.exit(f"mkirx: undefined symbol '{name}' (a module has no other symbols to link against)")
        if shndx not in base:
            sys.exit(f"mkirx: symbol '{name}' in an unplaced section {secname(shndx)}")
        return base[shndx] + value, True

    orig = bytes(image)

    def rd(off, buf=orig):
        return struct.unpack_from("<I", buf, off)[0]

    def wr(off, v):
        struct.pack_into("<I", image, off, v & 0xFFFFFFFF)

    out_rel = []
    for s in sh:
        if s[1] != SHT_REL or s[7] not in base:
            continue
        tbase = base[s[7]]
        rels = [struct.unpack_from("<II", d, s[4] + k * 8) for k in range(s[5] // 8)]
        rels = [(tbase + off, info & 0xFF, info >> 8) for off, info in rels]
        hi_for_lo = {}
        lo_done = set()
        pending_hi = []
        for k, (p, typ, sym) in enumerate(rels):
            if typ == R_NONE:
                continue
            S, reloc = symval(sym)
            insn = rd(p)
            if typ == R_32:
                wr(p, S + insn)
                if reloc:
                    out_rel.append((p, R_32))
            elif typ == R_26:
                v = (S + ((insn & 0x3FFFFFF) << 2)) >> 2
                wr(p, (insn & 0xFC000000) | (v & 0x3FFFFFF))
                if reloc:
                    out_rel.append((p, R_26))
            elif typ == R_HI16:
                lo = next((q for q, t, y in rels[k + 1:] if t == R_LO16 and y == sym), None)
                if lo is None:
                    sys.exit(f"mkirx: HI16 at {p:#x} without a LO16")
                v = S + ((insn & 0xFFFF) << 16) + s16(rd(lo))
                wr(p, (insn & 0xFFFF0000) | (((v + 0x8000) >> 16) & 0xFFFF))
                if reloc:
                    hi_for_lo.setdefault(lo, []).append(p)
                    pending_hi.append(lo)
            elif typ == R_LO16:
                v = S + s16(insn)
                wr(p, (insn & 0xFFFF0000) | (v & 0xFFFF))
                if reloc:
                    his = hi_for_lo.get(p, [])
                    for h in his[:-1]:
                        out_rel += [(h, R_HI16), (p, R_NONE)]
                    if his:
                        out_rel.append((his[-1], R_HI16))
                    if p not in lo_done:
                        out_rel.append((p, R_LO16))
                        lo_done.add(p)
                    hi_for_lo.pop(p, None)
            elif typ == R_PC16:
                v = (S + (s16(insn) << 2) - p) >> 2
                wr(p, (insn & 0xFFFF0000) | (v & 0xFFFF))
            else:
                sys.exit(f"mkirx: unsupported relocation type {typ} at {p:#x} (build with -G0, no PIC)")
        if hi_for_lo:
            sys.exit("mkirx: HI16 relocations left without their LO16")

    def find(name):
        for j, sy in enumerate(syms):
            if sy[0] == name and sy[2] != SHN_UNDEF:
                return symval(j)[0]
        return None

    entry = find("_start")
    if entry is None:
        sys.exit("mkirx: no _start")
    mod_id = find("_irx_id")
    if mod_id is None:
        mod_id = 0xFFFFFFFF
    gp = sizes["text"] + 0x7FF0
    version = int(args.version, 0)
    iopmod = struct.pack("<6IH", mod_id, entry, gp, sizes["text"], sizes["data"], sizes["bss"], version)
    iopmod += args.name.encode() + b"\0"

    ehsize, phentsize = 52, 32
    off_iopmod = ehsize + 2 * phentsize
    off_image = (off_iopmod + len(iopmod) + 15) & ~15
    off_rel = (off_image + len(image) + 3) & ~3
    relbytes = b"".join(struct.pack("<II", p, t) for p, t in out_rel)
    shstr = b"\0.iopmod\0.text\0.rel.text\0.shstrtab\0"
    off_shstr = off_rel + len(relbytes)
    off_sh = (off_shstr + len(shstr) + 3) & ~3
    filesz = len(image)
    memsz = filesz + sizes["bss"]

    out = bytearray()
    out += b"\x7fELF\x01\x01\x01" + b"\0" * 9
    out += struct.pack("<HHIIIIIHHHHHH", 0xFF80, 8, 1, entry, ehsize, off_sh, 0x10000000, ehsize, phentsize, 2, 40, 5, 4)
    out += struct.pack("<8I", 0x70000080, off_iopmod, 0, 0, len(iopmod), len(iopmod), 4, 4)
    out += struct.pack("<8I", 1, off_image, 0, 0, filesz, memsz, 7, 16)
    out += iopmod
    out += b"\0" * (off_image - len(out))
    out += image
    out += b"\0" * (off_rel - len(out))
    out += relbytes
    out += shstr
    out += b"\0" * (off_sh - len(out))
    out += struct.pack("<10I", *([0] * 10))
    out += struct.pack("<10I", 1, 0x70000080, 0, 0, off_iopmod, len(iopmod), 0, 0, 4, 0)
    out += struct.pack("<10I", 9, SHT_PROGBITS, SHF_ALLOC | SHF_EXECINSTR, 0, off_image, filesz, 0, 0, 16, 0)
    out += struct.pack("<10I", 15, SHT_REL, 0, 0, off_rel, len(relbytes), 0, 2, 4, 8)
    out += struct.pack("<10I", 25, 3, 0, 0, off_shstr, len(shstr), 0, 0, 1, 0)
    open(args.output, "wb").write(out)
    print(f"mkirx: {args.output}: text {sizes['text']:#x} data {sizes['data']:#x} bss {sizes['bss']:#x}, "
          f"{len(out_rel)} relocations")


if __name__ == "__main__":
    main()
