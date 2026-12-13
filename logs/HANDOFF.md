# HIKARI BIOS - hand-off: where we are and how to resume

Last updated 2026-12-13, after version 0.8. Full history: `logs/SESSION-LOG.md`.

## Where we are

- **0.8 works in PCSX2 2.8.2** (releases/0.8): the IOP has a real kernel -
  interrupts, threads, semaphores, event flags, delays, alarms, sysmem, an
  interrupt-driven SIF with an RPC thread - and an **IRX module loader**
  with built-in libraries (loadcore, intrman, thbase, thevent, thsemap,
  sysmem, sysclib, stdio, dmacman). IOPTEST: PASS, USERTEST: PASS.
- **First game code on HIKARI's IOP**: Silent Hill 2's own SIO2MAN.IRX loads,
  links, starts and stays resident (local probe, see below).
- Silent Hill 2 (normal trace) still stops where 0.7 did: it waits for the
  sound driver's server 0x80000701, because modules on cdrom0: cannot be
  read by the IOP yet (LOADFILE only records those loads).
- It cannot play any game yet.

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

Requirements per module: `docs/targets/silent-hill-2.md` (import table and
"Module loading facts").

1. **sifman + sifcmd as libraries** (exports for modules): sifman 5 7 8 29
   (DMA to the EE, status), sifcmd 14-17 19 22-25 (sceSifInitRpc,
   RegisterRpc/SetRpcQueue/RpcLoop, AddCmdHandler...). Move our own RPC
   servers onto the same API, so game modules' servers (e.g. the sound
   driver 0x80000701) answer EE binds. Also **vblank** 4 6 8 9
   (WaitVblankStart/End, Register/ReleaseVblankHandler on IRQ 0/11).
   Then PADMAN and LIBSD should load in the probe.
2. **IOP CD/DVD reads** (PCSX2 CDVD registers 0x1F402000, DMA channel 3)
   + ISO 9660 on the IOP, so LOADFILE loads cdrom0: modules for real; also
   the N-command (0x80000595) and search-file (0x80000597) servers; then
   **cdvdman** exports (22 functions SH2 uses).
3. **modload** (13 = LoadStartModule? check), **ioman** 20 21, **secrman**
   4-6 (memory cards; MCMAN), **timrman** 4 20 22 23 (keep timers 4 and 5
   reserved: the kernel uses them).
4. Follow the SH2 trace: sound server 0x80000701 next.
5. Later: IOPRP images (keep ours, or load the game's modules from the image),
   EE alarms/timers, pad, memory cards.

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
- IOP timers in PCSX2: reading the mode register re-arms the interrupt
  (writing it does not while flags are set): the handlers read it first.
- LLVM's assembler has no `rfe`, `.half` -> `.word 0x42000010`, `.2byte`.
- IOP modules jump with `j`: kernel functions (kseg0 0x8000xxxx) are linked
  as their kuseg mirror (same RAM), as on real hardware.
- GS_NULL=1 failed this session ("Failed to acquire render window"); runs
  with a window worked.
