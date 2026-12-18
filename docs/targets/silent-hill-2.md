# Target game: Silent Hill 2 (NTSC-U, SLUS-202.28)

Black-box observations from booting the game in PCSX2 2.8.2 on a retail
SCPH-39001 BIOS (v1.60, dumped by the user) on 2026-12-11. Only the game's
requests and PCSX2's own HLE log lines were recorded; the BIOS was not
disassembled (docs/CLEAN-ROOM.md). Result on retail BIOS: main menu
("NEW GAME / OPTION") reached within about 90 seconds, fast boot on.

## Disc facts

| Item | Value |
|---|---|
| SYSTEM.CNF | `BOOT2 = cdrom0:\SLUS_202.28;1`, `VER = 2.01`, `VMODE = NTSC` |
| Main ELF | 3,147,928 bytes, one load segment 0x00100000-0x002FF600, entry 0x00100008, gp 0 |
| PCSX2 CRC | FE06A030 (PCSX2's GameDB has 4 patches and an EE cycle-rate speedhack for it) |

## What the game asks of the BIOS, in order

1. **Boot.** The BIOS reads SYSTEM.CNF and loads the BOOT2 ELF from cdrom0
   (needs CDVDMAN, CDVDFSV and an ISO9660 reader on the IOP), then restarts
   the EE kernel state without clearing memory and jumps to the entry point.
2. **IOP reboot #1 (update).** The game asks the IOP to reboot with an
   updated module set (an IOPRP image from the disc). Modules registered
   afterwards: CDVDMAN, SECRMAN, SIO2MAN, MCMAN.
3. **IOP reboot #2.** A second reboot brings newer kernel libraries:
   IOMAN 1.04, MODLOAD 1.05, SYSCLIB 1.03, TIMRMAN 1.02, STDIO 1.03, then
   SIFCMD, CDVDMAN, CDVDFSV, SECRMAN, EESYNC. Our IOP kernel must provide
   these library names and versions (or newer), with the same exports.
4. **Game modules from disc** (`LoadModule` on cdrom0), in order:

| # | Module | Library registered | Purpose |
|---|---|---|---|
| 1 | IOPMODULES/SIO2MAN.IRX | sio2man 2.03 | SIO2 bus |
| 2 | IOPMODULES/PADMAN.IRX | padman 2.03 | Controllers |
| 3 | IOPMODULES/MCMAN.IRX | mcman 2.06 | Memory card driver (returns 2 = stay resident, no exports needed by load) |
| 4 | IOPMODULES/MCSERV.IRX | mcserv 2.01 | Memory card RPC server |
| 5 | IOPMODULES/LIBSD.IRX | libsd 1.05 | SPU2 sound library |
| 6 | IOPMODULES/SDRDRV.IRX | sdrdrv 1.01 | Sound RPC driver |
| 7 | IOPSOUND/SD_CD.IRX | sd_cd 1.02 | Game's CD sound streaming |
| 8 | IOPSOUND/SDSTR.IRX | sdstr 2.05 | Sound streaming |
| 9 | IOPSOUND/SOUNDCD.IRX | (none) | Game sound driver |

   Because the game ships its own pad, memory card and sound modules, the
   BIOS must load and link the game's IRX files correctly (roadmap phase 4)
   rather than substitute built-in versions.
5. **Video.** The game sets NTSC 640x448 interlaced, FIELD mode (seen by
   PCSX2 through `SetGsCrt`, about 7.5 s after boot).
6. **Controller.** Pad initialised as DualShock 2 with analog lock and
   pressure-sensitive buttons enabled.
7. **EE syscalls.** The ELF statically links the full syscall stub library
   (numbers 0-131 and the negative interrupt-context variants), so a static
   scan cannot say which are used. Next step: log them at run time from
   HIKARI BIOS's own syscall dispatcher. `SetSyscall` (116) appears 6
   times: the game's SDK installs its own syscall entries, which the
   kernel must support.

## Milestones for HIKARI BIOS

| Milestone | Needs | Roadmap phase |
|---|---|---|
| ELF loads and runs | IOP CDVD + ISO9660, SIF, EELOAD-style loader, EE syscalls | 2-3 |
| Survives both IOP reboots | UDNL/IOPRP handling, LOADCORE linking, the library versions above | 4 |
| Logos and main menu | Game IRX modules (sound, pad), GS/VSync syscalls | 4-5 |
| Play and save | MCMAN/MCSERV path, pad, NVM language/clock | 5 |

## On HIKARI BIOS (0.5, local trace, 2026-12-11)

How: `tests/trace_sh2.sh (make TRACE=1 BOOTELF=local/SLUS_202.28)` packs the game's main
program (extracted from the user's own disc, never committed) as
rom0:BOOTELF, and the kernel logs every syscall. Observation only.

EE kernel calls, in order, until the game needs the IOP:
1. SetupThread, SetupHeap, CreateSema x2.
2. SetSyscall used to install the game's own kernel-mode helpers: 0x83, then
   0x5A (a copy routine) to place code at 0x80076000 and 0x80075000, then
   0x5B to compute entry points in that code, installed as syscalls 0xFC-0xFF,
   0x08, 0x54-0x59. One request (0x12C) is above 255 and ignored.
   **Consequence:** kernel RAM 0x80075000-0x80076FFF must be free once a
   program runs. HIKARI only uses it for the boot stack, before ExecPS2.
3. A helper thread (CreateThread/StartThread/WaitSema), Get/SetOsdConfigParam.
4. ChangeThreadPriority, semaphores, AddIntcHandler for causes 2 and 3
   (VBlank start/end), with iReferSemaStatus from the handlers.
5. SIF start-up: SifSetDChain, AddDmacHandler(5), EnableDmac(5),
   SifGetReg(0x80000000), then polls SifGetReg(4) (SMFLAG) waiting for the
   IOP to say it is ready. **This is where it stops today.**

Next requirement: an IOP kernel that boots, sets SMFLAG, and answers SIF
RPC (then the module set listed above, loaded from cdrom0:).

## On HIKARI BIOS 0.6 (local trace, 2026-12-11)

With the IOP kernel the game continues:
1. SIF start-up: reads SifGetReg(SYSREG_SUBADDR) = 0, waits for
   SMFLAG.CMDINIT, reads the IOP's command buffer address (SMCOM), stores
   it and its own command data address in software registers, sends
   INIT_CMD (opt 0) with SifSetDma.
2. RPC start-up: SifGetReg(SYSREG_RPCINIT) = 0, sends INIT_CMD (opt 1),
   waits for software register 0 (set by the IOP's SET_SREG reply), then
   SifSetReg(SYSREG_RPCINIT, 1).
3. First RPC: CreateSema, bind to server **0x80000592** (CD/DVD start-up in
   the public ps2sdk headers), then WaitSema for the answer. **Stops here.**

Bug found on the way: the game's SIF0 interrupt handler copies packets with
128-bit loads/stores on its stack; our kernel called it with an 8-byte
aligned stack and the copy corrupted itself. Fixed in 0.6.

## On HIKARI BIOS 0.7 (local trace, 2026-12-12)

With RPC, CD/DVD start-up and LOADFILE servers the game gets much further:
1. CD/DVD start-up (0x80000592 init, 0x8000059A disk ready, 0x80000593
   function 0x22 sceCdMmode).
2. **IOP reboot**: RESET_CMD "rom0:UDNL cdrom0:\IOP\MODULES\IOPRP242.IMG;1"
   (HIKARI: soft reboot, image not loaded).
3. SIF/RPC/CD start-up again, then LOADFILE (0x80000006): GET_VERSION
   (0xFF) once. **The answer must be "2420"** (four ASCII digits read as a
   little-endian word): with "3100", 0x0101 or no answer the game's library
   refuses every load without contacting the IOP and the game retries 20
   times ("sh_cdvd.c:314> %s: can't load iop").
4. The 9 module loads in retail order, then sceCdSearchFile
   \IOP\SOUND\SOUND.DAT;1 (0x80000597), then a bind to 0x80000701 (the sound
   driver SDRDRV's server) - **stops here**: the modules are not really
   loaded yet.

### IOPRP242.IMG (on the disc, IOP/MODULES/)
ROMDIR names: RESET ROMDIR EXTINFO LOADCORE SIFCMD SIFMAN THREADMAN IOMAN
MODLOAD FILEIO CDVDMAN CDVDFSV LOADFILE TIMEMANI ROMDRV EESYNC SYSCLIB STDIO.
EXTINFO versions: LOADFILE 2.1 (2001-09-25), CDVDMAN/CDVDFSV 2.19, SIFCMD
2.7, MODLOAD 2.5, LOADCORE 2.2.

### What the 9 game modules import (import tables, linking metadata only)
| Module | Imports |
|---|---|
| SIO2MAN | loadcore intrman stdio dmacman thbase thevent thsemap sysclib |
| PADMAN | sysmem loadcore intrman stdio sio2man thbase thevent sifman sifcmd vblank sysclib |
| MCMAN | loadcore intrman sio2man sysclib stdio thbase thsemap modload ioman secrman cdvdman |
| MCSERV | loadcore intrman sysclib stdio sifman sifcmd thbase thsemap mcman |
| LIBSD | intrman loadcore sifman sysclib thevent |
| SDRDRV | libsd intrman loadcore sifcmd stdio sysclib thbase |
| SD_CD | cdvdman sysmem intrman loadcore sifcmd sifman stdio thbase thsemap vblank |
| SDSTR | libsd sd_cd intrman loadcore thbase thevent thsemap vblank |
| SOUNDCD | libsd sd_cd sdstr sysmem intrman loadcore sifcmd sifman stdio thbase thsemap timrman vblank |

Kernel libraries HIKARI's IOP must export (function numbers used):
cdvdman 4-17 24 28 37 38 39 44 51 75 (22) - dmacman 28 32-35 - intrman 4-9
17 18 23 - ioman 20 21 - loadcore 5 6 7 - modload 13 - secrman 4 5 6 -
sifcmd 14-17 19 22-25 - sifman 5 7 8 29 - stdio 4 - sysclib 8 12 14 17 20 22
23 27 29 30 36 - sysmem 4 14 - thbase 4 5 6 8 10 14 20 22 23 24 26 33-39 -
thevent 4-10 - thsemap 4-9 11 - timrman 4 20 22 23 - vblank 4 6 8 9.
About 112 functions; meanings from ps2sdk's open headers (iop/kernel/include
and each library's exports.tab).

### Module loading facts (measured 2026-12-13, linking metadata only)
- All 9 modules are ELF type 0xFF80 with 2 program headers; relocation types
  used: R_MIPS_32, R_MIPS_26, R_MIPS_HI16, R_MIPS_LO16 only, and every HI16
  is immediately followed by its LO16 (no Sony MHI16 records).
- Every imported library is major version 1 (see the table above for
  minors); modules export: sio2man 2.03, padman 2.03, mcman 2.06,
  mcserv 2.01, libsd 1.05, sdrdrv 1.01, sd_cd 1.02, sdstr 2.05.
- HIKARI 0.8 (local probe `make BUILD=local/probe PROBE_IRX="..."`):
  SIO2MAN loads, links and starts (resident). PADMAN needs sifman, sifcmd,
  vblank; LIBSD needs sifman; MCMAN needs modload, ioman, secrman, cdvdman.

## On HIKARI BIOS 0.9 (local trace, 2026-12-13)

`caffeinate -dims tests/trace_sh2.sh 100`. In order:

1. LOADFILE loads the game's modules from cdrom0: through the IOP's own
   disc reads: SIO2MAN 2.05, PADMAN 4.03, MCMAN 2.1b (adds device "mc"),
   MCSERV 2.0e, LIBSD 3.01, SDRDRV 4.01, SD_CD 0.01, SDSTR 2.05, SOUNDCD
   (kcet sd drv. 1.00). All start (results 0 or 2 = resident).
2. SOUNDCD allocates **two 32-bit IOP timers** (timrman AllocHardTimer
   source 1, 32 bits, prescale 1): with the kernel on timers 4 and 5 only
   one was free ("set_timer: something wrong"). Since 0.9 the kernel uses
   timer 5 only.
3. EE: search IOPSOUNDSOUND.DAT;1 (sector 10885), bind and call the sound
   server **0x80000701** (functions 0xE620, 0x8000, 0x8010, 0x8160,
   0x80E0), IOP heap 0x80000003 alloc 32 KiB, bind 0x00000015 (a server
   of the game's sound driver).
4. CD S-commands 5 (tray), 0x0C (status), 3 (disc type), 4 (error), 0x22
   (media mode); disk ready (0x8000059A, N-command 0x0E); search
   SYSTEM.CNF;1; **sceCdRead into EE memory** (N-command 1, 0x18-byte
   packet: no decryption word); seek (N-command 5).
5. Searches the 11 data archives \DATA\*.MGF (BG, DEMO, CHR, BG2, DEMO2,
   CHR2, ETC, MENU, MOVIE, PIC, SOUND).
6. **Stops**: binds FILEIO **0x80000001** forever (about 13 times a
   second). Next: FILEIO server + ioman file calls + cdrom0: device.

Module import tables (from the modules' linking metadata):
MCMAN: modload 13; ioman 20 21; secrman 4 5 6; cdvdman 51; sio2man 24 25
26 57 59; thbase 33 35 39. MCSERV: mcman 6-16 21-24 26 36-39 42 45 53;
sifcmd 14 17 19 22-25; sifman 5 7 8 29. SD_CD: cdvdman 4-17 24 28 37 38
39 44 75; vblank 6; sifcmd 14 17 19 22. SDSTR: libsd, sd_cd; thbase
35-39; vblank 4. SOUNDCD: timrman 4 20 22 23; sysmem 4 14; thbase 4 6 20
24 26 34 39. SDRDRV: sifcmd 14 15 16 17 19 22.

## On HIKARI BIOS 0.10 (local trace, 2026-12-13/14)

- FILEIO: binds 0x80000001 and calls function 0xFF once (4 bytes in/out).
  Answer -1: the game goes on without FILEIO. Answer "2420": it sends a
  0x418-byte open packet (unknown, newer protocol) and stops.
- EE syscall 0x6F GetOsdConfigParam2 is called (now: zeros).
- Pads: PADMAN 0x80000100/0x80000101, PCSX2 reports "DS2 Config Finished".
  Memory card: MCSERV 0x80000400 function 0xFE.
- SD_CD streams sound data with cdvdman sceCdRead (64-sector chunks into
  IOP memory); the EE reads its archives with N-command reads (1 to 624
  sectors). GXTOI.BIN is searched later.
- **Main menu ("NEW GAME / OPTION") reached** in 1 of 4 traced runs at
  90 s (screenshot local/sh2-main-menu-0.10.png, not in git).
- Plain build (no tracing), 2 runs of 90 s: brightness set-up screen and
  main menu. The movie stall below was seen only in trace builds.
- Other traced runs: movie path (movie archive read at sector ~969227 in 32-sector
  chunks, PCSX2 "FMV started" then "FMV ended" 0.4 s later), one GS
  interrupt (INTC 0) only, two movie threads spin, black screen.
