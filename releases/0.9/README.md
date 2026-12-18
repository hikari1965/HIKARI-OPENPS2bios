# HIKARI BIOS 0.9

The IOP now talks to the EE the way game modules expect, and it reads
discs. With your own Silent Hill 2 disc, all nine of the game's IOP modules
(pads, memory card, sound) now load from the disc, link and start. The
game's sound driver answers the EE, and the game goes on to search the disc
for its data archives and read them.

- **SIF libraries for modules** (sifman 1.1, sifcmd 1.1): SIF DMA queue
  with completion callbacks, command handlers, system status flag,
  INIT/RESET/SET_SREG commands, and the full SIF RPC (bind, call, rmode 0
  direct-to-EE replies, RDATA, IOP-side client calls). Module RPC servers
  in their own threads (sceSifRpcLoop).
- **vblank library**: WaitVblankStart/End, RegisterVblankHandler with
  priorities, handlers removed by returning 0.
- **IOP disc access**: N-command sector reads by DMA channel 3 and
  IRQ 2, S-commands (clock, status), ISO 9660 (path lookup, case
  insensitive, ";1" ignored). cdrom0: paths load modules for real.
- **cdvdman library** for modules (sceCdRead/Sync/SearchFile/DiskReady/
  ReadClock/Callback/... , 22 functions).
- **EE CD/DVD servers**: sceCdSearchFile, sceCdRead into EE memory
  (including the unaligned-ends block), disc type, error, tray, status,
  clock, disk ready.
- **IOP heap server** (0x80000003): the EE can allocate IOP memory.
- **Small libraries game modules link against**: modload (13), ioman
  (AddDrv/DelDrv), secrman (memory card hooks; no MagicGate), timrman
  (hardware timers 0-4 for modules).
- The kernel clock and alarms now use only IOP timer 5, so timer 4 is free
  (Silent Hill 2's sound driver needs two 32-bit timers).
- Build fix: `-mno-check-zero-division` (clang put MIPS-II `teq`
  instructions into R3000 code; PCSX2 showed `psxUNK`).

It still cannot play a game. Silent Hill 2 now waits for the FILEIO server
(0x80000001, the EE's fioOpen/fioRead), which comes next.

Verified 2026-12-13 in PCSX2 2.8.2: `make check` OK; IOPTEST: PASS (94
IOP checks, including vblank, SIF, timrman and, with a disc inserted,
three disc-read checks); USERTEST: PASS (incl. RDATA, an RPC server inside
a module, rmode 0 and a module-to-EE command). The Silent Hill 2 trace
(local, your own disc) goes further than 0.8: module loading, the sound
RPC server 0x80000701, the IOP heap and data-archive searches all work.

Clean room: no Sony code, no firmware disassembly. Behaviour from ps2sdk
(sifman, sifcmd, sifrpc, vblank, cdvdman, cdvdfsv, timrman, libcdvd-rpc.h,
iopheap), PCSX2 (CDVD.cpp, IopCounters) and ps2tek. The ROM contains no
Sony or game strings.

SHA-256 hikari-bios-0.9.bin:
0aea8a78f08a266c74aa45155d738e13a1c0611c538e692c69229604b53a1375
