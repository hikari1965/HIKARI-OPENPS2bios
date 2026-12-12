# HIKARI BIOS 0.4

Adds the address map games expect (TLB) and an ELF program loader.

- TLB: main RAM at 0x00000000 (cached), 0x20000000 (uncached) and
  0x30000000 (uncached accelerated); scratchpad at 0x70000000; I/O, VU and
  GS registers at 0x10000000-0x12FFFFFF.
- ExecPS2 and LoadExecPS2 (rom0: files only for now); program arguments are
  handed over through SetupThread the way the PS2 SDK start-up code expects.
- The ROM carries a small test program (rom0:BOOTELF) that the kernel starts
  after its own self-test. It checks arguments, heap, the memory mirrors,
  scratchpad, I/O access and FPU state across thread switches.

Still cannot load from disc (needs the IOP), so it cannot run games yet.

Verified 2026-12-11 in PCSX2 2.8.2: kernel self-test passed, "USERTEST: PASS".
