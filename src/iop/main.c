// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP kernel main.
//
// Sets up interrupts, memory and threads, brings the SIF link up, then
// becomes the idle thread. EE commands arrive by interrupt; RPC servers run
// in the SIF RPC thread (src/iop/sif.c). Built-in libraries are
// registered for modules to link against (src/iop/exports.c).

#include <hikari/iop.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_loadcore.h>
#include <hikari/iop_sif.h>
#include <hikari/iop_cdrom.h>
#include <hikari/iop_ioman.h>

void iop_main(void) __attribute__((noreturn));

void iop_main(void)
{
	iop_puts("HIKARI BIOS " HB_VERSION ": IOP kernel started\n");
	intr_init();
	sysmem_init();
	thread_init();
	loadcore_init();
	sifman_init();
	vblank_init();
	sif_init();
	sifcmd_init();
	sifrpc_init();
	cdrom_init();
	ioman_init();
	cdvd_init();
	loadfile_init();
	fileio_init();
	sif_cmd_init();
	iop_selftest();
	thread_start_scheduler();
}
