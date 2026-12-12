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
