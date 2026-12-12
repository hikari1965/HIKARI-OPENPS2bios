# HIKARI BIOS

A free, open-source replacement BIOS for the PlayStation 2, written so
emulators such as PCSX2 can run games without a BIOS dumped from a console.

Licence: **GPL-3.0-or-later** (see `LICENSE`). No Sony code, no decompiled
firmware: see `docs/CLEAN-ROOM.md`.

![HIKARI BIOS 0.3 boot screen in PCSX2](docs/boot-screen-0.3.png)

## Status: 0.3 (December 2026)

| Works | Not yet |
|---|---|
| PCSX2 2.8.2 accepts the ROM ("USA v00.30") | IOP kernel (the IOP is parked) |
| Own reset code splits the EE and IOP boot paths | EE syscalls, threads, interrupts |
| EE kernel loads from ROMDIR, sets up the GS, draws the boot screen | Disc boot, memory cards, controllers |
| Debug text on PCSX2's EE console | Any game or homebrew |
| EE exceptions + syscall dispatcher; unwritten syscalls are logged | TLB set-up for game memory |
| Threads, semaphores, INTC/DMAC interrupt handlers (VBlank tested) | Alarms, timers, SIF (EE-IOP link), ELF loading |

The plan to reach playable games is in `docs/ROADMAP.md`.

## Building

Needs Clang with the MIPS backend, `ld.lld`, `llvm-objcopy`, make and
Python 3. On an Intel Mac without Homebrew, the toolchain used so far was
installed with micromamba from conda-forge:

```sh
micromamba create -p ~/Sources/toolchains/ps2env -c conda-forge clang lld llvm-tools python=3.12 make
```

Then:

```sh
make            # build/hikari-bios.bin, a 4 MiB ROM image
make check      # verify the ROM the way PCSX2 detects a BIOS
make run        # boot it in PCSX2 with a private settings folder, print the log
```

`TOOLCHAIN=/other/bin make` points at a different toolchain folder;
`TOOLCHAIN= make` uses whatever is on PATH.

## Using it in PCSX2

Copy `build/hikari-bios.bin` into PCSX2's BIOS folder and select
"USA v00.30" in Settings > BIOS. Version 0.3 only shows its boot screen.

## Layout

| Path | What |
|---|---|
| `src/reset/` | Reset vector at 0xBFC00000 (runs on both CPUs) and the EE kernel loader |
| `src/ee/` | EE kernel: start-up, GS display and drawing, original 5x7 font, debug output |
| `src/common/` | Shared code: ROMDIR lookup, minimal libc |
| `include/hikari/` | Headers, EE hardware register map |
| `tools/mkrom.py` | ROM image packer (RESET, ROMDIR, EXTINFO, ROMVER, files) |
| `tests/` | ROM checker, PCSX2 runner |
| `docs/` | Roadmap, clean-room rules, ROM layout, target games (`docs/targets/`) |
| `logs/` | Session logs: what was done, decided, verified, and where to start next |
| `releases/` | Finished ROMs with a short README per version |
