# HIKARI BIOS 0.10

The IOP now has a file system layer (ioman) and the EE's file server
(FILEIO). With these, and with the game's main program started from the
ROM as a test set-up, Silent Hill 2 (from your own disc) went further than
ever. It configured the pads, started the memory card server, streamed its
sound from the disc and loaded its data. In both runs of the normal build
it showed its own screens after 90 s: the brightness set-up and the main
menu ("NEW GAME / OPTION").

- **ioman**: device table, file table, `device[unit]:name` paths,
  io_open .. io_format and AddDrv/DelDrv for module drivers (the game's
  MCMAN registers "mc"). Built-in devices: "tty" (console) and "cdrom"
  (ISO 9660, read only).
- **FILEIO server** (0x80000001): open, close, read, write, lseek, ioctl,
  remove, mkdir, rmdir, dopen, dclose, dread, getstat, chstat, format.
  Reads into EE memory handle unaligned buffers the way the EE library
  expects.
- **Disc**: without a disc, opens fail at once instead of after 30 s.
- **EE kernel**: GetOsdConfigParam2 / SetOsdConfigParam2.
- **Trace tools** for finding where a game stops (see logs/HANDOFF.md).

It still cannot play a game reliably:
- Nothing has been tested past the menu yet.
- With the slower trace build, Silent Hill 2 often stops in its intro movie
  instead. Only one GS interrupt arrives, and the screen stays black.
- The BIOS does not yet boot a disc by itself from SYSTEM.CNF.

The version shows as "USA v00.10" in PCSX2. ROMVER keeps two digits
for the major version and two for the minor, so 0.10 is "0010".

Verified 2026-12-14 in PCSX2 2.8.2: `make check` OK; IOPTEST: PASS and
USERTEST: PASS, with and without a disc inserted. The new FILEIO checks
open, read and stat SYSTEM.CNF;1 through the EE's file server, into an
aligned and an unaligned buffer.

Clean room: no Sony code, no firmware disassembly. Behaviour from ps2sdk
(ioman, fileio, io_common.h, fileio-common.h, kernel.h) and PCSX2, read for
behaviour only. The ROM contains no Sony or game strings. Game files stay
on your own disc and in git-ignored local/ folders.

SHA-256 hikari-bios-0.10.bin:
f6a5a6cc2a226f68be8bbe62ba1adaf2b2d6dec9b83f079418a712dd0d1e7516
