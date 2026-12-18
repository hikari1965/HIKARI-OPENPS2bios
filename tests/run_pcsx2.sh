#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - boot a ROM in PCSX2 with a private settings folder, then
# print the EE/IOP console log. Your normal PCSX2 settings are not touched.
#
#   tests/run_pcsx2.sh [rom] [seconds]
#   PCSX2=/path/to/PCSX2 tests/run_pcsx2.sh        (default: /Applications)
#   SCREENSHOT=path.png tests/run_pcsx2.sh         (grab the screen first)
#   DISC=game.iso tests/run_pcsx2.sh               (boot the BIOS with a disc in)
#   GS_NULL=1 tests/run_pcsx2.sh                   (no window: Null renderer, for
#                                                   a locked or sleeping display)

set -euo pipefail
ROM="$(cd "$(dirname "${1:-build/hikari-bios.bin}")" && pwd)/$(basename "${1:-build/hikari-bios.bin}")"
SECONDS_TO_RUN="${2:-8}"
PCSX2="${PCSX2:-/Applications/PCSX2.app/Contents/MacOS/PCSX2}"
DATA="$(dirname "$ROM")/pcsx2-data"
INIS="$DATA/PCSX2/inis"   # PCSX2 adds its own PCSX2 folder under -datapath
LOG="$DATA/hikari-run.log"

# Let PCSX2 write a complete default config once, then set only our keys
# (a hand-written partial config is rejected as "wrong version").
mkdir -p "$INIS"
if [ ! -f "$INIS/PCSX2.ini" ]; then
	"$PCSX2" -datapath "$DATA" -testconfig >/dev/null 2>&1
fi
python3 -I "$(dirname "$0")/ini_set.py" "$INIS/PCSX2.ini" \
	"UI.SetupWizardIncomplete=false" "UI.ConfirmShutdown=false" \
	"UI.StartFullscreen=false" \
	"Folders.Bios=$(dirname "$ROM")" "Filenames.BIOS=$(basename "$ROM")" \
	"Logging.EnableSystemConsole=false" "Logging.EnableFileLogging=true" \
	"Logging.EnableVerbose=true" "Logging.EnableEEConsole=true" \
	"Logging.EnableIOPConsole=true" \
	"EmuCore/GS.Renderer=$([ "${GS_NULL:-0}" = 1 ] && echo 11 || echo -1)"

rm -f "$LOG"
if [ -n "${DISC:-}" ]; then
	"$PCSX2" -datapath "$DATA" -logfile "$LOG" -nogui -slowboot -- "$DISC" &
else
	"$PCSX2" -datapath "$DATA" -logfile "$LOG" -nogui -bios &
fi
PID=$!
sleep "$SECONDS_TO_RUN"
if [ -n "${SCREENSHOT:-}" ]; then
	# Capture just the PCSX2 window, even if other windows cover it.
	WID="$(swift "$(dirname "$0")/window_id.swift" PCSX2 2>/dev/null || true)"
	if [ -n "$WID" ]; then
		screencapture -x -o -l "$WID" "$SCREENSHOT" || echo "(screenshot failed)"
	else
		screencapture -x "$SCREENSHOT" || echo "(screenshot failed)"
	fi
fi
kill "$PID" 2>/dev/null || true
# PCSX2 sometimes takes minutes to shut down: give it 10 s, then force it.
for _ in 1 2 3 4 5 6 7 8 9 10; do
	kill -0 "$PID" 2>/dev/null || break
	sleep 1
done
kill -9 "$PID" 2>/dev/null || true
wait "$PID" 2>/dev/null || true

echo "--- PCSX2 log ($LOG) ---"
cat "$LOG" 2>/dev/null || echo "(no log written)"
