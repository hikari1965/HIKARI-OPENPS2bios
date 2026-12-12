# HIKARI BIOS roadmap

Based on the project's research report ("Open-source PS2 BIOS for PCSX2 -
research report", December 2026). Each phase has a pass test.

| # | Phase | Contents | Pass test | State |
|---|---|---|---|---|
| 1 | Tooling | ROMDIR packer, ROMVER, 4 MiB image, PCSX2 runner, log capture | PCSX2 lists the ROM as a BIOS and boots it | **Done (0.1)** |
| 2 | Boot to homebrew | EE kernel syscalls (threads, semaphores, interrupts, DMA handlers, SIF), IOP kernel (SYSMEM, LOADCORE, INTRMAN, THBASE), SIF, EELOAD | ps2sdk samples and uLaunchELF run | **In progress (0.3: syscalls, threads, interrupts)** |
| 3 | Boot to disc | CDVDMAN/CDVDFSV, SYSTEM.CNF parsing, LoadExecPS2 with arguments | Games reach the title screen | |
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
   Still open in this group: alarms (SetAlarm), the default TLB mappings
   games expect (kuseg RAM, uncached and accelerated mirrors, scratchpad).
3. IOP side: give the IOP its own kernel file in ROMDIR and boot SYSMEM and
   LOADCORE equivalents; then SIF DMA and SIF RPC between the CPUs.
4. EELOAD: load an ELF from `host:` (PCSX2's `-elf`) and run it, so ps2sdk
   samples become the test suite.
5. Differential testing: run the same test ELFs on a retail BIOS you dumped
   yourself (biosdrain) and on HIKARI BIOS; compare results, never code.

## Open questions

1. Will the PCSX2 team accept hooks that help a replacement BIOS?
2. Real-hardware boot: adds RDRAM / memory controller init and proper cache
   set-up. Emulator-only for now (see TODO in `src/reset/reset_ee.c`).
