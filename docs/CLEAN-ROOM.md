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
