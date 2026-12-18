// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - EE interrupt controller (INTC) and DMAC interrupt handlers.
//
// Hardware (ps2tek): INTC I_STAT 0x1000F000 (write 1 to clear), I_MASK
// 0x1000F010 (write 1 to toggle); it raises Cause.IP2. The DMAC raises
// Cause.IP3; D_STAT 0x1000E010 holds channel status in bits 0-14 (write 1
// to clear) and channel masks in bits 16-30 (write 1 to toggle).
//
// Games register handlers per cause with AddIntcHandler / AddDmacHandler.
// Handlers run in the kernel with EXL cleared and interrupts masked, so they
// can make i-syscalls (iSignalSema, iWakeupThread...).

#include <hikari/ee_exception.h>
#include <hikari/ee_hw.h>
#include <hikari/sio.h>

#define I_STAT 0xB000F000u
#define I_MASK 0xB000F010u
#define D_STAT 0xB000E010u

#define INTC_CAUSES 15
#define DMAC_CHANNELS 15
#define MAX_HANDLERS 128

#define CAUSE_IP2 (1u << 10)
#define CAUSE_IP3 (1u << 11)

typedef struct {
	u8 used;
	u8 enabled;
	u8 dmac; // 0 = INTC chain, 1 = DMAC chain
	u8 cause;
	s16 next; // next handler id in the chain, -1 = end
	u32 fn, arg, gp;
} handler_t;

static handler_t handlers[MAX_HANDLERS];
static s16 intc_head[INTC_CAUSES];
static s16 dmac_head[DMAC_CHANNELS];
static int initialised;

static void init_chains(void)
{
	for (int i = 0; i < INTC_CAUSES; i++)
		intc_head[i] = -1;
	for (int i = 0; i < DMAC_CHANNELS; i++)
		dmac_head[i] = -1;
	initialised = 1;
}

static void run_chain(s16 id, u32 cause, u32 epc)
{
	u32 status = ee_get_status();

	// Let handlers make syscalls: clear EXL; keep interrupts masked (EIE).
	ee_set_status(status & ~(STATUS_EXL | STATUS_EIE));
	for (; id >= 0; id = handlers[id].next) {
		const handler_t *h = &handlers[id];
		if (!h->enabled)
			continue;
		// TODO: check how a handler's return value ends a chain early.
		ee_call_with_gp(h->fn, h->gp, cause, h->arg, epc);
	}
	ee_set_status(status);
}

#ifdef HB_TRACE_SYSCALLS
// make TRACE=1: count interrupts per INTC cause / DMAC channel (with and
// without a registered, enabled handler) and print the counts now and then.
static u32 n_intc[INTC_CAUSES], n_dmac[DMAC_CHANNELS], n_total;

static int has_enabled(s16 id)
{
	for (; id >= 0; id = handlers[id].next)
		if (handlers[id].enabled)
			return 1;
	return 0;
}

static void trace_counts(void)
{
	if (++n_total % 1024)
		return;
	sio_puts("[trace] irq counts intc");
	for (int c = 0; c < INTC_CAUSES; c++) {
		if (!n_intc[c])
			continue;
		sio_putc(' ');
		sio_puthex((u32)c);
		sio_putc(has_enabled(intc_head[c]) ? '*' : ':');
		sio_puthex(n_intc[c]);
	}
	sio_puts(" dmac");
	for (int c = 0; c < DMAC_CHANNELS; c++) {
		if (!n_dmac[c])
			continue;
		sio_putc(' ');
		sio_puthex((u32)c);
		sio_putc(has_enabled(dmac_head[c]) ? '*' : ':');
		sio_puthex(n_dmac[c]);
	}
	sio_puts(" (* = handler) GS CSR ");
	sio_puthex(REG32(0xB2001000u));
	sio_puts(" VIF1 CHCR ");
	sio_puthex(REG32(0xB0009000u));
	sio_puts(" GIF CHCR ");
	sio_puthex(REG32(0xB000A000u));
	sio_puts(" IPU CHCR ");
	sio_puthex(REG32(0xB000B000u));
	sio_putc(' ');
	sio_puthex(REG32(0xB000B400u));
	sio_putc('\n');
}
#define COUNT_INTC(c) (n_intc[c]++)
#define COUNT_DMAC(c) (n_dmac[c]++)
#else
#define COUNT_INTC(c) ((void)0)
#define COUNT_DMAC(c) ((void)0)
#endif

void intc_dispatch(ee_frame_t *f)
{
	if (!initialised)
		init_chains();
#ifdef HB_TRACE_SYSCALLS
	trace_counts();
#endif

	if (f->cause & CAUSE_IP2) {
		u32 pending = REG32(I_STAT) & REG32(I_MASK);
		for (u32 c = 0; c < INTC_CAUSES; c++) {
			if (!(pending & (1u << c)))
				continue;
			REG32(I_STAT) = 1u << c; // acknowledge first, so new ones latch
			COUNT_INTC(c);
			run_chain(intc_head[c], c, f->epc);
		}
	}
	if (f->cause & CAUSE_IP3) {
		u32 stat = REG32(D_STAT);
		u32 pending = stat & (stat >> 16) & 0x7FFF;
		for (u32 ch = 0; ch < DMAC_CHANNELS; ch++) {
			if (!(pending & (1u << ch)))
				continue;
			REG32(D_STAT) = 1u << ch;
			COUNT_DMAC(ch);
			run_chain(dmac_head[ch], ch, f->epc);
		}
	}
}

