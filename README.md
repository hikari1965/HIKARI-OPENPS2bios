# HIKARI BIOS

A free, open-source replacement BIOS for the PlayStation 2, written so
emulators such as PCSX2 can run games without a BIOS dumped from a console.

Licence: **GPL-3.0-or-later** (see `LICENSE`). No Sony code, no decompiled
firmware: see `docs/CLEAN-ROOM.md`.

![HIKARI BIOS 0.3 boot screen in PCSX2](docs/boot-screen-0.3.png)

## Status: 0.6 (December 2026)

| Works | Not yet |
|---|---|
| PCSX2 2.8.2 accepts the ROM ("USA v00.60") | Any game or homebrew from disc |
| Own reset code starts both CPUs (EE and IOP kernels from ROMDIR) | IOP interrupts, threads, module loading |
| EE kernel: syscalls, threads, semaphores, INTC/DMAC handlers, TLB map | Alarms, timers |
| ELF loading from rom0: (ExecPS2/LoadExecPS2), SetSyscall, OSD config | Loading from disc (cdrom0:) |
| SIF link both ways; IOP answers SIF system commands and RPC start-up | RPC servers (CD/DVD, files, module loader) |
| Boot screen; debug text on PCSX2's EE and IOP consoles | Memory cards, controllers, sound |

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
make TRACE=1    # build/trace/: same ROM, logging every EE syscall
make BOOTELF=x.elf  # pack another ELF as rom0:BOOTELF (local experiments)
```

`TOOLCHAIN=/other/bin make` points at a different toolchain folder;
`TOOLCHAIN= make` uses whatever is on PATH.

## Using it in PCSX2

Copy `build/hikari-bios.bin` into PCSX2's BIOS folder and select
"USA v00.60" in Settings > BIOS. Version 0.6 shows its boot screen and runs its built-in test program.

## Layout

| Path | What |
|---|---|
| `src/reset/` | Reset vector at 0xBFC00000 (runs on both CPUs) and the EE/IOP kernel loaders |
| `src/ee/` | EE kernel: syscalls, threads, interrupts, TLB, ELF loader, SIF, GS boot screen, original 5x7 font |
| `src/iop/` | IOP kernel: interrupts, threads, memory, SIF (interrupt driven), RPC servers, module loader and built-in libraries |
| `tests/iop/testirx/` | Our own IOP test module (rom0:TESTIRX), made an IRX by `tools/mkirx.py` |
| `src/common/` | Shared code: ROMDIR lookup, minimal libc |
| `include/hikari/` | Headers, EE and IOP hardware register maps |
| `tools/mkrom.py` | ROM image packer (RESET, ROMDIR, EXTINFO, ROMVER, files) |
| `tests/` | ROM checker, PCSX2 runner, game tracers (`trace_game.sh` retail BIOS, `trace_sh2.sh` ours), `ee/usertest` |
| `docs/` | Roadmap, clean-room rules, ROM layout, target games (`docs/targets/`) |
| `logs/` | `HANDOFF.md` (start here: state, how to resume, next steps) and `SESSION-LOG.md` (every session) |
| `local/` | Private experiments with your own game files (git-ignored) |
| `releases/` | Finished ROMs with a short README per version |
