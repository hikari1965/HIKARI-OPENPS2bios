#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - black-box trace of a game in PCSX2.
#
# Boots a disc image on a chosen BIOS (a retail dump you made yourself, or
# HIKARI BIOS) and records what the GAME asks for: EE syscalls, IOP library
# calls and module loads. Only the game's requests are logged; the BIOS is
# never disassembled (docs/CLEAN-ROOM.md).
#
#   tests/trace_game.sh <bios file> <disc image> [seconds] [out dir]
# Writes <out dir>/trace.log (raw) and screenshot.png. Private settings and
# memory cards under <out dir>/pcsx2-data; your PCSX2 setup is not touched.

set -euo pipefail
BIOS="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
DISC="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
SECS="${3:-90}"
OUT="${4:-build/trace}"
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
PCSX2="${PCSX2:-/Applications/PCSX2.app/Contents/MacOS/PCSX2}"
DATA="$OUT/pcsx2-data"
INIS="$DATA/PCSX2/inis"
HERE="$(cd "$(dirname "$0")" && pwd)"

mkdir -p "$INIS"
[ -f "$INIS/PCSX2.ini" ] || "$PCSX2" -datapath "$DATA" -testconfig >/dev/null 2>&1
python3 -I "$HERE/ini_set.py" "$INIS/PCSX2.ini" \
	"UI.SetupWizardIncomplete=false" "UI.ConfirmShutdown=false" "UI.StartFullscreen=false" \
	"Folders.Bios=$(dirname "$BIOS")" "Filenames.BIOS=$(basename "$BIOS")" \
	"EmuCore.EnableFastBoot=true" \
	"Logging.EnableSystemConsole=false" "Logging.EnableFileLogging=true" \
	"Logging.EnableVerbose=true" "Logging.EnableEEConsole=true" "Logging.EnableIOPConsole=true" \
	"EmuCore/TraceLog.Enabled=true" "EmuCore/TraceLog.EE.bios=true" \
	"EmuCore/TraceLog.IOP.bios=true" \
	"EmuCore/GS.Renderer=$([ "${GS_NULL:-0}" = 1 ] && echo 11 || echo -1)"

rm -f "$OUT/trace.log" "$OUT/screenshot.png"
"$PCSX2" -datapath "$DATA" -logfile "$OUT/trace.log" -nogui -fastboot -- "$DISC" &
PID=$!
sleep "$SECS"
WID="$(swift "$HERE/window_id.swift" PCSX2 2>/dev/null || true)"
[ -n "$WID" ] && screencapture -x -o -l "$WID" "$OUT/screenshot.png" || true
kill "$PID" 2>/dev/null || true
wait "$PID" 2>/dev/null || true
# Once the game starts, PCSX2 logs to its own emulog.txt, not -logfile.
cp "$DATA/PCSX2/logs/emulog.txt" "$OUT/trace.log" 2>/dev/null || true
echo "trace: $OUT/trace.log ($(wc -l < "$OUT/trace.log") lines)"
