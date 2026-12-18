// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - vblank: waiting for and hooking the start and end of the
// vertical blank on the IOP (interrupt lines 0 and 11).
//
// Sources (behaviour only, no code copied): ps2sdk's vblank header,
// exports.tab and open reimplementation (function numbers; handlers
// ordered by priority, lower value first, a handler returning 0 is
// removed; up to 16 handlers; event flag pattern: start-of-vblank sets
// "start" and "vblank" and leaves "start" set until the end of the vblank,
// end-of-vblank sets "end" and "non-vblank" and leaves "end" set until the
// next start; the first VBlank sets bit 0x200 of the system status flag);
// PCSX2's IopCounters (IRQ 0 at vblank start, IRQ 11 at vblank end).
// Our own code.

#include <hikari/iop.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_sif.h>

#define MAX_HANDLERS 16
#define EF_START 1
#define EF_VBLANK 2
#define EF_END 4
#define EF_NONVBLANK 8

typedef struct {
	int (*fn)(void *arg);
	void *arg;
	int priority;
	u32 gp;
} vb_handler_t;

static vb_handler_t lists[2][MAX_HANDLERS];
static int counts[2];
static int vb_ef;
static u32 vblanks;

void *GetVblankInternalData(void)
{
	return 0; // the SDK's internal layout is not reproduced
}

static void run(int edge)
{
	vb_handler_t *l = lists[edge];
	for (int i = 0; i < counts[edge];) {
		if (iop_call_gp((void *)l[i].fn, (u32)l[i].arg, 0, l[i].gp)) {
			i++;
			continue;
		}
		for (int j = i; j < counts[edge] - 1; j++) // returned 0: remove
			l[j] = l[j + 1];
		counts[edge]--;
	}
}

static int vblank_start(void *arg)
{
	(void)arg;
	if (!vblanks++)
		iSetEventFlag(GetSystemStatusFlag(), SSF_VBLANK);
	iSetEventFlag(vb_ef, EF_START | EF_VBLANK);
	iClearEventFlag(vb_ef, EF_START); // keep only "start" (clear the others)
	run(0);
	return 1;
}

static int vblank_end(void *arg)
{
	(void)arg;
	iSetEventFlag(vb_ef, EF_END | EF_NONVBLANK);
	iClearEventFlag(vb_ef, EF_END);
	run(1);
	return 1;
}

void WaitVblankStart(void) { WaitEventFlag(vb_ef, EF_START, WEF_OR, 0); }
void WaitVblankEnd(void) { WaitEventFlag(vb_ef, EF_END, WEF_OR, 0); }
void WaitVblank(void) { WaitEventFlag(vb_ef, EF_VBLANK, WEF_OR, 0); }
void WaitNonVblank(void) { WaitEventFlag(vb_ef, EF_NONVBLANK, WEF_OR, 0); }

// edge 0: start of vblank, 1: end.
int RegisterVblankHandler(int edge, int priority, int (*handler)(void *arg), void *arg)
{
	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	edge = edge ? 1 : 0;
	u32 s = intr_save();
	vb_handler_t *l = lists[edge];
	int n = counts[edge];
	for (int i = 0; i < n; i++) {
		if (l[i].fn == handler) {
			intr_restore(s);
			return KE_FOUND_HANDLER;
		}
	}
	if (n >= MAX_HANDLERS) {
		intr_restore(s);
		return KE_NO_MEMORY;
	}
	int at = 0;
	while (at < n && l[at].priority <= priority)
		at++;
	for (int j = n; j > at; j--)
		l[j] = l[j - 1];
	l[at].fn = handler;
	l[at].arg = arg;
	l[at].priority = priority;
	l[at].gp = iop_get_gp();
	counts[edge]++;
	intr_restore(s);
	return KE_OK;
}

int ReleaseVblankHandler(int edge, int (*handler)(void *arg))
{
	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	edge = edge ? 1 : 0;
	u32 s = intr_save();
	vb_handler_t *l = lists[edge];
	for (int i = 0; i < counts[edge]; i++) {
		if (l[i].fn == handler) {
			for (int j = i; j < counts[edge] - 1; j++)
				l[j] = l[j + 1];
			counts[edge]--;
			intr_restore(s);
			return KE_OK;
		}
	}
	intr_restore(s);
	return KE_NOTFOUND_HANDLER;
}

void vblank_init(void)
{
	iop_event_t ep = { EA_MULTI, 0, 0 };
	vb_ef = CreateEventFlag(&ep);
	RegisterIntrHandler(IOP_IRQ_VBLANK, 1, vblank_start, 0);
	RegisterIntrHandler(IOP_IRQ_EVBLANK, 1, vblank_end, 0);
	EnableIntr(IOP_IRQ_VBLANK);
	EnableIntr(IOP_IRQ_EVBLANK);
}
