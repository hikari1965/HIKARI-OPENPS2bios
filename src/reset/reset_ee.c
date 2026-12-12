// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - EE side of the reset code.
//
// Runs straight from ROM (uncached kseg1), before RAM holds anything.
// Finds the EE kernel in ROMDIR, copies it to its load address and jumps to
// it. Must not use .data or .bss: the linker script rejects them.

#include <hikari/romdir.h>
#include <hikari/types.h>

#define EEKERNEL_LOAD 0x80001000u

void reset_ee(void) __attribute__((noreturn));

void reset_ee(void)
{
	romfile_t kernel;

	if (romdir_find(ROM0_BASE, "EEKERNEL", &kernel) != 0) {
		for (;;) {
		}
	}

	const u32 *src = (const u32 *)kernel.data;
	u32 *dst = (u32 *)EEKERNEL_LOAD;
	for (u32 i = 0; i < (kernel.size + 3) / 4; i++)
		dst[i] = src[i];

	// TODO(real hardware): write back the D-cache and invalidate the
	// I-cache here. PCSX2 does not emulate EE caches by default, and this
	// BIOS targets emulators for now (docs/ROADMAP.md, open question 2).

	((void (*)(void))EEKERNEL_LOAD)();
	for (;;) {
	}
}
