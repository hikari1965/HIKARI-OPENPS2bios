# HIKARI BIOS - session log

Project folder: ~/Documents/CLAUDE/Software Work/HIKARIPS2BIOS (moved from Software Work/Projects/HIKARI BIOS on 2026-12-11)
Research: claude.ai doc "Open-source PS2 BIOS for PCSX2 - research report"

## 2026-12-11 - session 1: project started, version 0.1

**Decisions (yours)**
- Start our own open-source PS2 BIOS for emulators (not a fork of OpenPS2BIOS).
- Name: HIKARI BIOS. Licence: GPL-3.0.

**Done**
- Toolchain: Clang/LLVM 23.1.7 with MIPS, lld, llvm-objcopy, Python 3.12 via
  micromamba in ~/Sources/toolchains/ps2env (you approved the install).
- Also built third-party OpenPS2BIOS 0.7 at ~/Sources/OpenPS2BIOS (reference only).
- Wrote HIKARI BIOS 0.1: own ROM packer, reset code (EE/IOP split), EE kernel
  that sets up the GS and draws an original boot screen, PCSX2 test runner.
- Verified in PCSX2 2.8.2: detected as "USA v00.10"; EE log shows kernel start,
  ROMVER, GS init, boot screen; screenshot in docs/boot-screen-0.1.png.
- Files staged in git, NOT committed yet (waiting for your OK).

**Not done / unverified**
- IOP is parked in a loop; no syscalls; no game or homebrew boots yet.
- Not tested on real hardware (emulator-only by design for now).

**Start next session here**
- Phase 2 in docs/ROADMAP.md: EE exception vectors + syscall dispatcher that
  logs unimplemented syscalls, then threads/semaphores/SetGsCrt, then the IOP kernel.

## 2026-12-11 - session 1b: Silent Hill 2 as the target game

- Rule kept: the retail BIOS dump (Documents/CLAUDE/ASSETS/ps2 bios usa) is used
  only black-box, never disassembled (docs/CLEAN-ROOM.md).
- New tests/trace_game.sh: boots a disc on any BIOS with PCSX2 trace logging,
  private settings and memory cards.
- Silent Hill 2 on the retail BIOS reached its main menu in ~90 s. Recorded what
  it needs (2 IOP reboots, 9 disc modules, NTSC 640x448 field mode, DualShock 2)
  in docs/targets/silent-hill-2.md.
- EE syscalls could not be traced (PCSX2 release build) and a static scan is
  useless (full stub library linked). Plan: log them from our own dispatcher.
- Still not committed to git.

Next: EE exception vectors + syscall dispatcher with logging (roadmap phase 2, step 1).

## 2026-12-11 - session 2: new home, version 0.2 (syscall layer)

**Decisions (yours)**
- Project lives in Software Work/HIKARIPS2BIOS; logs in logs/, releases in releases/.
- Go ahead with phase 2.

**Done**
- Moved the repo here from Software Work/Projects/HIKARI BIOS; Desktop log and
  README moved into logs/ and releases/0.1/. First git commit (419258e).
- 0.2: EE exception vectors (5), 128-bit register save/restore (LQ/SQ encoded by
  hand, LLVM lacks them), syscall dispatcher with a 128-name table; unwritten calls
  are logged once with arguments and caller.
- Syscalls written: SetGsCrt, FlushCache/iFlushCache (no-op), GsGetIMR, GsPutIMR,
  _print (small printf), GetMemorySize. Boot now sets video through SetGsCrt.
- Fixed: SetGsCrt's 3rd argument is 0 = FIELD, 1 = FRAME (PCSX2 agrees).
- Fixed: run_pcsx2.sh had lost the line creating its settings folder (PCSX2 hung).

**Verified in PCSX2 2.8.2**
- "BIOS Found: USA v00.20"; PCSX2 logs "Set GS CRTC configuration. NTSC 640x448
  Interlaced (FRAME)" from our syscall; self-test passed; CreateThread logged as
  not implemented. Screenshot docs/boot-screen-0.2.png.
- Note: PCSX2 echoes _print itself, so those lines appear twice in its log.

**Not done**
- Interrupts (INTC/DMAC handlers), threads, semaphores, TLB mappings for user mode.
- No ELF loader yet, so Silent Hill 2's real syscall list is still unknown.

