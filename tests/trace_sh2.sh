#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - local Silent Hill 2 experiment (never committed).
# Extracts the game's main program from your own disc image into local/,
# builds a ROM that boots it as rom0:BOOTELF with every syscall traced, runs
# it in PCSX2 and prints a summary. Usage: tests/trace_sh2.sh [seconds]
set -e
cd "$(dirname "$0")/.."
ISO="${SH2_ISO:-$HOME/Documents/HIKARI/Game Library/PS2/Silent Hill 2.iso}"
PY="${TOOLCHAIN:-$HOME/Sources/toolchains/ps2env/bin}/python3"
mkdir -p local
[ -f local/SLUS_202.28 ] || "$PY" -I tools/iso_extract.py "$ISO" SLUS_202.28 local/SLUS_202.28
make TRACE=1 PROBE_SEMA="${PROBE_SEMA:-}" TRACE_SKIP="${TRACE_SKIP:-}" TRACE_NEW="${TRACE_NEW:-}" BOOTELF=local/SLUS_202.28 BOOTARGV0='cdrom0:\\SLUS_202.28;1' >/dev/null
cp build/trace/hikari-bios.bin local/hikari-bios-sh2trace.bin
DISC="$ISO" tests/run_pcsx2.sh local/hikari-bios-sh2trace.bin "${1:-40}" >/dev/null 2>&1 || true
LOG=local/pcsx2-data/hikari-run.log
echo "== IOP:"; grep -E "SIF:|RPC:|CDVD:|LOADFILE:" "$LOG" | sed 's/^\[[ 0-9.]*\] //' | uniq
echo "== missing syscalls:"; grep "not implemented" "$LOG" | sed 's/^\[[ 0-9.]*\] //' || true
echo "== last calls (VBlank handler calls hidden):"
grep "\[trace\]" "$LOG" | grep -v "interrupt:\|iReferSemaStatus" | tail -12 | sed 's/^\[[ 0-9.]*\] //'
echo "== where the EE spends its time:"
grep "interrupt:" "$LOG" | sed 's/.*interrupt: //' | sort | uniq -c | sort -rn | head -4
echo "(full log: $LOG)"
