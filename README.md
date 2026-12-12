# HIKARI-OPENPS2bios

An open-source PlayStation 2 BIOS for emulators, aiming to run every PS2 game in
[PCSX2](https://pcsx2.net) without a Sony BIOS. No Sony firmware is included.

HIKARI-OPENPS2bios is a fork of [OpenPS2BIOS](https://github.com/TamaribaEmu/OpenPS2BIOS)
by Tamariba Devs. It keeps upstream's EE and IOP kernels and boot screen, and adds
what games still need to be playable, starting with controller, memory card and
sound drivers.

Current version: 0.7-hikari.1 (based on OpenPS2BIOS 0.7)

> [!WARNING]
> **For emulator use only. Do not flash or install this BIOS on a real PS2.**
> It does not initialise the console's memory controller or other hardware that
> emulators set up on their own, so it will not boot on a real console.

## What this fork adds

| Change | Why it matters |
| --- | --- |
| Controller drivers in the ROM: `SIO2MAN`, `PADMAN`, `XSIO2MAN`, `XPADMAN`, `XMTAPMAN` | Games that load their controller driver from `rom0:` get input. Upstream has none, so those loads fail. |
| Memory card drivers in the ROM: `MCMAN`, `MCSERV`, `XMCMAN`, `XMCSERV` | Those games can format cards, save and load. |
| Sound library in the ROM: `LIBSD` | Games that use the BIOS copy of the low-level SPU2 library can start their audio. |
| Build-time import check (`tools/check_imports.py`) | Every function a bundled driver needs from the IOP kernel is verified when the ROM is built. |
| Driver test program (`tests/rom0drivers`) | Loads both driver sets and checks controller state, card format, write and read-back. |
| ROM packer skips the region byte with a filler entry | More files can be added to the ROM safely, as retail ROMs do. |

Tested in PCSX2 2.9.226: both driver sets load, the controller reaches its stable
state, and a blank memory card is formatted, written and read back. With upstream
OpenPS2BIOS 0.7, the same test fails on every driver load.

The bundled drivers are unchanged builds of [ps2sdk](https://github.com/ps2dev/ps2sdk)'s
open modules. Details, versions and checksums are in
[third_party/ps2sdk](third_party/ps2sdk/README.md). The plan for the rest of the
work is in [ROADMAP.md](ROADMAP.md).

## Known limitations

- The boot screen only starts PS2 discs. There is no system menu, memory card
  browser or clock and language settings.
- PlayStation (PS1) discs, audio CDs and DVD video are not supported.
- When a game reboots the IOP, the modules it asks for are not loaded; built-in
  replacements provide the services instead. Encrypted (KELF) modules are not
  supported.
- A game stops with a clear error when it uses a system call that is not
  implemented yet.

## Downloads

Each push to `main` builds the ROM with GitHub Actions; the image is attached to
the run as `HIKARI-OPENPS2bios`. Tagged versions (`v*`) are published on the
[Releases page](../../releases).

## Using it in PCSX2

1. Put `HIKARI-OPENPS2bios.bin` in your PCSX2 `bios` folder.
2. In *Settings > BIOS*, select it.
3. Turn on *Fast Boot* and start a game.

## Building

Requirements:

- LLVM 23: `clang` with the MIPS backend, `ld.lld`, `llvm-objcopy`
- GNU Make
- Python 3.10 or newer

```sh
make
```

This produces `build/HIKARI-OPENPS2bios.bin`, a 4 MiB ROM image. Clang reports
"MIPS-I support is experimental" for the IOP sources; this warning is expected.

Older Clang releases compile the sources, but the IOP runtime then ends about
1 KiB past the limit that keeps the retail memory layout, so the link fails.

The ps2sdk drivers are prebuilt in `third_party/ps2sdk/irx`. To rebuild them,
install the [ps2dev toolchain](https://github.com/ps2dev/ps2dev) and run
`third_party/ps2sdk/build-drivers.sh`; it checks the results against the
published checksums.

## Reporting games

Open an issue with the game title, region and serial, the BIOS build, the PCSX2
version and how far the game gets (boot, menu, gameplay, saving). In PCSX2, enable
EE and IOP console logging and attach `logs/emulog.txt`: lines with
`loadfile ... failed`, `RPC bind to unknown sid` or `unsupported` point straight
at the missing piece. Do not attach game images, Sony BIOS files or other
copyrighted data.

## Contributing

The fork follows upstream's sourcing rules for its own code:

- Say which documentation or code you used, with links.
- Public documentation and projects such as ps2sdk and PCSX2 may be studied to
  understand behaviour.
- Never use leaked Sony SDK material, Sony BIOS source, or disassembled or
  decompiled Sony firmware.
- Third-party code is bundled only as separate, unchanged components with their
  licence and source recorded (as in `third_party/`). Discuss it in an issue first.
- Explain how you tested the change.

## Credits

**OpenPS2BIOS**, the base of this project, by [Tamariba Devs](https://github.com/TamaribaEmu),
including BikeNom, Mohamed Amin Ben Chrifa and Jeff Mathers. Their EE and IOP
kernels, boot screen, ROM tools and game compatibility work are the core of this
BIOS. The full upstream commit history is kept in this repository.

**[ps2sdk](https://github.com/ps2dev/ps2sdk)** by the ps2dev community, for the
open SIO2MAN, PADMAN, MCMAN, MCSERV, MTAPMAN and LIBSD drivers bundled in the ROM
(Academic Free License 2.0), and for the [ps2dev toolchain](https://github.com/ps2dev/ps2dev)
used to build them.

**[PCSX2](https://github.com/PCSX2/pcsx2)**, the emulator this BIOS targets and is
tested in.

**Documentation** that makes this work possible:
[ps2tek](https://israpps.github.io/ps2tek) for the boot process and hardware,
the [PS2 Developer Wiki](https://psdevwiki.com/ps2/) for ROM contents, and the
[Linux for PS2](https://github.com/frno7/linux) project for its ROMDIR and IOP
module documentation.

**[LLVM](https://llvm.org)**, used to build the BIOS.

## License

HIKARI-OPENPS2bios is licensed under the [MIT License](LICENSE).

- Copyright (c) 2026 Tamariba Devs (OpenPS2BIOS)
- Copyright (c) 2026 hikari1965 (HIKARI-OPENPS2bios changes)

The bundled ps2sdk drivers in `third_party/ps2sdk` keep their own licence, the
[Academic Free License 2.0](third_party/ps2sdk/LICENSE).

This project is not affiliated with or endorsed by Sony Interactive Entertainment.
"PlayStation" and "PS2" are trademarks of Sony Interactive Entertainment Inc.
