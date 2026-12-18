# Clean-room rules

HIKARI BIOS must never contain or derive from Sony code. This is what makes
it legal to share. (Not legal advice.)

**Allowed sources**
- Public hardware documentation: ps2tek, the PS2 dev wiki, Linux PS2 port docs.
- Open-source projects read to understand *behaviour*: ps2sdk, PCSX2, Play!,
  OpenPS2BIOS. Do not copy or translate their code. PCSX2 is GPL, so even
  copying it would force licence terms; the rule is about provenance.
- Observing what a game asks for: syscalls, IOP modules it loads, RPC
  calls, as seen in emulator logs or as numbers in the game's executable.
  Record facts (numbers, names, versions), never copied code.
- Black-box tests against a retail BIOS you dumped from your own console
  (e.g. with biosdrain). Report results only; never commit BIOS files.

**Banned sources**
- Leaked Sony SDKs or documents.
- Disassembly or decompilation of Sony firmware, including matching
  decompilations such as CrystalOSD.
- Sony fonts, logos, images or sounds. All art here is original (the 5x7
  font in `src/ee/font.c` was drawn for this project).
- Encryption keys (KELF / MagicGate).

**Every change** says which sources it used, in the commit message or a
comment beside the code.

**Sources used so far for the SIF / IOP work (0.6)**: ps2tek (SIF, IOP DMA,
memory map); ps2sdk's open reimplementations of sifman/sifcmd/sifrpc and its
public headers (hand-shake order, register values, packet layouts, RPC ids);
PCSX2's Sif0/Sif1/IopMem/IopHwWrite (tag formats on the wire, flag register
write semantics, the IOP console register 0x1F80380C). Read for behaviour
only; no code copied. Kept outside the project in ~/Sources/reference.

**Sources added for the IOP kernel and module loader (0.8)**: ps2sdk's open
headers and reimplementations of intrman, threadman (thbase, thsemap,
thevent), sysmem, loadcore, modload, sysclib, stdio and dmacman, and their
exports.tab files (function numbers, structure layouts, error codes,
behaviour such as "a handler returning 0 is disabled"); PCSX2's IopCounters,
IopHw and IopHwWrite (timer modes, DMA interrupt register semantics as
emulated); ps2tek / psx-spx (IOP interrupt controller, DMA and timer
registers, R3000A exception handling). Linking metadata of the game's own
modules was read for facts only (relocation types used, imported library
names, versions and function numbers). No code copied or translated.

**Sources added for SIF libraries, vblank and disc access (0.9)**: ps2sdk's
open reimplementations and headers of sifman, sifcmd, sifrpc, vblank,
cdvdman, cdvdfsv, timrman, ioman, secrman and modload, its
common/include/libcdvd-rpc.h, libcdvd-common.h and iopheap-common.h, and
ee/kernel/src/iopheap.c (function numbers, packet layouts, return values,
behaviour such as "sceCdSync(1) answers 1 while busy" or the unaligned-ends
block of an EE read); PCSX2's CDVD.cpp / CDVD register handling and
IopCounters (register meanings as emulated: ready/busy/error bits, ISTAT
bit 0 = command complete, DMA 3 settings); ps2tek (CDVD registers, ISO
9660 use). ECMA-119 for ISO 9660. The game's disc is read at run time only
(user's own copy, never committed). No code copied or translated.

**Sources added for ioman / FILEIO (0.10)**: ps2sdk's open ioman
(iop/system/ioman: export numbers, device-name parsing, file table,
errno-style results), iop/fs/fileio and ee/kernel/src/fileio.c (FILEIO
function numbers, packet layouts, the unaligned-read block and its 16/64
byte forms), common/include/fileio-common.h and io_common.h; ps2sdk
kernel.h for GetOsdConfigParam2's arguments; PCSX2's IPU sources only to
read what its "FMV started" log line means. The update image's module
names (IOPRP242.IMG directory) were read as data only. No code copied or
translated.
