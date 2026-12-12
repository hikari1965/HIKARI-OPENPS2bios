// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP kernel main.
//
// Brings the SIF link up and answers the EE's system and RPC commands by
// polling. Interrupts, threads and module loading come next
// (docs/ROADMAP.md, phase 2 step 3).

#include <hikari/iop.h>

void iop_main(void) __attribute__((noreturn));

void iop_main(void)
{
	iop_puts("HIKARI BIOS " HB_VERSION ": IOP kernel started\n");
	sif_init();
	rpc_init();
	cdvd_init();
	loadfile_init();
	sif_cmd_init();
	for (;;)
		sif_poll();
}
