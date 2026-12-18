# HIKARI BIOS

A free, open-source replacement BIOS for the PlayStation 2, written from
scratch so emulators such as PCSX2 can boot without a BIOS dumped from a
console. It is part of the HIKARI project: the goal is an emulator front end
that ships with a legal PS2 BIOS able to run games.

Licence: **GPL-3.0-or-later** (see `LICENSE`). No Sony code, no
disassembled or decompiled firmware, no Sony keys, fonts or images: see
`docs/CLEAN-ROOM.md`.

![HIKARI BIOS boot screen in PCSX2](docs/boot-screen-0.3.png)

## Status: 0.10 (December 2026) - work in progress, no playable games yet

| Works | Not yet |
|---|---|
| PCSX2 2.8.2 accepts the ROM as a BIOS ("USA v00.10") | Playing a game reliably |
| Own reset code starts both CPUs (EE and IOP) | Booting a disc by itself (SYSTEM.CNF) |
| EE kernel: syscalls, threads, semaphores, interrupts, DMA handlers, TLB, ELF loading | Memory card saves (MCMAN loads; untested), CD-DA, streaming |
| IOP kernel: interrupts, threads, semaphores, event flags, delays, alarms, memory | System menu (OSD) |
| SIF libraries for modules (sifman, sifcmd, SIF RPC) and vblank | PS1 mode, DVD video |
| IOP disc reads, ISO 9660, cdvdman; modules load from cdrom0: | |
| ioman (devices, files) and the EE's FILEIO server | |
| EE CD/DVD servers: search file, read into EE memory, clock, status | |

Milestone in 0.10: with the game's main program started from the ROM (a
test set-up, using the user's own disc), **Silent Hill 2 reaches its own
screens** on HIKARI BIOS: the brightness set-up and the main menu. With
the slower trace build it sometimes stops in its intro movie instead. The plan to reach playable games is in
`docs/ROADMAP.md`; the current state and next steps are in
`logs/HANDOFF.md`.

## How the BIOS file works

A PS2 has two processors that both start from the same 4 MiB boot ROM at
physical address 0x1FC00000: the **EE** (Emotion Engine, the main MIPS
R5900 CPU) and the **IOP** (I/O processor, a MIPS R3000A, the PS1's CPU,
which drives the disc, controllers, memory cards and sound). HIKARI BIOS is
one ROM image, `hikari-bios-<version>.bin`, built by `tools/mkrom.py`:

```
0x000000  RESET      reset code, runs first on both CPUs (src/reset/)
          ROMDIR     directory: 16-byte entries (name[10], extinfo size, file size)
          EXTINFO    extra file information (empty for now)
          ROMVER     "0010AC<date>": version 00.10, region A (USA), C (retail), date
          EEKERNEL   EE kernel, copied to EE RAM at 0x80001000 (src/ee/)
          IOPKERNEL  IOP kernel, copied to IOP RAM at 0x80001000 (src/iop/)
          TESTIRX    our own IOP test module (tests/iop/testirx/)
          BOOTELF    the program started after boot (our test program, tests/ee/usertest/)
...       zero padding to 4 MiB
```

Files follow the directory in order, each on a 16-byte boundary. PCSX2
finds ROMDIR by scanning for the "RESET" entry and reads ROMVER to show the
BIOS version and region. Details: `docs/ROM-LAYOUT.md`.

**Boot sequence**

1. Both CPUs start in RESET. It tells them apart by their processor id,
   looks up EEKERNEL or IOPKERNEL in ROMDIR, copies it to RAM and jumps to it.