**Start next session here**
- Roadmap phase 2 step 2: threads + semaphores + INTC/DMAC handler syscalls,
  then the default TLB mappings games expect, then an ELF loader (host: first).

## 2026-12-11 - session 3: version 0.3 (threads, semaphores, interrupts)

**Done**
- Exception entry rewritten: nested exceptions (frames on an exception stack, a
  depth counter), full context (128-bit GPRs, HI/LO, HI1/LO1, SA, FPU), Status
  restored per frame. Thread switches copy frames.
- src/ee/thread.c: threads (create/start/exit/delete/terminate, priority,
  rotate, sleep/wakeup, suspend/resume, refer status, SetupThread/SetupHeap/
  EndOfHeap), semaphores, idle thread, priority scheduler without time slicing.
- src/ee/intc.c: INTC/DMAC handler chains, enable/disable causes and channels;
  handlers run with EXL cleared so they can call i-syscalls.
- Boot self-test now checks thread order (preemption, WaitSema, SignalSema,
  exit) and 3 real VBlank interrupts waking main via iSignalSema.

**Bugs found and fixed**
- VBlanks stopped after SetGsCrt. Bisected with probes: writing SMODE1 with
  SINT (bit 17) set stops PCSX2's VBlank timing. SMODE1 now leaves SINT at 0
  (TODO: check on real hardware). Also moved the GS reset out of SetGsCrt.
- Boot text wider than the screen wrapped to a giant block (GS coordinates
  are unsigned). Text is now clipped and the line shortened.
- RotateThreadReadyQueue left the rotated thread marked running; fixed.

**Verified in PCSX2 2.8.2**: "USA v00.30", self-test passed, screenshot
docs/boot-screen-0.3.png.

**Open TODOs in code**: meaning of AddIntcHandler's 'next' argument and of a
handler's return value; DisableDispatchThread is a no-op; cache ops are no-ops.

**Start next session here**
- TLB set-up for game memory (kuseg RAM etc.), SetAlarm, then an ELF loader.

## 2026-12-11 - session 4: versions 0.4 and 0.5 (TLB, ELF loader, SH2 EE calls)

**Done**
- 0.4: TLB address map (RAM cached/uncached/accelerated, scratchpad, I/O,
  VU, GS); ELF loader; ExecPS2/LoadExecPS2 from rom0:; SetupThread passes
  argc/argv the way SDK start-up code expects; kernel state reset on exec.
- Our own test program tests/ee/usertest, packed as rom0:BOOTELF and run
  after the kernel self-test (args, heap, mirrors, scratchpad, I/O, FPU
  across a thread switch). Result: USERTEST: PASS.
- make TRACE=1 (log every syscall), make BOOTELF=x (pack another ELF).
- Local, uncommitted experiment: Silent Hill 2's main ELF from the user's
  disc packed as rom0:BOOTELF. It ran on our kernel until SIF start-up.
- 0.5: implemented everything it asked for on the way: SetSyscall (with
  calls into program-installed handlers), Get/SetOsdConfigParam,
  SifSetReg/SifGetReg, SifSetDChain. Details in docs/targets/silent-hill-2.md.

**Verified in PCSX2 2.8.2**: self-test passed, USERTEST: PASS (0.4 and 0.5).
Silent Hill 2 trace: no unimplemented EE calls before it polls SMFLAG.

**Start next session here**
- Phase 2 step 3: an IOP kernel (our own reset path for the IOP CPU),
  SIF hand-shake (set SMFLAG), then SIF RPC and module loading.

## 2026-12-11 - session 5: version 0.6 (IOP kernel, SIF link)

**Done**
- Reset code now starts the IOP too: it loads rom0:IOPKERNEL (MIPS-I,
  src/iop/) to 0x80001000 in IOP RAM.
- IOP kernel (polling, no interrupts yet): SIF hand-shake (waits for the
  EE's MSFLAG.SIFINIT, sets SMFLAG.SIFINIT, then CMDINIT with its command
  buffer in SMCOM), SIF1 reception on IOP DMA 10, SIF0 sending on IOP DMA 9,
  system commands INIT_CMD / CHANGE_SADDR / SET_SREG, RPC start-up reply.
  IOP text goes to PCSX2's IOP console via 0x1F80380C.
