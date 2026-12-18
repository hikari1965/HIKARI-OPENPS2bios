# HIKARI BIOS roadmap

Based on the project's research report ("Open-source PS2 BIOS for PCSX2 -
research report", December 2026). Each phase has a pass test.

| # | Phase | Contents | Pass test | State |
|---|---|---|---|---|
| 1 | Tooling | ROMDIR packer, ROMVER, 4 MiB image, PCSX2 runner, log capture | PCSX2 lists the ROM as a BIOS and boots it | **Done (0.1)** |
| 2 | Boot to homebrew | EE kernel syscalls (threads, semaphores, interrupts, DMA handlers, SIF), IOP kernel (SYSMEM, LOADCORE, INTRMAN, THBASE), SIF, EELOAD | ps2sdk samples and uLaunchELF run | **In progress (0.10: ioman + FILEIO; Silent Hill 2 reaches its brightness screen and main menu)** |
| 3 | Boot to disc | CDVDMAN/CDVDFSV, SYSTEM.CNF parsing, LoadExecPS2 with arguments | Games reach the title screen | Started (0.10: CDVDMAN, CDVDFSV, ioman/FILEIO; SH2 main menu reached when booted as rom0:BOOTELF; SYSTEM.CNF boot not yet) |
| 4 | IOP reboot done properly | UDNL loads and links the game's own IOPRP modules | Large compatibility jump | |
| 5 | Playable games | MCMAN/MCSERV, PADMAN/SIO2MAN, NVM language and clock | Play and save in a 20-game test set | |
| 6 | System menu | Original OSD: memory card manager, clock, language, video | | |
| 7 | Extras | PS1 mode, DVD video (rom1), HDD | | |

## Target game

Silent Hill 2 (SLUS-202.28) is the first target game: see
`docs/targets/silent-hill-2.md` for what it needs, measured on a retail
BIOS with `tests/trace_game.sh`.

## Next steps (phase 2)

1. ~~EE exception vectors and a syscall dispatcher; log every unimplemented
   syscall number on the EE console instead of hanging silently.~~ Done in 0.2.
2. ~~EE kernel core: threads, semaphores, INTC/DMAC handlers, `SetGsCrt`
   (PCSX2 watches this syscall to pick the video mode).~~ Done in 0.2-0.3.
   TLB address map done in 0.4. Still open: alarms (SetAlarm).
3. IOP side: ~~own IOP kernel in ROMDIR; SIF DMA both ways; SIF system
   commands and RPC start-up~~ (0.6, polling). Next: RPC bind/call and
   servers, starting with what Silent Hill 2 asks for first (CD/DVD,
   0x80000592), CD/DVD sector reads and ISO 9660, the module loader, IOP
   reboot (SifIopReset), then IOP interrupts and threads.
   0.7: RPC servers, CD/DVD start-up, LOADFILE, soft IOP reboot. 0.8: IOP
   interrupts, threads, sysmem, interrupt-driven SIF, IRX loader and
   built-in libraries; the game's SIO2MAN.IRX runs. 0.9: sifman/sifcmd/
   sifrpc and vblank libraries, IOP disc reads + ISO 9660, cdvdman,
   modload/ioman/secrman/timrman pieces, EE CD read/search servers, IOP
   heap server; all 9 SH2 IOP modules load from the disc and run.
   0.10: ioman (devices, files, tty and cdrom devices), FILEIO server,
   GetOsdConfigParam2; Silent Hill 2 reaches its brightness screen and main
   menu (plain build). Next: input past the menu, then disc boot.
4. ELF loading: done for rom0: in 0.4 (ExecPS2/LoadExecPS2, SetupThread
   arguments). host: and cdrom0: need the IOP side (step 3).
5. Differential testing: run the same test ELFs on a retail BIOS you dumped
   yourself (biosdrain) and on HIKARI BIOS; compare results, never code.

## Open questions

1. Will the PCSX2 team accept hooks that help a replacement BIOS?
2. Real-hardware boot: adds RDRAM / memory controller init and proper cache
   set-up. Emulator-only for now (see TODO in `src/reset/reset_ee.c`).
