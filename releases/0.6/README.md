# HIKARI BIOS 0.6

First IOP kernel: the PS2's two processors now talk to each other.

- Reset code starts both CPUs: the IOP loads its own kernel (rom0:IOPKERNEL).
- SIF link: start-up hand-shake (SIFINIT, CMDINIT), EE -> IOP transfers
  (SifSetDma / SifDmaStat syscalls on the EE, IOP DMA channel 10) and
  IOP -> EE transfers (IOP DMA channel 9 into the EE's SIF0 channel).
- IOP answers the system commands: INIT_CMD, CHANGE_SADDR, SET_SREG, and the
  RPC start-up. RPC bind/call requests are logged (no servers yet).
- Fix: program callbacks (interrupt handlers, SetSyscall handlers) now get a
  16-byte aligned stack. SDK code copies data with 128-bit LQ/SQ, which
  ignore the low address bits; with 8-byte alignment it corrupted itself.

Silent Hill 2 (local trace) now gets through SIF and RPC start-up and asks
for its first IOP service (RPC server 0x80000592, CD/DVD start-up).

Verified 2026-12-11 in PCSX2 2.8.2: kernel self-test passed, USERTEST: PASS
(new: SIF start-up, a command each way, stack alignment of callbacks).
