// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - SIF (EE <-> IOP link) kernel calls and system configuration.
//
// Sources: the public ps2tek "SIF" and "DMAC" pages and ps2sdk's sifdma.h /
// osd_config.h headers. SIF registers seen from the EE:
//   0x1000F200 MSCOM   EE -> IOP mailbox (written by the EE)
//   0x1000F210 SMCOM   IOP -> EE mailbox (written by the IOP)
//   0x1000F220 MSFLAG  EE -> IOP flags (EE writes set bits)
//   0x1000F230 SMFLAG  IOP -> EE flags (EE writes clear bits)
// Register numbers in SifSetReg/SifGetReg with bit 31 set are software
// registers kept by the kernel. SIF0 (IOP -> EE) is DMA channel 5.

#include <hikari/ee_exception.h>
#include <hikari/ee_hw.h>

#define A(i) syscall_arg(f, (i))

// Kernel (kseg1) addresses: these work with or without the TLB.
#define SIF_MSCOM 0xB000F200u
#define SIF_SMCOM 0xB000F210u
#define SIF_MSFLAG 0xB000F220u
#define SIF_SMFLAG 0xB000F230u
#define SIF_STAT_SIFINIT 0x10000u

#define D5_CHCR 0xB000C000u // SIF0 channel (IOP -> EE)
#define D5_QWC 0xB000C020u
#define CHCR_CHAIN_TIE_STR 0x184u // MOD=chain, TIE, STR; DIR=0 (to memory)

#define D6_CHCR 0xB000C400u // SIF1 channel (EE -> IOP)
#define D6_QWC 0xB000C420u
#define D6_TADR 0xB000C430u
#define CHCR_FROM_MEM_CHAIN 0x105u // DIR=1, MOD=chain, STR

#define SIF_DMA_INT_I 0x2u
#define SIF_DMA_INT_O 0x4u

#define SOFT_REGS 32
static u32 soft_regs[SOFT_REGS];

// OSD configuration word (ps2sdk ConfigParam bitfield). Default: English,
// 4:3, RGB/SCART off, time zone offset 0, version 2.
static u32 osd_config = (2u << 13) | (1u << 16);

// --- SIF1: SifSetDma -----------------------------------------------------------
//
// Each transfer becomes three quadwords in an EE source chain:
//   CNT tag (QWC=1) + one quadword holding the IOP tag (destination, words)
//   REF tag pointing at the data (REFE for the last transfer).
// The IOP's channel 10 reads the IOP tag, then the data, from the SIF FIFO.
// Sources: ps2tek DMAC/SIF pages; PCSX2's Sif1.cpp for the IOP tag format.

typedef struct {
	u32 src, dest;
	s32 size;
	u32 attr;
} sif_dma_t;

#define MAX_TRANSFERS 32
static u32 sif1_chain[MAX_TRANSFERS * 3][4] ALIGNED(16);
static u32 sif1_id;

static u32 ee_phys(u32 addr)
{
	if ((addr >> 28) == 7) // scratchpad: SPR bit in the DMA tag
		return (addr & 0x3FFFu) | 0x80000000u;
	return addr & 0x0FFFFFFFu; // RAM through any mirror
}

static s32 sif_set_dma(const sif_dma_t *t, s32 count)
{
	if (count <= 0 || count > MAX_TRANSFERS)
		return 0;
	// One chain at a time for now: wait for the previous one.
	// TODO: queue like real hardware instead of waiting.
	while (REG32(D6_CHCR) & CHCR_STR) {
	}

	u32(*q)[4] = (u32(*)[4])((u32)sif1_chain | 0xA0000000u); // uncached
	for (s32 i = 0; i < count; i++, q += 3) {
		u32 qwc = ((u32)t[i].size + 15) / 16;
		int last = i == count - 1;
		q[0][0] = 1 | (1u << 28); // CNT, QWC 1
		q[0][1] = 0;
		q[0][2] = q[0][3] = 0;
		q[1][0] = (t[i].dest & 0xFFFFFFu) | (last || (t[i].attr & SIF_DMA_INT_I) ? 0x80000000u : 0);
		q[1][1] = qwc * 4; // words
		q[1][2] = q[1][3] = 0;
		q[2][0] = qwc | ((last ? 0u : 3u) << 28); // REFE or REF
		q[2][1] = ee_phys(t[i].src);
		q[2][2] = q[2][3] = 0;
	}
	REG32(D6_QWC) = 0;
	REG32(D6_TADR) = ee_phys((u32)sif1_chain);
	REG32(D6_CHCR) = CHCR_FROM_MEM_CHAIN;
	if (++sif1_id == 0)
		sif1_id = 1;
	return (s32)sif1_id;
}

