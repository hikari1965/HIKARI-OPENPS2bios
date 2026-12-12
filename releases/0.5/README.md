# HIKARI BIOS 0.5

Every EE kernel call Silent Hill 2 makes before it talks to the IOP is now
implemented.

- SetSyscall: programs can install their own kernel-mode handlers (0-255);
  the kernel calls them with the caller's arguments.
- SIF kernel calls: SifSetReg / SifGetReg (hardware and software registers),
  SifSetDChain (SIF0 DMA chain reception).
- GetOsdConfigParam / SetOsdConfigParam (default: English, 4:3).

Still no IOP, so games stop when they wait for it (SIF start-up).

Verified 2026-12-11 in PCSX2 2.8.2: kernel self-test passed, USERTEST: PASS
(now also checks SetSyscall and the OSD configuration).
