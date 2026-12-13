# HIKARI BIOS 0.8

The IOP now has a real kernel: interrupts, threads and a module loader.
For the first time a game's own IOP module runs on HIKARI BIOS: Silent
Hill 2's SIO2MAN.IRX (built by Sony's tools, read from your own disc) loads,
links against HIKARI's libraries, starts and stays resident.

- **Interrupts** (intrman): exception vector, register save/restore, IRQ and
  IOP DMA interrupt dispatch, handlers that return 0 are disabled,
  CpuSuspendIntr / CpuResumeIntr.
- **Threads** (thbase, thsemap, thevent): priorities 1-126, preemption,
  sleep/wakeup, suspend/resume, semaphores, event flags (AND/OR/CLEAR),
  DelayThread, alarms (SetAlarm, repeating by return value), a 64-bit
  system clock (IOP timer 5; alarms on timer 4).
- **Memory** (sysmem): AllocSysMemory first/last/at address, 256-byte units.
- **SIF** is now interrupt driven: the SIF1 DMA interrupt takes each EE
  command; RPC servers run in their own thread.
- **Module loader** (loadcore/modload core): IRX files (ELF type 0xFF80),
  relocation, library registry, import stubs linked by name and major
  version, module start with arguments, resident / not resident.
  rom0: modules load through LOADFILE (SifLoadModule) now.
- **Built-in libraries for modules**: loadcore, intrman, thbase, thevent,
  thsemap, sysmem (incl. Kprintf), sysclib (string functions, sprintf),
  stdio (printf), dmacman. Missing functions are logged when a module links.
- tools/mkirx.py makes IRX modules from our own clang builds; our test module
  rom0:TESTIRX checks the whole path on both CPUs.

It still cannot play a game. Next: sifman, sifcmd, vblank (PADMAN, LIBSD
need them), then IOP disc reads so modules load from cdrom0:, then
cdvdman, ioman, modload, secrman (MCMAN).

Verified 2026-12-13 in PCSX2 2.8.2: IOPTEST: PASS (25 IOP kernel checks),
USERTEST: PASS (incl. LOADFILE loading rom0:TESTIRX). Silent Hill 2 (local
trace) reaches the same point as 0.7 on the new kernel. Local probe:
SIO2MAN.IRX from the game loads and starts (result 0, resident).

SHA-256 hikari-bios-0.8.bin:
9da9acd2e0a6c24da132ce5e6dffc792debfdb74cb57ff6f8222e27a3000b34f
