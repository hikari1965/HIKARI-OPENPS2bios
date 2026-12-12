// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP side of the reset code.
//
// Same job as reset_ee.c for the IOP (R3000A): find IOPKERNEL in ROMDIR,
// copy it to its load address in IOP RAM and jump to it. No .data or .bss.

#include <hikari/romdir.h>
#include <hikari/types.h>

#define IOPKERNEL_LOAD 0x80001000u // IOP RAM, kseg0

void reset_iop(void) __attribute__((noreturn));

void reset_iop(void)
{
	romfile_t kernel;

	if (romdir_find(ROM0_BASE, "IOPKERNEL", &kernel) != 0) {
		for (;;) {
		}
	}

	const u32 *src = (const u32 *)kernel.data;
	u32 *dst = (u32 *)IOPKERNEL_LOAD;
	for (u32 i = 0; i < (kernel.size + 3) / 4; i++)
		dst[i] = src[i];

	((void (*)(void))IOPKERNEL_LOAD)();
	for (;;) {
	}
}