- EE kernel: SifSetDma / SifDmaStat (SIF1 source chains: CNT+IOP tag, REF
  data), MSFLAG.SIFINIT at boot.
- usertest: our own SIF client does the SDK's start-up sequence; checks
  CMDINIT, SMCOM, a command each way, callback stack alignment.
- Trace builds: repeated calls are counted (one in 256 shown), and VBlank
  interrupts sample where the EE is running (finds busy loops).

**Bug found and fixed**: Silent Hill 2 hung after RPC start-up although our
reply arrived. Debugged with trace probes (no game disassembly): the reply
landed, the game's handler table was intact, but software register 0 stayed
0. Cause: the kernel called program callbacks with an 8-byte aligned stack
(o32 C code); SDK handlers copy packets with 128-bit LQ/SQ, which ignore the
low 4 address bits, so the copy overwrote itself. ee_call_with_gp and
ee_call_user_syscall now align the stack to 16. usertest checks it, and the
check was confirmed to fail on the old code.

**Verified in PCSX2 2.8.2**: self-test passed, USERTEST: PASS. Silent Hill 2
(local trace) passes SIF + RPC start-up, binds RPC server 0x80000592.

**Start next session here**
- IOP RPC layer: answer RPC_BIND / RPC_CALL (RPC_END replies), a server
  table; first server: CD/DVD start-up (0x80000592), then the CD/DVD
  services, sector reads and ISO 9660, module loading and IOP reboot.

## 2026-12-12 - session 5 close: paused here

Stopped at the user's request after 0.6. Made the work easy to resume:
- `logs/HANDOFF.md`: current state, 3 commands to resume, environment,
  next steps in order, open TODOs, gotchas. **Read it first next time.**
- `tests/trace_sh2.sh`: one command for the local Silent Hill 2 trace
  (extracts the game program with the new `tools/iso_extract.py`, builds
  with TRACE=1, runs PCSX2, prints where the game stops).
- Private files moved from `build/local/` to `local/` (git-ignored), so
  `make clean` no longer deletes them.

Checked before stopping: `make run` gives USERTEST: PASS; `trace_sh2.sh`
shows Silent Hill 2 waiting in WaitSema after binding RPC server
0x80000592, the EE idle. Next: the IOP RPC layer (HANDOFF.md, step 1).

## 2026-12-12 - session 6: IOP RPC, CD/DVD and LOADFILE servers (0.7)

Resumed from HANDOFF.md. PCSX2 could not open a window (display asleep), so
`tests/run_pcsx2.sh` got `GS_NULL=1` (Null renderer); logs work without a
window. `DISC=image` boots the BIOS with a disc inserted (trace_sh2.sh uses
it now).

1. **RPC layer** (`src/iop/rpc.c`): server table, BIND -> RPC_END with
   server + buffer (unknown id -> server 0, client retries), CALL -> run the
   server, DMA the result to the EE, RPC_END. usertest: bind, unknown bind,
   call round trip with test server "HIKA". Passed first run.
2. **CD/DVD servers** (`src/iop/cdvd.c`): init returns {1, ver, ver, 0},
   disk ready returns 2, S-command 0x22 (sceCdMmode) returns 1.
3. Silent Hill 2 then sends **RESET_CMD** "rom0:UDNL
   cdrom0:\IOP\MODULES\IOPRP242.IMG;1" (+ SifStopDma, now implemented).
   Soft reboot: log the image, forget the EE command buffer, set
   SIFINIT/CMDINIT/BOOTEND again. The game re-initialises SIF/RPC/CD and
   binds **LOADFILE 0x80000006**.
