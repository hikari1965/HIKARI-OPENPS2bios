// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - sifman: SIF DMA from the IOP to the EE (channel 9, SIF0),
// the SIF flag and address registers.
//
// Sources (behaviour only, no code copied): ps2tek (SIF registers, IOP
// DMA); ps2sdk's sifman header, exports.tab and open reimplementation
// (function numbers; the transfer id returned by sceSifSetDma and what
// sceSifDmaStat answers: > 0 queued, 0 being sent, < 0 done; transfers
// queued while the channel is busy start from the completion interrupt);
// PCSX2's Sif0 emulation (tag format on the wire).
//
// Design (ours): two tag lists. Requests are appended to the list being
// filled; when the channel is idle that list is started and the other one
// becomes the list being filled. The channel 9 interrupt runs completion
// callbacks of the finished list and starts the next one.
//
// Tag entry (IOP side, 4 words): IOP address (bit 31 = last entry, bit 30
// = interrupt the IOP), word count, then the EE's own DMA tag: quadword
// count | ID CNT (1 << 28) | IRQ (bit 31), and the EE address.

#include <hikari/iop.h>
#include <hikari/iop_hw.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_sif.h>
#include <hikari/libc.h>

#define MAX_TAGS 32
#define MAX_CBS 32
#define DICR2 0xBF801574u
#define DICR2_FLAG_CH9 0x04000000u // channel 9 completion flag (bit 24 + 2)

typedef struct {
	u32 data, words, ee_tag, ee_addr;
} sif0_tag_t;

typedef struct {
	void (*fn)(void *);
	void *arg;
	u32 gp;
} sif_cb_t;

typedef struct {
	sif0_tag_t tags[MAX_TAGS + 1]; // + a zero entry after the last
	sif_cb_t cbs[MAX_CBS];
	int ntags, ncbs;
} tag_list_t;

static tag_list_t lists[2] ALIGNED(16);
static tag_list_t *filling = &lists[0], *running;
static u16 started; // lists started so far (the high half of a transfer id)
static int inited;

static sif_cb_t intr_handler; // sceSifSetDmaIntrHandler
static sif0_tag_t one_tag[2] ALIGNED(16);

static int channel_busy(void)
{
	return (REG32(IOP_DMA_CHCR(IOP_DMA9)) & IOP_DMA_BUSY) != 0;
}

static void start_chain(const void *list)
{
	if (!(REG32(IOP_SIF_CTRL) & 0x20))
		REG32(IOP_SIF_CTRL) = 0x20; // the control register toggles bits
	REG32(IOP_DMA_CHCR(IOP_DMA9)) = 0;
	REG32(IOP_DMA_TADR(IOP_DMA9)) = iop_phys(list);
	REG32(IOP_DMA_BCR(IOP_DMA9)) = (REG32(IOP_DMA_BCR(IOP_DMA9)) & 0xFFFF0000u) | 0x20;
	REG32(IOP_DMA_CHCR(IOP_DMA9)) = 0x01000701u; // chain to the SIF, start
}

// Start the list being filled (interrupts off, channel idle).
static void start_filling(void)
{
	tag_list_t *l = filling;
	memset(&l->tags[l->ntags], 0, sizeof(l->tags[0]));
	running = l;
	filling = l == &lists[0] ? &lists[1] : &lists[0];
	filling->ntags = 0;
	filling->ncbs = 0;
	started++;
	start_chain(l->tags);
}

static int can_start(void)
{
	// Not while a finished list waits for its interrupt (its callbacks).
	return !channel_busy() && !(REG32(DICR2) & DICR2_FLAG_CH9);
}

static void call_cb(const sif_cb_t *c)
{
	if (c->fn)
		iop_call_gp((void *)c->fn, (u32)c->arg, 0, c->gp);
}

static int sif0_interrupt(void *arg)
{
	(void)arg;
	call_cb(&intr_handler);
	if (running) {
		for (int i = 0; i < running->ncbs; i++)
			call_cb(&running->cbs[i]);
		running->ncbs = 0;
		running = 0;
	}
	if (filling->ntags && !channel_busy())
		start_filling();
	return 1;
}

static u32 qwords(u32 bytes)
{
	return (bytes + 15) / 16;
}

static void fill_tag(sif0_tag_t *t, const sif_dma_transfer_t *d)
{
	u32 qwc = qwords((u32)d->size);
	t->data = iop_phys(d->src) | (d->attr & SIF_DMA_INT_I ? 0x40000000u : 0);
	t->words = qwc * 4;
	t->ee_tag = qwc | (1u << 28) | (d->attr & SIF_DMA_INT_O ? 0x80000000u : 0);
	t->ee_addr = (u32)d->dest & 0x1FFFFFFFu;
}

static u32 set_dma(const sif_dma_transfer_t *dmat, int count, void (*cb)(void *), void *arg)
{
	if (count <= 0)
		return 0;
	u32 s = intr_save();
	tag_list_t *l = filling;
	if (l->ntags + count > MAX_TAGS || (cb && l->ncbs >= MAX_CBS)) {
		intr_restore(s);
		return 0; // full: the caller tries again later
	}
	u32 first = (u32)l->ntags;
	if (l->ntags)
		l->tags[l->ntags - 1].data &= ~0x80000000u;
	for (int i = 0; i < count; i++)
		fill_tag(&l->tags[l->ntags++], &dmat[i]);
	l->tags[l->ntags - 1].data |= 0x80000000u; // last entry
	if (cb) {
		l->cbs[l->ncbs].fn = cb;
		l->cbs[l->ncbs].arg = arg;
		l->cbs[l->ncbs].gp = iop_get_gp();
		l->ncbs++;
	}
	u32 id = (u32)started << 16 | (first & 0xFF) << 8 | ((u32)count & 0xFF);
	if (can_start())
		start_filling();
	intr_restore(s);
	return id;
}

