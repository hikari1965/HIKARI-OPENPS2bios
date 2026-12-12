# HIKARI BIOS - hand-off: where we are and how to resume

Last updated 2026-12-12, after version 0.7. Full history: `logs/SESSION-LOG.md`.

## Where we are

- **0.7 works in PCSX2 2.8.2** (releases/0.7): everything in 0.6 plus IOP
  SIF RPC (server table, BIND/CALL -> RPC_END), CD/DVD start-up servers,
  a LOADFILE server that *records* module loads (does not load them), and
  a soft IOP reboot on RESET_CMD. USERTEST passes (incl. RPC round trip).
- **Silent Hill 2** (local trace) now: reboots the IOP (IOPRP242.IMG,
  logged only), requests all 9 of its IOP modules in retail order, searches
  \IOP\SOUND\SOUND.DAT, then waits for the sound driver's server
  0x80000701, which only exists once SDRDRV.IRX really runs.
  Key finding: LOADFILE GET_VERSION must answer "2420" (see the game doc).
- It cannot play any game yet: the game's IOP modules must run.

## Resume in 3 commands

```sh
cd "~/Documents/CLAUDE/Software Work/HIKARIPS2BIOS"
make && make run          # build, boot in PCSX2, print the log (expect USERTEST: PASS)
                          # GS_NULL=1 make run: no window needed (display asleep)
tests/trace_sh2.sh        # local Silent Hill 2 trace: shows where it stops now
```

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

The next phase is running the game's own IOP modules. Requirements are
measured: `docs/targets/silent-hill-2.md`, "What the 9 game modules import"
(17 kernel libraries, ~112 functions).

1. **IOP threads and interrupts** (the IOP kernel only polls today):
   thbase/thevent/thsemap (threads, event flags, semaphores, sleep/wakeup,
   delay), intrman (handlers, enable/disable, CpuSuspend/ResumeIntr),
   vblank, timrman, dmacman. Turn the SIF polling loop into the SIF0/SIF1
   DMA interrupt path. Test with our own IOP test threads first.
2. **IRX loader**: IOP relocatable ELF (type 0xFF80, .iopmod info),
   relocations (R_MIPS_32/26/HI16/LO16), sysmem allocation, library
   registry: export tables (magic 0x41E00000) and import stubs
   (`jr ra` + `addiu zero,zero,idx`, patched to `j func`). Build a tiny
   test IRX with our toolchain and load it from rom0 first.
3. **IOP CD/DVD reads** (PCSX2 CDVD registers 0x1F402000, DMA channel 3)
   + ISO 9660 on the IOP, so LOADFILE can read cdrom0: modules; also the
   N-command (0x80000595) and search-file (0x80000597) servers.
4. **The 17 kernel libraries** as built-in exports (meanings from
   ps2sdk's open headers / exports.tab). Then load the 9 SH2 modules for
   real and follow the trace (sound server 0x80000701 next).
5. Later: IOPRP images (decide: keep ours, or load the game's modules from
   the image), EE alarms/timers, memory cards (secrman), pad.

## Known TODOs in code

- EE `SifSetDma` waits for the previous chain instead of queueing.
- `AddIntcHandler` 'next' argument and handler return values unverified;
  `DisableDispatchThread` is a no-op; cache flush syscalls are no-ops.
- `SetSyscall` numbers above 255 are ignored (Silent Hill 2 asks for 0x12C).
- CD/DVD init answers versions 0x0101; the game's IOPRP242 has 2.19.
- IOP RPC replies always use RPC_END; a real IOP writes the reply straight
  into the EE's packet for no-wait calls without an end function (rmode 0).
  ps2sdk's EE library accepts both; check Sony's if a game hangs there.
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