static s32 add_handler(int dmac, u32 cause, u32 fn, s32 next, u32 arg, u32 gp)
{
	s16 *heads = dmac ? dmac_head : intc_head;
	u32 limit = dmac ? DMAC_CHANNELS : INTC_CAUSES;

	if (!initialised)
		init_chains();
	if (cause >= limit || fn == 0)
		return -1;
	for (s16 id = 1; id < MAX_HANDLERS; id++) { // ids start at 1
		handler_t *h = &handlers[id];
		if (h->used)
			continue;
		h->used = 1;
		h->enabled = 1;
		h->dmac = (u8)dmac;
		h->cause = (u8)cause;
		h->fn = fn;
		h->arg = arg;
		h->gp = gp;
		h->next = -1;
		// TODO: confirm the meaning of 'next'. Here: -1 = add at the head,
		// anything else = add at the end.
		if (next == -1 || heads[cause] < 0) {
			h->next = heads[cause];
			heads[cause] = id;
		} else {
			s16 last = heads[cause];
			while (handlers[last].next >= 0)
				last = handlers[last].next;
			handlers[last].next = id;
		}
		return id;
	}
	return -1;
}

static s32 remove_handler(int dmac, u32 cause, s32 id)
{
	s16 *heads = dmac ? dmac_head : intc_head;
	u32 limit = dmac ? DMAC_CHANNELS : INTC_CAUSES;

	if (cause >= limit || id <= 0 || id >= MAX_HANDLERS || !handlers[id].used)
		return -1;
	s16 *link = &heads[cause];
	while (*link >= 0 && *link != id)
		link = &handlers[*link].next;
	if (*link != id)
		return -1;
	*link = handlers[id].next;
	handlers[id].used = 0;
	return id;
}

// Enable/disable an INTC cause or a DMAC channel mask; returns 1 if it changed.
static s32 set_intc_mask(u32 cause, int enable)
{
	if (cause >= INTC_CAUSES)
		return -1;
	int on = (REG32(I_MASK) >> cause) & 1;
	if (on == enable)
		return 0;
	REG32(I_MASK) = 1u << cause; // toggle
	return 1;
}

static s32 set_dmac_mask(u32 ch, int enable)
{
	if (ch >= DMAC_CHANNELS)
		return -1;
	int on = (REG32(D_STAT) >> (16 + ch)) & 1;
	if (on == enable)
		return 0;
	REG32(D_STAT) = 1u << (16 + ch); // toggle
	return 1;
}

static s32 set_handler_enabled(s32 id, int enable)
{
	if (id <= 0 || id >= MAX_HANDLERS || !handlers[id].used)
		return -1;
	handlers[id].enabled = (u8)enable;
	return 0;
}

#define A(i) syscall_arg(f, (i))

s32 sys_intc_call(u32 n, ee_frame_t *f, int *handled)
{
	u32 caller_gp = f->gpr[28].w[0];
	*handled = 1;

	switch (n) {
	case 16: // AddIntcHandler(cause, handler, next[, arg])
		return add_handler(0, A(0), A(1), (s32)A(2), A(3), caller_gp);
	case 17: // RemoveIntcHandler(cause, id)
		return remove_handler(0, A(0), (s32)A(1));
	case 18: // AddDmacHandler(channel, handler, next[, arg])
		return add_handler(1, A(0), A(1), (s32)A(2), A(3), caller_gp);
	case 19: // RemoveDmacHandler(channel, id)
		return remove_handler(1, A(0), (s32)A(1));
	case 20: // _EnableIntc
	case 26: // _iEnableIntc
		return set_intc_mask(A(0), 1);
	case 21: // _DisableIntc
	case 27: // _iDisableIntc
		return set_intc_mask(A(0), 0);
	case 22: // _EnableDmac
	case 28: // _iEnableDmac
		return set_dmac_mask(A(0), 1);
	case 23: // _DisableDmac
	case 29: // _iDisableDmac
		return set_dmac_mask(A(0), 0);
	case 92: // EnableIntcHandler(id)
	case 94: // EnableDmacHandler(id)
		return set_handler_enabled((s32)A(0), 1);
	case 93: // DisableIntcHandler(id)
	case 95: // DisableDmacHandler(id)
		return set_handler_enabled((s32)A(0), 0);
	}
	*handled = 0;
	return 0;
}

// ExecPS2: drop every handler and mask every source.
void intc_reset(void)
{
	for (int i = 0; i < MAX_HANDLERS; i++)
		handlers[i].used = 0;
	init_chains();
	REG32(I_MASK) = REG32(I_MASK); // toggling the set bits clears them
	u32 dmask = REG32(D_STAT) & 0x7FFF0000u;
	REG32(D_STAT) = dmask;
}
