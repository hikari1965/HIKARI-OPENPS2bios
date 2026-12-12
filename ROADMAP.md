# HIKARI-OPENPS2bios roadmap: full game compatibility

HIKARI-OPENPS2bios, a fork of [OpenPS2BIOS](https://github.com/TamaribaEmu/OpenPS2BIOS), aims to run
every PS2 game in PCSX2 without a Sony BIOS. It tracks upstream and differs in one
policy: it bundles open ps2sdk drivers where that is the fastest way to match
retail behaviour (see `third_party/ps2sdk/README.md`).

## Status

| Area | State |
| --- | --- |
| EE kernel, IOP kernel, SIF, disc boot | From upstream 0.7 |
| `rom0:` controller drivers (SIO2MAN, PADMAN, XSIO2MAN, XPADMAN, XMTAPMAN) | Added; pass `tests/rom0drivers` in PCSX2 |
| `rom0:` memory card drivers (MCMAN, MCSERV, XMCMAN, XMCSERV) | Added; format, write and read back pass |
| `rom0:LIBSD` sound library | Added; loads and starts |
| IOP reboot with the game's IOPRP modules | Not loaded; built-in services stand in |
| System menu (card browser, clock, language) | Missing |
| PS1 discs, DVD video, audio CDs | Missing |

## Next steps, in order

1. **Game testing with logs.** Run games with the fork's ROM and collect the
   EE/IOP console lines that mark gaps:
   `loadfile ... failed`, `RPC bind to unknown sid`, `unsupported`, and the
   unimplemented-syscall stop. Each distinct line is a work item.
2. **Missing `rom0:` files.** Add whatever step 1 shows games loading from
   `rom0:` (candidates: `CLEARSPU`, `EESYNC`, `ADDDRV`, `CDVDFSV`, `FILEIO`
   name aliases), from ps2sdk where an open version exists.
3. **IOP reboot fidelity.** Load modules from the game's IOPRP image that the
   built-in kernel does not provide (sound drivers such as SDRDRV, game
   libraries), while keeping built-in core services. This is the largest
   expected compatibility gain after the drivers.
4. **Missing EE syscalls and RPC servers** found in step 1.
5. **Settings from NVM.** Language, time zone and date format through
   GetOsdConfigParam and the CDVD clock, so multi-language games pick the
   right language.
6. **System menu.** An original OSD with a memory card manager and settings.
7. **PS1 mode and DVD video**, after PS2 games are covered.

## How to report a game

Use the fork's ROM in PCSX2 with *Fast Boot* on. In
*Tools > Show Advanced Settings*, enable EE and IOP console logging, play until
the game fails, then share `logs/emulog.txt` with the game's name and serial.

## Building

`make` with LLVM 23 (`clang`, `ld.lld`, `llvm-objcopy` on `PATH`). Clang 20
compiles the sources, but the IOP runtime ends about 1 KiB above the
retail-layout limit at 0x3af00, so the link fails. The ps2sdk drivers are
prebuilt in `third_party/ps2sdk/irx`; `build-drivers.sh` rebuilds them.