4. **LOADFILE** (`src/iop/loadfile.c`): the game asks GET_VERSION (0xFF)
   once, then fails every module load *without contacting the IOP* and
   retries 20 times ~4 s apart. Found with a new trace probe (PROBE_SEMA=7:
   registers + stack + memory at s0/s2 of a waiting thread): a countdown
   20, 19, ... on the stack, s2 = "cdrom0:\IOPMODULES\SIO2MAN.IRX;1",
   s0 = the game's own message "sh_cdvd.c:314> %s: can't load iop".
   Version answers tried: 0x0101, none (like a 1999 LOADFILE), "3100"
   (ps2sdk) - all refused. The game's IOPRP242 image contains its own
   LOADFILE (EXTINFO metadata: version 2.1, 2001-09-25, "LoadModuleByEE"),
   i.e. SDK 2.4.2 -> **"2420" works**: the game loads all 9 modules in the
   retail order, searches \IOP\SOUND\SOUND.DAT;1 and binds the sound
   driver's server 0x80000701. ("3100" = 0x30303133 is numerically below
   "2420" = 0x30323432, so a >= check rejects it.)

Also: every RPC call logged in TRACE builds; `BOOTARGV0=` (argv[0] for
rom0:BOOTELF; made no difference for SH2); iso_extract.py takes folder paths
(IOP/MODULES/IOPRP242.IMG); retail trace (tests/trace_game.sh) re-run
headless into local/retail (module list confirmed, IOPRP242 module list and
versions recorded in docs/targets/silent-hill-2.md).

**Verified**: 0.7 self-test passed, USERTEST: PASS (3 new RPC checks).
Release: releases/0.7.

**Start next session here**: the IRX module loader (HANDOFF.md step 3).

## 2026-12-13 - session 7: IOP kernel (interrupts, threads) and module loader (0.8)

Resumed from HANDOFF.md. The user chose to work on the BIOS only this session
(HIKARI 1.7 with a legal BIOS set-up was offered and declined for now; note:
HIKARI 1.6 still bundles the user's own Sony dump in CoreAssets/ps2bios, so
it must not be shared publicly). The Silent Hill 2 3DS notes the user
pointed to describe the PC version and add nothing for the IOP kernel;
they confirm the module list and the SCEI sound bank format (later, sound).

1. **Interrupts** (`src/iop/vectors.S`, `intr.c`): exception stub at
   0x80000080, full register frame, interrupt stack, RFE return (LLVM has no
   `rfe` mnemonic: emitted as .word 0x42000010). I_STAT/I_MASK dispatch, DMA
   interrupts through DICR/DICR2 (handlers for 0x20+n / 0x28+n), handler
   returning 0 is disabled. intrman API.
2. **Threads** (`thread.c`): scheduler on exception exit, blocking calls
   raise a syscall exception; threads, sleep/wakeup, suspend, semaphores,
   event flags, DelayThread, alarms, 64-bit clock (timer 5 overflow; alarms
   one-shot on timer 4). PCSX2 detail: reading a timer's mode register
   re-arms its interrupt; a mode write does not if flags are still set.
3. **sysmem** (`sysmem.c`), **SIF** now interrupt driven with an RPC thread
   (`sif.c`).
4. IOP self-test thread (`selftest.c`): IOPTEST: PASS on the first boot.
   Silent Hill 2 trace unchanged (same stop at server 0x80000701).
5. **Module loader** (`loadcore.c`, `exports.c`): IRX parse, relocation,
   library registry, stub linking (name + major version), module start with
   argc/argv and the module's gp (`iop_call_gp`; interrupt handlers and
   alarms also run with their registrant's gp). Built-in libraries:
   loadcore, intrman, thbase, thevent, thsemap, sysmem, sysclib, stdio,
   dmacman; `printf.c` (own formatter), `sysclib.c`, `dmacman.c`.
6. `tools/mkirx.py`: IRX from `ld.lld -r` output (HI16 + LO16 pairs, shared
   LO16s handled with R_MIPS_NONE placeholders). Test module
   `tests/iop/testirx` packed as rom0:TESTIRX; loaded by the IOP self-test
   and by the EE usertest through LOADFILE (the two race; tests accept
   either order). LOADFILE loads rom0: paths for real now.
7. Measured on the game's modules (linking metadata only): relocation types
   2/4/5/6 only, HI16 always followed by LO16; all imports major version 1.
8. **Local probe** (`make BUILD=local/probe PROBE_IRX="local/irx/A.IRX ..."`):
   the game's own **SIO2MAN.IRX loads, links, runs and stays resident** -
   first game code running on HIKARI's IOP. PADMAN needs sifman, sifcmd,
   vblank; LIBSD needs sifman; MCMAN needs modload, ioman, secrman, cdvdman.
   (Game modules extracted to local/irx, git-ignored.)

