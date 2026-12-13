// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP DMA channel helpers (the dmacman library).
//
// Sources (behaviour only): ps2tek / psx-spx IOP DMA registers (channel
// n: MADR, BCR, CHCR, TADR at 0xBF801080 + n * 0x10 for n = 0-6 and
// 0xBF801500 + (n - 7) * 0x10 for n = 7-13; DPCR 0xBF8010F0 and DPCR2
// 0xBF801570 hold 4 bits per channel: priority 0-2, enable 3); ps2sdk's
// dmacman header and open reimplementation (function numbers, the
// sceSetSliceDMA register values).

#include <hikari/iop_dmac.h>
#include <hikari/iop_hw.h>
#include <hikari/iop_kernel.h>

#define DPCR 0xBF8010F0u
#define DPCR2 0xBF801570u
#define DICR 0xBF8010F4u
#define DICR2 0xBF801574u
#define CH_OTC 6
#define NUM_CH 13

static u32 ch_base(u32 ch)
{
	return ch < 7 ? 0xBF801080u + ch * 0x10 : 0xBF801500u + (ch - 7) * 0x10;
}

void dmac_ch_set_madr(u32 ch, u32 v) { if (ch < NUM_CH) REG32(ch_base(ch) + 0x0) = v; }
u32 dmac_ch_get_madr(u32 ch) { return ch < NUM_CH ? REG32(ch_base(ch) + 0x0) : 0; }
void dmac_ch_set_bcr(u32 ch, u32 v) { if (ch < NUM_CH) REG32(ch_base(ch) + 0x4) = v; }
u32 dmac_ch_get_bcr(u32 ch) { return ch < NUM_CH ? REG32(ch_base(ch) + 0x4) : 0; }
void dmac_ch_set_chcr(u32 ch, u32 v) { if (ch < NUM_CH) REG32(ch_base(ch) + 0x8) = v; }
u32 dmac_ch_get_chcr(u32 ch) { return ch < NUM_CH ? REG32(ch_base(ch) + 0x8) : 0; }
void dmac_ch_set_tadr(u32 ch, u32 v) { if (ch < NUM_CH) REG32(ch_base(ch) + 0xC) = v; }
u32 dmac_ch_get_tadr(u32 ch) { return ch < NUM_CH ? REG32(ch_base(ch) + 0xC) : 0; }
void dmac_set_dpcr(u32 v) { REG32(DPCR) = v; }
u32 dmac_get_dpcr(void) { return REG32(DPCR); }
void dmac_set_dpcr2(u32 v) { REG32(DPCR2) = v; }
u32 dmac_get_dpcr2(void) { return REG32(DPCR2); }
void dmac_set_dicr(u32 v) { REG32(DICR) = v; }
u32 dmac_get_dicr(void) { return REG32(DICR); }
void dmac_set_dicr2(u32 v) { REG32(DICR2) = v; }
u32 dmac_get_dicr2(void) { return REG32(DICR2); }

int sceSetSliceDMA(u32 ch, void *addr, u32 size, u32 count, int dir)
{
	if (ch >= NUM_CH || ch == CH_OTC)
		return 0;
	dmac_ch_set_madr(ch, (u32)addr & 0xFFFFFFu);
	dmac_ch_set_bcr(ch, (size & 0xFFFF) | (count << 16));
	// direction bit 0 (1 = from memory), slice mode; to memory: + bit 30
	dmac_ch_set_chcr(ch, ((u32)dir & 1) | 0x200 | (dir == 0 ? 0x40000000u : 0));
	return 1;
}

void sceStartDMA(u32 ch)
{
	if (ch < NUM_CH)
		dmac_ch_set_chcr(ch, dmac_ch_get_chcr(ch) | 0x01000000u);
}

// The channel's 4 bits in DPCR / DPCR2.
static void dpcr_update(u32 ch, u32 clear, u32 set)
{
	if (ch > NUM_CH)
		return;
	u32 reg = ch < 7 ? DPCR : DPCR2;
	u32 shift = (ch < 7 ? ch : ch - 7) * 4;
	u32 s = intr_save();
	REG32(reg) = (REG32(reg) & ~(clear << shift)) | (set << shift);
	intr_restore(s);
}

void sceSetDMAPriority(u32 ch, u32 prio)
{
	dpcr_update(ch, 7, prio & 7);
}

void sceEnableDMAChannel(u32 ch)
{
	dpcr_update(ch, 0, 8);
}

void sceDisableDMAChannel(u32 ch)
{
	dpcr_update(ch, 8, 0);
}
