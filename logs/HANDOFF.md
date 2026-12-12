# HIKARI BIOS - hand-off: where we are and how to resume

Last updated 2026-12-12, after version 0.6 (commit `122df81` + hand-off
commit). Full history: `logs/SESSION-LOG.md`.

## Where we are

- **0.6 works in PCSX2 2.8.2**: own reset code starts both CPUs; EE kernel
  (syscalls, threads, semaphores, interrupts, TLB, ELF loader from rom0:,
  SetSyscall, SIF calls); IOP kernel (SIF hand-shake, commands both ways,
  RPC start-up reply). Boot self-test and `USERTEST` pass.
- **Silent Hill 2** (local trace) runs its main program on our kernels
  through SIF and RPC start-up, then binds RPC server **0x80000592**
  (CD/DVD start-up) and waits forever in `WaitSema`, because the IOP only
  logs RPC requests. Details: `docs/targets/silent-hill-2.md`.
- It cannot play any game yet.

## Resume in 3 commands

```sh
cd "~/Documents/CLAUDE/Software Work/HIKARIPS2BIOS"
make && make run          # build, boot in PCSX2, print the log (expect USERTEST: PASS)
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

1. **IOP RPC layer** (`src/iop/sif.c`, maybe a new `src/iop/rpc.c`):
   answer `RPC_BIND` with `RPC_END` (fill in the client's server pointer),
   handle `RPC_CALL` (data arrives first, reply with `RPC_END` and copy the
   result back to the EE), a table of servers by id. Packet layouts:
   ps2sdk `common/include/sifrpc-common.h` and `ee/kernel/src/sifrpc.c`
   (`_request_bind`, `_request_end`). Test it first from `usertest` with a
   test server of our own (e.g. id 0x48494B41 "HIKA" that echoes data).
2. **CD/DVD start-up server 0x80000592**, then see what the game asks next
   (likely the other CD/DVD servers 0x80000593-0x8000059A, see ps2sdk
   `libcdvd`). Needs CD/DVD sector reads on the IOP (PCSX2 CDVD registers
   at 0x1F402000, ps2tek "CDVD") and ISO 9660 (format as in
   `tools/iso_extract.py`).
3. **Module loading / IOP reboot**: the retail trace shows 2 IOP reboots
   with an IOPRP image from the disc and 9 disc modules (list in
   `docs/targets/silent-hill-2.md`). Needs an IRX loader and the IOP
   library exports those modules import. Big; plan it before coding.
4. Later: IOP interrupts and threads (the IOP kernel only polls today),
   EE alarms/timers, controllers, memory cards, sound.

## Known TODOs in code

- EE `SifSetDma` waits for the previous chain instead of queueing.
- `AddIntcHandler` 'next' argument and handler return values unverified;
  `DisableDispatchThread` is a no-op; cache flush syscalls are no-ops.
- `SetSyscall` numbers above 255 are ignored (Silent Hill 2 asks for 0x12C).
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
