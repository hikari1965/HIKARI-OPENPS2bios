# ps2sdk IOP drivers

These IRX modules are built from [ps2sdk](https://github.com/ps2dev/ps2sdk)
commit `f59ffda` (2026-12-11) with the ps2dev toolchain (GCC 15.2.0). They are
open, Sony-compatible reimplementations of the controller, memory card,
multitap and sound drivers that a retail BIOS keeps in its ROM. Games that load
these drivers with `rom0:` paths find them here.

ps2sdk is licensed under the Academic Free License 2.0; see `LICENSE` in this
directory. The rest of OpenPS2BIOS stays under the MIT licence.

This is a deliberate difference from upstream OpenPS2BIOS, whose policy is not
to copy ps2sdk code. The fork packs ps2sdk's modules unchanged, as separate ROM
files, so the two licences stay apart.

| ROM name  | File              | ps2sdk source            | Replaces                        |
| --------- | ----------------- | ------------------------ | ------------------------------- |
| SIO2MAN   | sio2man.irx       | iop/sio/sio2man          | Early-ROM SIO2 driver           |
| XSIO2MAN  | sio2man.irx       | iop/sio/sio2man          | Later-ROM SIO2 driver           |
| PADMAN    | padman-1300.irx   | iop/input/padman-1300    | libpad (old) controller driver  |
| XPADMAN   | padman.irx        | iop/input/padman         | libpad2/X controller driver     |
| MCMAN     | mcman-1300.irx    | iop/memorycard/mcman-1300| Early-ROM memory card driver    |
| MCSERV    | mcserv-1300.irx   | iop/memorycard/mcserv-1300| Early-ROM memory card RPC      |
| XMCMAN    | mcman.irx         | iop/memorycard/mcman     | Later-ROM memory card driver    |
| XMCSERV   | mcserv.irx        | iop/memorycard/mcserv    | Later-ROM memory card RPC       |
| XMTAPMAN  | mtapman-1400.irx  | iop/sio/mtapman-1400     | Multitap driver                 |
| LIBSD     | libsd.irx         | iop/sound/libsd          | SPU2 low-level sound library    |

To rebuild them, install the ps2dev toolchain and run `build-drivers.sh`; the
script checks the results against `SHA256SUMS`.

`tools/check_imports.py` verifies that every function these modules import is
exported by the OpenPS2BIOS IOP kernel. `make` runs it before packing the ROM.
