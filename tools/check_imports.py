#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check that every library function the bundled IRX modules import is
exported by the OpenPS2BIOS IOP kernel or by another bundled module.

Usage: check_imports.py <src-dir> <module.irx>...

The kernel side is read from the source: export tables are filled at run
time with "<table>.f[N] = ..." assignments, and tables are declared with
LIBRARY(var, "name", ...) or a struct initialiser that names the library."""
import re
import struct
import sys
from pathlib import Path

def imports(data):
    """Import tables: magic 0x41e00000, next, version, mode, name[8], then
    8-byte stubs (jr ra; addiu zero, zero, N)."""
    out = {}
    for off in range(0, len(data) - 24, 4):
        if struct.unpack_from('<I', data, off)[0] != 0x41e00000: continue
        name = data[off+12:off+20].split(b'\0')[0].decode('ascii', 'replace')
        ver = struct.unpack_from('<H', data, off+8)[0]
        p, idx = off + 20, []
        while p + 8 <= len(data):
            a, b = struct.unpack_from('<II', data, p)
            if a != 0x03e00008 or (b & 0xffff0000) != 0x24000000: break
            idx.append(b & 0xffff); p += 8
        if idx: out.setdefault(name, (ver, set()))[1].update(idx)
    return out
def bios_exports(src):
    var2lib, filled = {}, {}
    for f in Path(src).rglob('*.c'):
        t = f.read_text()
        for v, name in re.findall(r'LIBRARY\((\w+),\s*"(\w+)"', t): var2lib[v] = name
        for name, v in re.findall(r'char name\[8\][^}]*\}\s*(\w+)\s*=\s*\{[^"]*"(\w+)"', t, re.S):
            var2lib[name] = v
        for v, n in re.findall(r'(\w+)\.f\[(\d+)\]\s*=', t): filled.setdefault(v, set()).add(int(n))
        for v in re.findall(r'(\w+)\.f\[i\]\s*=', t): filled.setdefault(v, set()).update(range(4))
    out = {}
    for v, idx in filled.items():
        if v in var2lib: out.setdefault(var2lib[v], set()).update(idx)
    return out

def irx_exports(data):
    """Export table of an IRX: magic 0x41c00000, next, ver, mode, name, then
    pointers until a zero word."""
    for off in range(0, len(data) - 24, 4):
        if struct.unpack_from('<I', data, off)[0] == 0x41c00000:
            name = data[off+12:off+20].split(b'\0')[0].decode()
            n, p = 0, off + 20
            while struct.unpack_from('<I', data, p)[0]: n += 1; p += 4
            return name, set(range(n))
    return None, set()

if __name__ == '__main__':
    src, files = sys.argv[1], sys.argv[2:]
    have = bios_exports(src)
    for f in files:  # modules packed alongside provide their own exports
        name, idx = irx_exports(open(f, 'rb').read())
        if name: have.setdefault(name, set()).update(idx)
    bad = 0
    for f in files:
        for lib, (ver, idx) in sorted(imports(open(f, 'rb').read()).items()):
            missing = sorted(i for i in idx if i not in have.get(lib, set()))
            if lib not in have: print(f'{f.split("/")[-1]}: library {lib} not provided {sorted(idx)}'); bad += 1
            elif missing: print(f'{f.split("/")[-1]}: {lib} missing {missing}'); bad += 1
    print('all imports resolve' if not bad else f'{bad} unresolved')
    sys.exit(1 if bad else 0)
