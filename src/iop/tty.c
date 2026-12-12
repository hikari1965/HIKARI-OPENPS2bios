// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP console output (PCSX2 shows bytes written to IOP_TTY).

#include <hikari/iop.h>
#include <hikari/iop_hw.h>

void iop_putc(char c)
{
	*(volatile u8 *)IOP_TTY = (u8)c;
}

void iop_puts(const char *s)
{
	while (*s)
		iop_putc(*s++);
}

void iop_puthex(u32 v)
{
	iop_puts("0x");
	for (int i = 28; i >= 0; i -= 4)
		iop_putc("0123456789ABCDEF"[(v >> i) & 15]);
}
