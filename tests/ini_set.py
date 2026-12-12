#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Set "Section.Key=value" entries in an INI file in place, keeping every
# other line as it is. Used by run_pcsx2.sh.
import sys

path, pairs = sys.argv[1], sys.argv[2:]
want = {}
for pair in pairs:
    key, value = pair.split("=", 1)
    section, name = key.split(".", 1)
    want.setdefault(section, {})[name] = value

lines = open(path).read().splitlines()
out, section, done = [], None, set()


def flush_missing(sec):
    for name, value in want.get(sec, {}).items():
        if (sec, name) not in done:
            out.append(f"{name} = {value}")
            done.add((sec, name))


for line in lines:
    stripped = line.strip()
    if stripped.startswith("[") and stripped.endswith("]"):
        flush_missing(section)
        section = stripped[1:-1]
    elif "=" in stripped and section in want:
        name = stripped.split("=", 1)[0].strip()
        if name in want[section]:
            line = f"{name} = {want[section][name]}"
            done.add((section, name))
    out.append(line)
flush_missing(section)
for sec in want:
    if any((sec, n) not in done for n in want[sec]):
        out.append(f"[{sec}]")
        flush_missing(sec)

open(path, "w").write("\n".join(out) + "\n")