2. The **EE kernel** installs its exception vectors and syscall table
   (threads, semaphores, interrupt and DMA handlers, TLB, SIF), sets up the
   video mode, draws the boot screen and starts rom0:BOOTELF as a normal
   user program (later: the game named in the disc's SYSTEM.CNF).
3. The **IOP kernel** installs its exception vector, interrupt manager,
   memory allocator, thread manager and module loader, registers its
   built-in libraries, brings up the SIF link to the EE and starts its
   services: RPC servers in a thread, EE commands by interrupt.
4. Games talk to the IOP through **SIF RPC** ("call server 0x80000592,
   function n, with this data") and ask it to load their IOP modules (IRX
   files) through the LOADFILE server.

**IOP modules.** An IRX is a relocatable MIPS ELF (type 0xFF80) with an
"iopmod" header. The loader (`src/iop/loadcore.c`) copies it into IOP RAM,
applies its relocations, and links its import tables: each imported
function is a two-instruction stub that is patched into a jump to the
library function with the same library name, major version and function
number. HIKARI's kernel exports loadcore, intrman, thbase, thevent,
thsemap, sysmem, sysclib, stdio and dmacman under the numbers modules are
built against. A module's own libraries (for example sio2man) become
available to modules loaded after it.

**Tests in the ROM.** Every boot runs two self-tests: `IOPTEST` on the IOP
(threads, timers, interrupts, the module loader) and `USERTEST` on the EE
(syscalls, SIF, RPC, loading a module through LOADFILE). Both print PASS or
FAIL on PCSX2's console.

## Using it in PCSX2

1. Download `hikari-bios-0.10.bin` from the release (or build it, below).
2. Put it in PCSX2's BIOS folder and choose "USA v00.10" in Settings > BIOS.
3. Start PCSX2 with "Start BIOS". With the EE and IOP consoles enabled in
   the logging settings you see the kernels start and both self-tests pass.

Games do not run yet.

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
make TRACE=1    # build/trace/: same ROM, logging every EE syscall and IOP RPC call
make BOOTELF=x.elf  # pack another ELF as rom0:BOOTELF (local experiments)
make BUILD=local/probe PROBE_IRX="a.irx b.irx"  # load other IOP modules at boot
```

`TOOLCHAIN=/other/bin make` points at a different toolchain folder;
`TOOLCHAIN= make` uses whatever is on PATH.

## Layout

| Path | What |
|---|---|
| `src/reset/` | Reset vector at 0xBFC00000 (runs on both CPUs) and the EE/IOP kernel loaders |
| `src/ee/` | EE kernel: syscalls, threads, interrupts, TLB, ELF loader, SIF, GS boot screen, original 5x7 font |
| `src/iop/` | IOP kernel: interrupts, threads, memory, SIF, RPC servers, module loader and built-in libraries |
| `src/common/` | Shared code: ROMDIR lookup, minimal libc |
| `include/hikari/` | Headers, EE and IOP hardware register maps |
| `tools/mkrom.py` | ROM image packer (RESET, ROMDIR, EXTINFO, ROMVER, files) |
| `tools/mkirx.py` | Makes IRX modules from our own builds |
| `tools/iso_extract.py` | Reads a file from your own disc image (for local tests) |
| `tests/` | ROM checker, PCSX2 runner, game tracers, EE test program, IOP test module |
| `docs/` | Roadmap, clean-room rules, ROM layout, target games (`docs/targets/`) |
| `logs/` | `HANDOFF.md` (state, how to resume, next steps) and `SESSION-LOG.md` (every session) |
| `releases/` | Finished ROMs with a short README per version |

Your own game files and BIOS dumps go in `local/`, which git ignores. Never
commit them.

## Credits

**Author**

- AKIRA GIOVANNINI - creator of HIKARI and HIKARI BIOS.
- Code written with the help of Claude (Anthropic), credited as co-author
  in the commit history.

**References** (read to understand behaviour only; no code copied or
translated, see `docs/CLEAN-ROOM.md`):

- [ps2sdk](https://github.com/ps2dev/ps2sdk) (PS2DEV Open Source Project,
  Academic Free License 2.0): public headers and open reimplementations of
  the IOP and EE libraries - packet layouts, library names, function
  numbers (exports.tab), structures and error codes, so that real game
  modules can link against HIKARI's kernel.
- [PCSX2](https://github.com/PCSX2/pcsx2) (GPL-3.0): how the emulator
  treats SIF, IOP DMA, interrupt and timer registers and how it detects a
  BIOS image; also the emulator HIKARI BIOS is tested in.
- [ps2tek](https://psi-rockin.github.io/ps2tek/) by PSI-Rockin: PS2
  hardware documentation (memory maps, SIF, DMA, BIOS layout).
- [psx-spx](https://psx-spx.consoledev.net/) by Martin Korth (nocash) and
  contributors: R3000A, interrupt controller, DMA and timer documentation
  shared by the PS1 and the PS2's IOP.
- [OpenPS2BIOS](https://github.com/TamaribaEmu/OpenPS2BIOS) by Tamariba:
  another open PS2 BIOS project, consulted as a reference for approach.
- The PS2 Developer Wiki and the Linux for PS2 documentation (ROM layout).

PlayStation and PlayStation 2 are trademarks of Sony Interactive
Entertainment. This project is not affiliated with or endorsed by Sony.