int sceSifSetDma(sif_dma_transfer_t *dmat, int count)
{
	return (int)set_dma(dmat, count, 0, 0);
}

u32 sceSifSetDmaIntr(sif_dma_transfer_t *dmat, int count, void (*cb)(void *arg), void *arg)
{
	return set_dma(dmat, count, cb, arg);
}

int sceSifDmaStat(int trid)
{
	u32 s = intr_save();
	u16 list = (u16)((u32)trid >> 16);
	int r;
	if (list == started && filling->ntags)
		r = 1; // still queued
	else if ((u16)(list + 1) == started && (channel_busy() || (REG32(DICR2) & DICR2_FLAG_CH9)))
		r = 0; // being sent
	else
		r = -1; // done
	intr_restore(s);
	return r;
}

// One transfer, outside the queue (the caller makes sure the channel is free).
void sceSifSetOneDma(sif_dma_transfer_t dmat)
{
	fill_tag(&one_tag[0], &dmat);
	one_tag[0].data |= 0x80000000u;
	memset(&one_tag[1], 0, sizeof(one_tag[1]));
	start_chain(one_tag);
}

void sceSifSetDmaIntrHandler(void (*handler)(void *arg), void *arg)
{
	u32 s = intr_save();
	intr_handler.fn = handler;
	intr_handler.arg = arg;
	intr_handler.gp = iop_get_gp();
	intr_restore(s);
}

void sceSifResetDmaIntrHandler(void)
{
	sceSifSetDmaIntrHandler(0, 0);
}

int sceSifDma0Sending(void)
{
	return channel_busy() ? IOP_DMA_BUSY : 0;
}

int sceSifIsSending(void)
{
	return sceSifDma0Sending();
}

void sceSifDma0Sync(void)
{
	while (channel_busy()) {
	}
}

void sceSifSendSync(void)
{
	sceSifDma0Sync();
}

// Plain block transfers (no tags) on channel 9 / 10.
static void block_transfer(u32 ch, u32 ctrl_bit, void *addr, int size, u32 chcr)
{
	u32 words = ((u32)size + 3) / 4;
	if (!(REG32(IOP_SIF_CTRL) & ctrl_bit))
		REG32(IOP_SIF_CTRL) = ctrl_bit;
	REG32(IOP_DMA_CHCR(ch)) = 0;
	REG32(IOP_DMA_MADR(ch)) = (u32)addr & 0xFFFFFFu;
	REG32(IOP_DMA_BCR(ch)) = ((words + 31) / 32) << 16 | 0x20;
	REG32(IOP_DMA_CHCR(ch)) = chcr;
}

void sceSifDma0Transfer(void *addr, int size, int mode)
{
	(void)mode;
	block_transfer(IOP_DMA9, 0x20, addr, size, 0x01000201u);
}

void sceSifDma1Transfer(void *addr, int size, int mode)
{
	block_transfer(IOP_DMA10, 0x40, addr, size, 0x01000200u | (mode & 0x10 ? 0x40000000u : 0));
}

int sceSifDma1Sending(void)
{
	return REG32(IOP_DMA_CHCR(IOP_DMA10)) & IOP_DMA_BUSY;
}

void sceSifDma1Sync(void)
{
	while (sceSifDma1Sending()) {
	}
}

void sceSifDma2Init(void)
{
	// SIF2 (channel 2, PS1 mode / debugging): not used by HIKARI.
}

// The flag registers can change under us: read until two reads agree.
static u32 stable_read(u32 reg)
{
	u32 a, b;
	do {
		a = REG32(reg);
		b = REG32(reg);
	} while (a != b);
	return a;
}

u32 sceSifGetMSFlag(void) { return stable_read(IOP_SIF_MSFLAG); }
u32 sceSifGetSMFlag(void) { return stable_read(IOP_SIF_SMFLAG); }

u32 sceSifSetMSFlag(u32 val)
{
	REG32(IOP_SIF_MSFLAG) = val; // IOP side: clears these bits
	return sceSifGetMSFlag();
}

u32 sceSifSetSMFlag(u32 val)
{
	REG32(IOP_SIF_SMFLAG) = val; // IOP side: sets these bits
	return sceSifGetSMFlag();
}

u32 sceSifGetMainAddr(void) { return REG32(IOP_SIF_MSCOM); }
u32 sceSifGetSubAddr(void) { return REG32(IOP_SIF_SMCOM); }

u32 sceSifSetSubAddr(u32 addr)
{
	REG32(IOP_SIF_SMCOM) = addr;
	return sceSifGetSubAddr();
}

// Pulse the SBUS interrupt line to the EE.
void sceSifIntrMain(void)
{
	u32 v = REG32(IOP_SBUS_CTRL);
	REG32(IOP_SBUS_CTRL) = v | 2;
	REG32(IOP_SBUS_CTRL) = v & ~2u;
}

int sceSifCheckInit(void)
{
	return inited;
}

// The kernel brings the SIF up at boot (src/iop/sifcmd.c, sif_init), so a
// module calling this finds it done.
void sceSifInit(void)
{
	if (!inited)
		sif_init();
}

void sifman_init(void)
{
	REG32(IOP_DMA_CHCR(IOP_DMA9)) = 0;
	RegisterIntrHandler(IOP_IRQ_DMA_SIF0, 1, sif0_interrupt, 0);
	EnableIntr(IOP_IRQ_DMA_SIF0);
}

void sifman_set_inited(void)
{
	inited = 1;
}
