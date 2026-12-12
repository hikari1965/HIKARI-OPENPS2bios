# HIKARI BIOS 0.2

Adds the EE system-call layer: exception vectors, a full 128-bit register
save/restore, and a syscall dispatcher. Calls that are not written yet are
logged once on PCSX2's EE console with their arguments, so running software
shows what to build next. Still no game loader: it cannot run games.

Implemented syscalls: SetGsCrt (2), FlushCache (100/104, no-op in emulators),
GsGetIMR (112), GsPutIMR (113), _print (117), GetMemorySize (127).

**Try it:** copy hikari-bios-0.2.bin into PCSX2's BIOS folder, pick
"USA v00.20" in Settings > BIOS, then System > Start BIOS. Switch back to your
normal BIOS to play games.

Verified 2026-12-11 in PCSX2 2.8.2: PCSX2 picks up the SetGsCrt call
("NTSC 640x448 Interlaced (FRAME)"); boot self-test passes.
