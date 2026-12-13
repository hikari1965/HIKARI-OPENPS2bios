// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP DMA helpers (src/iop/dmacman.c), the dmacman library.
#ifndef HIKARI_IOP_DMAC_H
#define HIKARI_IOP_DMAC_H

#include <hikari/types.h>

void dmac_ch_set_madr(u32 ch, u32 v);
u32 dmac_ch_get_madr(u32 ch);
void dmac_ch_set_bcr(u32 ch, u32 v);
u32 dmac_ch_get_bcr(u32 ch);
void dmac_ch_set_chcr(u32 ch, u32 v);
u32 dmac_ch_get_chcr(u32 ch);
void dmac_ch_set_tadr(u32 ch, u32 v);
u32 dmac_ch_get_tadr(u32 ch);
void dmac_set_dpcr(u32 v);
u32 dmac_get_dpcr(void);
void dmac_set_dpcr2(u32 v);
u32 dmac_get_dpcr2(void);
void dmac_set_dicr(u32 v);
u32 dmac_get_dicr(void);
void dmac_set_dicr2(u32 v);
u32 dmac_get_dicr2(void);
int sceSetSliceDMA(u32 ch, void *addr, u32 size, u32 count, int dir);
void sceStartDMA(u32 ch);
void sceSetDMAPriority(u32 ch, u32 prio);
void sceEnableDMAChannel(u32 ch);
void sceDisableDMAChannel(u32 ch);

#endif
