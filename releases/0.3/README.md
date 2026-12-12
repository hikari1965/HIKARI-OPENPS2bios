# HIKARI BIOS 0.3

Adds threads, semaphores and interrupts to the EE kernel. Still no game
loader: it cannot run games.

- Threads: create, start, exit, delete, terminate, priorities, rotate,
  sleep/wakeup, suspend/resume, status, SetupThread/SetupHeap/EndOfHeap.
  Priority scheduling (0 = highest) with no time slicing, plus an idle thread.
- Semaphores: create, delete, signal, wait, poll, status (and i-variants).
- Interrupts: INTC and DMAC handlers (add/remove/enable/disable), cause and
  channel masks. Handlers can call i-syscalls from interrupt context.
- Full context saved per thread: 128-bit GPRs, HI/LO, HI1/LO1, SA, FPU.

**Try it:** copy hikari-bios-0.3.bin into PCSX2's BIOS folder, pick
"USA v00.30" in Settings > BIOS, then System > Start BIOS.

Verified 2026-12-11 in PCSX2 2.8.2: boot self-test passes, including thread
preemption order and three VBlank interrupts waking a waiting thread.