**Verified**: clean build, `make check` OK, IOPTEST: PASS (25 checks),
USERTEST: PASS (20 checks incl. LOADFILE), run twice; SH2 trace unchanged.
Release: releases/0.8. Committed (now 5e2f26e after the author rewrite).

**Start next session here**: HANDOFF.md, "Next steps" 1 (sifman, sifcmd as
libraries modules can use, vblank), then IOP disc reads.

### Published on GitHub (2026-12-13, at the user's request)
- Repo: https://github.com/hikari1965/HIKARI-OPENPS2bios . The OpenPS2BIOS-based
  fork that was there (0.7-hikari.1, other authors' history) was kept on the
  branch `openps2bios-fork-0.7`; `main` is now HIKARI BIOS (force-pushed).
- Release v0.8 with the ROM, project description and credits.
- All commits rewritten to `hikari1965 <hikari1965@users.noreply.github.com>`
  (user's choice: no Mac name or email public); repo-local git config set to
  that identity. Local backup of the old authorship: branch
  `backup-before-author-rewrite`.
- README rewritten: how the BIOS file works (ROM layout, boot sequence, IOP
  modules), use in PCSX2, credits.
- GitHub CLI: ~/Sources/toolchains/ghenv/bin/gh (logged in as hikari1965).
  Push with: git -c "credential.helper=!$HOME/Sources/toolchains/ghenv/bin/gh auth git-credential" push origin main

## 2026-12-13 - version 0.9: SIF/vblank libraries, IOP disc reads, cdvdman

Work by HIKARI CODER (Claude agent). Not committed (AKIRA commits himself).

1. **sifman** (`src/iop/sifman.c`): SIF0 DMA queue (two tag lists, double
   buffered, completion callbacks, transfer ids, sceSifDmaStat), flags,
   addresses. **sifcmd** (`sifcmd.c`, replaces sif.c): command handlers
   called from the SIF1 interrupt with the registrant's gp, system status
   event flag (GetSystemStatusFlag), INIT/RESET/SET_SREG/CHANGE_SADDR.
   **sifrpc** (`sifrpc.c`, replaces rpc.c): bind/call/rdata/end, rmode 0
   (direct write into the EE packet), queues and sceSifRpcLoop, IOP-side
   client calls, kernel queues (each built-in server in its own thread).
   **vblank** (`vblank.c`): IRQ 0/11, priorities, event flag.
   Exports: sifman 1.1, sifcmd 1.1, vblank 1.1.
2. Tests: IOPTEST vblank-library and SIF checks; testirx registers an RPC
   server "HTST" in a module thread, sends a user command to the EE and
   counts VBlanks; USERTEST binds/calls it (rmode 1 and 0), RDATA.
3. **Build fix**: clang emitted `teq` (MIPS II) into the R3000 kernel
   (PCSX2 "psxUNK: 014001f4", also in 0.8): `-mno-check-zero-division`.
4. **IOP disc** (`cdrom.c`): N-command read 0x06 (parameters to
   0x1F402005, command 0x1F402004), DMA 3 CHCR 0x41000200, IRQ 2 with
   ISTAT bit 0 = command complete (first try used 0x02: timeouts), async
   start + callback, sync reads under a lock, S-commands, ISO 9660 lookup,
   cd_load_file. LOADFILE and loadcore load cdrom0: modules for real.
5. **cdvdman.c**: cdvdman (22 functions), modload 13, ioman AddDrv/DelDrv
   (device table), secrman 4-6 (stubs; no MagicGate), timrman Alloc/Set/
   Setup/StartHardTimer. **thread.c**: system clock and alarms now on
   timer 5 alone (target = next alarm), so timer 4 is free: SH2's SOUNDCD
   allocates two 32-bit timers ("set_timer: something wrong" before).
6. **cdvd.c**: S-commands 1/3/4/5/0x0C, search-file server real,
   N-command read into EE memory (function 1: aligned middle by SIF DMA,
   unaligned ends in the 144-byte block at eeremaindest, read position),
   seek/standby/stop/pause, disk ready (0x0E). **loadfile.c**: IOP heap
   server 0x80000003 (alloc/free/load).
7. IOPTEST: timrman checks (3 handler calls, stop on 0, second 32-bit
   timer free) and disc checks when a disc is present (sector 16 "CD001",
   sceCdSearchFile SYSTEM.CNF;1, sceCdRead + sceCdSync = "BOOT2").

**Silent Hill 2 trace**: SIO2MAN, PADMAN, MCMAN, MCSERV, LIBSD, SDRDRV,
SD_CD, SDSTR, SOUNDCD load from cdrom0: and start; bind 0x80000701 OK and
called; IOP heap alloc; S-commands; SYSTEM.CNF and 11 .MGF archives found;
sceCdRead into EE memory. Then it binds FILEIO 0x80000001 forever.

**Verified**: `make check` OK; IOPTEST: PASS (94 checks; disc checks pass
with the SH2 disc inserted); USERTEST: PASS. ROM checked: no Sony/game
strings, no /Users paths. Release: releases/0.9 (SHA-256 0aea8a78...).

**Notes**: macOS slept during runs (24 s runs took up to 25 min): always
`caffeinate -dims`. `make clean` after CFLAGS/VERSION changes.

**Start next session here**: HANDOFF.md "Next steps" 1: FILEIO server
0x80000001 + ioman file calls + cdrom0: device.

## 2026-12-13/14 - version 0.10: ioman, FILEIO; Silent Hill 2 main menu

Work by HIKARI CODER (Claude agent). Not committed (AKIRA commits himself).

1. **ioman** (`src/iop/ioman.c`, `include/hikari/iop_ioman.h`): device
   table (moved from cdvdman.c), file table (32), "dev[unit]:name"
   parsing, io_open .. io_format, AddDrv/DelDrv; driver operations called
   with the registrant's gp (`iop_call_gp4` in vectors.S). Devices: "tty"
   (files 0/1 open at boot) and "cdrom" (ISO 9660: open, read with a
   one-sector cache and whole-sector reads straight to the caller, lseek,
   getstat; read only). Exports ioman 4-21.
2. **FILEIO server** (`src/iop/fileio.c`, 0x80000001, own RPC thread):
   all 15 functions. Read splits the EE buffer into an unaligned head and
   tail (sent in the block the EE copies itself) and an aligned middle (SIF
   DMA): 16-byte form (48-byte block) normally, 64-byte form (144 bytes)
   after the EE rebooted the IOP with an update image (`hb_iop_updated` in
   sifcmd.c). The IOP heap server's "load" uses ioman now.
3. **cdrom.c**: mount fails at once with no disc (type 0) and waits up to
   20 s while the drive detects one (types 1-5). Before: FILEIO opens
   without a disc took 30 s.
4. **EE**: GetOsdConfigParam2 / SetOsdConfigParam2 (110/111, zeros).
5. **Tests**: USERTEST FILEIO checks (unknown device -> -19, write to tty,
   with a disc: open/lseek/read SYSTEM.CNF;1 into an unaligned and an
   aligned buffer and compare, getstat size, close). IOPTEST's sceCdRead
   check retries while the drive is busy (it raced USERTEST's FILEIO read).
6. **Trace tools**: TRACE_NEW=1, TRACE_SKIP=n, "irq counts" lines with GS
   CSR and DMA CHCRs, IOP "SIF: rx call" and per-read logs (trace builds
   only). See HANDOFF gotchas.

**Silent Hill 2**: pads configured, memory card server initialised, sound
streamed by SD_CD through cdvdman, many archive reads; **main menu
reached in 1 of 4 traced runs** (screenshots local/, not in git); the
other traced runs stop in the intro movie (one GS interrupt only, movie
threads spin). **Plain build (no tracing), 2 runs: both show game screens
at 90 s** (brightness set-up, main menu), so the stall looks
timing-dependent.
FILEIO 0xFF: "2420" leads to an unknown 0x418-byte open packet; kept -1.

**Verified**: `make clean && make` (VERSION 0.10, ROMVER 0010), `make
check` OK, IOPTEST: PASS and USERTEST: PASS with and without a disc.
Release: releases/0.10.

**Start next session here**: HANDOFF.md "Next steps" 1 (movie stall).
