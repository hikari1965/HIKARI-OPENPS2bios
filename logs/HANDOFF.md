# HIKARI BIOS - hand-off: where we are and how to resume

Last updated 2026-12-14, after version 0.10. Full history: `logs/SESSION-LOG.md`.

## Where we are

- **0.10 works in PCSX2 2.8.2** (releases/0.10): on top of 0.9, the IOP
  has **ioman** (file table, devices, io_open..io_format, exports 4-21; built-in
  devices "tty" and "cdrom" = ISO 9660 read only; module drivers such as
  MCMAN's "mc" register with AddDrv and are called with their own gp) and the
  **FILEIO server 0x80000001** (open/close/read/write/lseek/ioctl/remove/
  mkdir/rmdir/dopen/dclose/dread/getstat/chstat/format). The EE kernel has
  Get/SetOsdConfigParam2. `make check` OK, IOPTEST: PASS, USERTEST: PASS
  (FILEIO checks; with a disc also opens/reads/stats `cdrom0:\SYSTEM.CNF;1`).
- **Silent Hill 2 reaches its own screens on HIKARI BIOS.** With the plain
  (non-trace) build, both 90 s runs showed real game screens: the brightness
  set-up ("Adjust until vertical lines appear faint", waiting for input) and
  the main menu ("NEW GAME / OPTION"). Screenshots: local/sh2-*-0.10.png
  (git-ignored: game imagery, never publish). The slower **trace** build
  reached the menu in 1 of 4 runs; in the others it takes the movie path: it reads the movie archive, the IPU decodes a few
  frames (PCSX2 "FMV started/ended"), **one** GS interrupt (INTC 0) arrives,
  then the movie player's two threads spin (RotateThreadReadyQueue loop)
  and the screen stays black. See "Next steps" 1.
- Silent Hill 2 is booted as rom0:BOOTELF by `tests/trace_sh2.sh` (the BIOS
  cannot boot a disc from SYSTEM.CNF by itself yet: roadmap phase 3).

## Resume in 3 commands

```sh
cd "~/Documents/CLAUDE/Software Work/HIKARIPS2BIOS"
make && make run          # build, boot in PCSX2, print the log (expect IOPTEST: PASS, USERTEST: PASS)
                          # GS_NULL=1 make run: no window needed (display asleep)
tests/trace_sh2.sh        # local Silent Hill 2 trace: shows where it stops now
# Load some of the game's own modules (extracted to local/irx) at boot:
make BUILD=local/probe PROBE_IRX="local/irx/SIO2MAN.IRX local/irx/PADMAN.IRX" && \
  tests/run_pcsx2.sh local/probe/hikari-bios.bin 22 | grep -E "PROBE|LOADCORE"
```
(Missing libraries and functions are logged by LOADCORE when a module links.)

`tests/trace_sh2.sh` extracts the game's main program from your disc image
(`~/Documents/HIKARI/Game Library/PS2/Silent Hill 2.iso`, override with
`SH2_ISO=...`) into `local/` (git-ignored, survives `make clean`).

## Environment

- Toolchain: `~/Sources/toolchains/ps2env/bin` (micromamba env: clang/lld
  with MIPS, llvm-objcopy, python 3.12). Makefile finds it by itself.
- PCSX2 2.8.2 (app). The runner uses a private settings folder next to the
  ROM (`build/pcsx2-data`, `local/pcsx2-data`); your own settings are untouched.
- Reference sources (read for behaviour only, never copy):
  `~/Sources/reference/ps2sdk` and `~/Sources/reference/pcsx2` (sparse
  clones). Rules: `docs/CLEAN-ROOM.md`. Never disassemble Sony firmware.
  Debug game behaviour with trace probes, not game disassembly.
- Retail BIOS dump (black-box comparison only, never commit):
  `~/Documents/CLAUDE/ASSETS/ps2 bios usa/...SCPH-39001...BIN`;
  `tests/trace_game.sh` boots a disc on it.

## Next steps (in order)

1. **Play further in SH2 with input** (plain build: `make BUILD=local/sh2plain
   BOOTELF=local/SLUS_202.28 BOOTARGV0='cdrom0:\\SLUS_202.28;1'`, then
   `DISC=<iso> tests/run_pcsx2.sh local/sh2plain/hikari-bios.bin 120`):
   press buttons through the brightness screen / NEW GAME and see what
   stops next (needs a way to send pad input to PCSX2, e.g. a scripted key
   press). Then: **SH2 movie stall in trace builds** (timing-dependent). Facts so far (trace
   build, `TRACE_NEW=1 tests/trace_sh2.sh 90`): after AddIntcHandler(2,
   movie vblank handler), GsPutIMR(0xFFFFFCFF) (SIGNAL+FINISH unmasked),
   AddIntcHandler(0, GS handler) + EnableIntc(0), only one INTC 0 interrupt
   is counted; GS CSR then shows no pending SIGNAL/FINISH; IPU DMA idle;
   movie reads stop after 4 x 32 sectors. Suspects, in order: (a) our INTC
   handler chain semantics (`next` argument, handler return value ending
   the chain, AddIntcHandler order: TODOs in src/ee/intc.c), now that two
   handlers share INTC 2; (b) something the GS/IPU path needs from the
   kernel (check ps2tek EE kernel notes); (c) timing from the trace build
   (compare with the plain build: `make BUILD=local/sh2plain
   BOOTELF=local/SLUS_202.28 BOOTARGV0='cdrom0:\\SLUS_202.28;1'`).
   Compare black-box with the retail BIOS (tests/trace_game.sh): the
   menu came at ~90 s there.
2. **Boot from disc**: read SYSTEM.CNF (BOOT2) and LoadExecPS2 the game's
   ELF from cdrom0: (now possible: cdrom device + FILEIO), so no BOOTELF
   trick is needed. Then a boot menu / "no disc" screen.
3. FILEIO 0xFF answer: -1 now. "2420" makes SH2 send an unknown 0x418-byte
   open packet and stop (newer FILEIO protocol): find its layout (ps2sdk
   has only the old one) before answering a version.
4. Memory cards: MCMAN registers "mc" with ioman; MCSERV 0x80000400 got
   only function 0xFE so far. Test saving once the game gets in-game.
5. Later: IOPRP images (keep ours, or load the game's modules from the
   image), EE alarms/timers, CD-DA/2340-byte reads (only 2048 now), cdrom
   dopen/dread (directory listing), streaming (sceCdSt*).

## Known TODOs in code

- IOP: interrupt handlers run with interrupts disabled (no nesting);
  `RegisterIntrHandler` mode bits are ignored; `UnLinkLibraryEntries` is a
  no-op; a newer library version replacing an older one does not relink its
  existing clients; no module list API yet (modload); `export_missing`
  returns 0 for every unimplemented function (logged at link time only).
- IOP thread ids are table slots + 1 (reused after DeleteThread).
- `sif_send_cmd` busy-waits for the previous SIF0 DMA (also in interrupts).

- EE `SifSetDma` waits for the previous chain instead of queueing.
- `AddIntcHandler` 'next' argument and handler return values unverified;
  `DisableDispatchThread` is a no-op; cache flush syscalls are no-ops.
- `SetSyscall` numbers above 255 are ignored (Silent Hill 2 asks for 0x12C).
- CD/DVD init answers versions 0x0101; the game's IOPRP242 has 2.19.
- sifman exports 18-20 missing; modload has only 13; ioman 22-24 missing;
  cdrom device: no dopen/dread/ioctl; cdvdman: no streaming (sceCdSt*), no CD-DA, sceCdRead
  ignores the read mode (2048-byte sectors only); GetToc returns zeros.
- cdvd.c N-command read uses a 16-sector bounce buffer (AllocSysMemory at
  init): correct but slower than reading straight into the EE.
- Trace tools: PROBE_SEMA=n (registers/stack/memory of thread 3 entering
  WaitSema(n)), BOOTARGV0=..., DISC=... / GS_NULL=1 for run_pcsx2.sh.
- SMODE1 leaves SINT=0 (PCSX2 stops VBlank timing with SINT=1); check on
  real hardware some day. PAL mode untested.

## Gotchas learned the hard way

- PCSX2: writing SMODE1 with SINT (bit 17) stops VBlank timing; never reset
  the GS (CSR) after SetGsCrt.
- EE: program callbacks need a 16-byte aligned stack (SDK code uses 128-bit
  LQ/SQ on it); our o32 C code keeps only 8. Handled in `src/ee/vectors.S`.
- SIF flag registers: EE writes MSFLAG = set bits, SMFLAG = clear bits; the
  IOP is the reverse. IOP text: byte writes to 0xBF80380C.
- PCSX2 needs ~9 s to boot the GS; run tests for 20 s or more.
- macOS make 3.81 ignores PATH changes: the Makefile uses full tool paths.
- IOP timers in PCSX2: reading the mode register re-arms the interrupt
  (writing it does not while flags are set): the handlers read it first.
- LLVM's assembler has no `rfe`, `.half` -> `.word 0x42000010`, `.2byte`.
- IOP modules jump with `j`: kernel functions (kseg0 0x8000xxxx) are linked
  as their kuseg mirror (same RAM), as on real hardware.
- **macOS sleeps during long runs** (a 24 s run took 9-25 min): always run
  tests with `caffeinate -dims` (e.g. `caffeinate -dims tests/trace_sh2.sh 90`).
- clang emits `teq` (MIPS II, divide-by-zero trap) even with -march=mips1:
  the R3000 does not have it (PCSX2: `psxUNK`). `-mno-check-zero-division`
  is in CFLAGS; keep it.
- CDVD in PCSX2: ISTAT bit 0 (0x01) = command complete (not 0x02); read
  with 0x1F402005 & 0x40 = ready; DMA3 CHCR must be exactly 0x41000200.
- The kernel clock/alarms use only IOP timer 5 (target register = next
  alarm, overflow counted in software). Timers 0-4 are for timrman: SH2's
  SOUNDCD needs two 32-bit timers.
- The Makefile does not rebuild on flag/version changes: `make clean` after
  changing CFLAGS or VERSION (it also clears build/pcsx2-data).
- Trace tools (make TRACE=1 / tests/trace_sh2.sh): TRACE_NEW=1 logs each
  (syscall, caller, first argument) once, all run long (best for "what is
  new later"); TRACE_SKIP=n hides the first n trace lines; every 1024
  interrupts a line "irq counts" gives INTC/DMAC counts (* = handler
  registered) plus GS CSR, VIF1/GIF/IPU CHCR; IOP logs "SIF: rx call" for
  every RPC call received and every disc read ("CDVD: read", "CDVDMAN:").
  `rm -rf build/trace` after changing trace options (no flag tracking).
- SH2 runs differ from run to run (thread timing): run it 2-3 times
  before concluding.
- The SH2 trace hits the syscall trace limit after ~60 s: look at the
  plain (non-[trace]) log lines for RPC/CDVD progress.
- GS_NULL=1 failed this session ("Failed to acquire render window"); runs
  with a window worked.
