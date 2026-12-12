// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - EE debug output over the SIO TX FIFO.

#include <hikari/ee_hw.h>
#include <hikari/sio.h>

void sio_putc(char c)
{
	REG8(SIO_TXFIFO) = (u8)c;
}

void sio_puts(const char *s)
{
	while (*s)
		sio_putc(*s++);
}

void sio_puthex(u32 v)
{
	static const char digits[] = "0123456789ABCDEF";
	sio_puts("0x");
	for (int shift = 28; shift >= 0; shift -= 4)
		sio_putc(digits[(v >> shift) & 0xF]);
}
