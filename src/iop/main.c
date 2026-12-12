// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP kernel main.
//
// Version 0.6: brings the SIF link up and answers the EE's system commands
// by polling. Interrupts, threads, module loading and RPC servers come next
// (docs/ROADMAP.md, phase 2 step 3).

#include <hikari/iop.h>

void iop_main(void) __attribute__((noreturn));

void iop_main(void)
{
	iop_puts("HIKARI BIOS " HB_VERSION ": IOP kernel started\n");
	sif_init();
	sif_cmd_init();
	for (;;)
		sif_poll();
}
