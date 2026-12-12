// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP hardware registers (kseg1 addresses).
// Sources: ps2tek (IOP memory map, IOP DMA, SIF), ps2sdk's public
// iop_mmio_hwport.h / sif_mmio_hwport.h layouts.
#ifndef HIKARI_IOP_HW_H
#define HIKARI_IOP_HW_H

#include <hikari/types.h>

#define REG32(a) (*(volatile u32 *)(a))

// SIF registers as seen from the IOP. IOP writes to MSFLAG clear bits,
// writes to SMFLAG set bits (the reverse of the EE side).
#define IOP_SIF_MSCOM 0xBD000000u
#define IOP_SIF_SMCOM 0xBD000010u
#define IOP_SIF_MSFLAG 0xBD000020u
#define IOP_SIF_SMFLAG 0xBD000030u
#define IOP_SIF_CTRL 0xBD000040u

#define SIF_STAT_SIFINIT 0x10000u
#define SIF_STAT_CMDINIT 0x20000u
#define SIF_STAT_BOOTEND 0x40000u

#define IOP_SBUS_CTRL 0xBF801450u

// DMA controller 2: channel n at 0xBF801500 + (n - 7) * 0x10.
#define IOP_DMA_MADR(base) ((base) + 0x0)
#define IOP_DMA_BCR(base) ((base) + 0x4)
#define IOP_DMA_CHCR(base) ((base) + 0x8)
#define IOP_DMA_TADR(base) ((base) + 0xC)
#define IOP_DMA9 0xBF801520u  // SIF0: IOP -> EE
#define IOP_DMA10 0xBF801530u // SIF1: EE -> IOP
#define IOP_DPCR2 0xBF801570u
#define IOP_DMA_BUSY 0x01000000u

// Byte writes here appear in PCSX2's IOP console.
#define IOP_TTY 0xBF80380Cu

static inline u32 iop_phys(const void *p)
{
	return (u32)p & 0x1FFFFFu; // 2 MiB of IOP RAM
}

#endif
