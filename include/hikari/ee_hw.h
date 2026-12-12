// SPDX-License-Identifier: GPL-3.0-or-later
// EE hardware register addresses (uncached kseg1 aliases).
// Sources: ps2tek (EE DMAC, GIF, GS privileged registers, EE SIO).
#ifndef HIKARI_EE_HW_H
#define HIKARI_EE_HW_H

#include <hikari/types.h>

#define REG32(a) (*(volatile u32 *)(a))
#define REG8(a) (*(volatile u8 *)(a))

#define KSEG1(a) ((u32)(a) | 0xA0000000u)
#define PHYS(a) ((u32)(a) & 0x1FFFFFFFu)

// EE SIO: bytes written to the TX FIFO appear in the emulator's EE log.
#define SIO_TXFIFO 0xB000F180u

// GIF
#define GIF_CTRL 0xB0003000u

// DMAC channel 2 (GIF) and global control
#define D2_CHCR 0xB000A000u
#define D2_MADR 0xB000A010u
#define D2_QWC 0xB000A020u
#define D_CTRL 0xB000E000u
#define CHCR_STR (1u << 8)
#define CHCR_DIR_FROM_MEM (1u << 0)

// GS privileged registers (64-bit)
#define GS_PMODE 0xB2000000u
#define GS_SMODE1 0xB2000010u
#define GS_SMODE2 0xB2000020u
#define GS_DISPFB1 0xB2000070u
#define GS_DISPLAY1 0xB2000080u
#define GS_BGCOLOR 0xB20000E0u
#define GS_CSR 0xB2001000u

// 64-bit store for GS privileged registers. The kernel is compiled for
// MIPS-II (32-bit registers), but the R5900 has 64-bit GPRs and SD.
static inline void write64(u32 addr, u64 value)
{
	u32 lo = (u32)value, hi = (u32)(value >> 32);
	__asm__ volatile(
		".set push\n"
		".set mips3\n"
		"dsll32 %0, %0, 0\n"
		"dsrl32 %0, %0, 0\n"
		"dsll32 %1, %1, 0\n"
		"or     %0, %0, %1\n"
		"sd     %0, 0(%2)\n"
		".set pop\n"
		: "+r"(lo), "+r"(hi)
		: "r"(addr)
		: "memory");
}

#endif