// > 0: queued, 0: in progress, < 0: finished.
static s32 sif_dma_stat(u32 id)
{
	return (id == sif1_id && (REG32(D6_CHCR) & CHCR_STR)) ? 0 : -1;
}

// Boot: tell the IOP the EE side of the SIF is ready.
void sif_boot_init(void)
{
	REG32(SIF_MSFLAG) = SIF_STAT_SIFINIT; // EE writes set bits
}

static u32 hw_reg(u32 reg)
{
	switch (reg) {
	case 1: return SIF_MSCOM;
	case 2: return SIF_SMCOM;
	case 3: return SIF_MSFLAG;
	case 4: return SIF_SMFLAG;
	}
	return 0;
}

static s32 sif_set_reg(u32 reg, u32 value)
{
	if (reg & 0x80000000u) {
		u32 i = reg & 0x7FFFFFFFu;
		if (i < SOFT_REGS)
			soft_regs[i] = value;
		return 0;
	}
	u32 addr = hw_reg(reg);
	if (addr)
		REG32(addr) = value;
	return 0;
}

static s32 sif_get_reg(u32 reg)
{
	if (reg & 0x80000000u) {
		u32 i = reg & 0x7FFFFFFFu;
		return i < SOFT_REGS ? (s32)soft_regs[i] : 0;
	}
	u32 addr = hw_reg(reg);
	return addr ? (s32)REG32(addr) : 0;
}

s32 sys_sif_call(u32 n, ee_frame_t *f, int *handled)
{
	*handled = 1;
	switch (n) {
	case 74: // SetOsdConfigParam(const ConfigParam *)
		if (A(0))
			osd_config = *(const volatile u32 *)A(0);
		return 0;
	case 75: // GetOsdConfigParam(ConfigParam *)
		if (A(0))
			*(volatile u32 *)A(0) = osd_config;
		return 0;
	case 110: // SetOsdConfigParam2(config, size, offset): extended settings bytes
	case 111: // GetOsdConfigParam2(config, size, offset)
	{
		static u8 osd2[128]; // all zero: no extended settings stored
		u32 size = A(1), off = A(2);
		volatile u8 *p = (volatile u8 *)A(0);
		for (u32 i = 0; p && i < size && off + i < sizeof(osd2); i++) {
			if (n == 110)
				osd2[off + i] = p[i];
			else
				p[i] = osd2[off + i];
		}
		return 0;
	}
	case 107: // SifStopDma: stop SIF0 reception (before an IOP reset)
		REG32(D5_CHCR) = 0;
		REG32(D5_QWC) = 0;
		return 0;
	case 118: // SifDmaStat(id)
		return sif_dma_stat(A(0));
	case 119: // SifSetDma(transfers, count)
		return sif_set_dma((const sif_dma_t *)A(0), (s32)A(1));
	case 120: // SifSetDChain: (re)start SIF0 reception in chain mode
		REG32(D5_QWC) = 0;
		REG32(D5_CHCR) = CHCR_CHAIN_TIE_STR;
		return 0;
	case 121: // SifSetReg(reg, value)
		return sif_set_reg(A(0), A(1));
	case 122: // SifGetReg(reg)
		return sif_get_reg(A(0));
	}
	*handled = 0;
	return 0;
}
