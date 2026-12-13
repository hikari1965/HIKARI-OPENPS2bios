// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP interrupt manager (the intrman library's functions).
//
// Sources (behaviour only, no code copied): ps2tek / psx-spx (IOP interrupt
// controller I_STAT/I_MASK/I_CTRL, DMA interrupt registers DICR/DICR2);
// ps2sdk's intrman header and open reimplementation (IRQ numbering, return
// codes, "a handler returning 0 disables its interrupt"); PCSX2's IopHw /
// IopHwWrite (write semantics of I_STAT, DICR, DICR2 as emulated).
//
// Interrupt handlers run on the interrupt stack with interrupts disabled.

#include <hikari/iop.h>
#include <hikari/iop_hw.h>
#include <hikari/iop_kernel.h>

#define I_STAT 0xBF801070u // write 0 bits to acknowledge
#define I_MASK 0xBF801074u
#define I_CTRL 0xBF801078u // global enable; reading clears it
#define DICR 0xBF8010F4u   // DMA channels 0-6
#define DICR2 0xBF801574u  // DMA channels 7-12

#define NUM_IRQ 0x40
#define DMA_BERR 0x27

typedef struct {
	int (*handler)(void *arg);
	void *arg;
	u32 gp; // the registering module's gp
} intr_handler_t;

static intr_handler_t handlers[NUM_IRQ];
u32 iop_intr_depth;

u32 intr_save(void)
{
	u32 sr;
	__asm__ volatile("mfc0 %0, $12\n\tnop" : "=r"(sr));
	__asm__ volatile("mtc0 %0, $12\n\tnop\n\tnop" : : "r"(sr & ~1u) : "memory");
	return sr & 1u;
}

void intr_restore(u32 state)
{
	if (state & 1u) {
		u32 sr;
		__asm__ volatile("mfc0 %0, $12\n\tnop" : "=r"(sr));
		__asm__ volatile("mtc0 %0, $12\n\tnop" : : "r"(sr | 1u) : "memory");
	}
}

// --- DMA interrupt enable bits -----------------------------------------------

// DMA irq -> register and bit (16 + n); returns 0 for a non-DMA irq.
static u32 dma_reg(int irq, u32 *bit)
{
	if (irq >= 0x20 && irq <= 0x26) {
		*bit = 1u << (16 + irq - 0x20);
		return DICR;
	}
	if (irq >= 0x28 && irq <= 0x2D) {
		*bit = 1u << (16 + irq - 0x28);
		return DICR2;
	}
	return 0;
}

// Write the low 24 bits (enables), leaving the flags (bits 24-30) alone:
// writing 1 to a flag clears it, writing 0 keeps it.
static void dma_set_enables(u32 reg, u32 enables)
{
	REG32(reg) = enables & 0x00FFFFFFu;
}

// --- intrman API -----------------------------------------------------------

int RegisterIntrHandler(int irq, int mode, int (*handler)(void *arg), void *arg)
{
	(void)mode; // all handlers are called as C functions
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	if (irq < 0 || irq >= NUM_IRQ)
		return KE_ILLEGAL_INTRCODE;
	u32 s = intr_save();
	if (handlers[irq].handler) {
		intr_restore(s);
		return KE_FOUND_HANDLER;
	}
	handlers[irq].handler = handler;
	handlers[irq].arg = arg;
	handlers[irq].gp = iop_get_gp();
	intr_restore(s);
	return KE_OK;
}

int ReleaseIntrHandler(int irq)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	if (irq < 0 || irq >= NUM_IRQ)
		return KE_ILLEGAL_INTRCODE;
	u32 s = intr_save();
	if (!handlers[irq].handler) {
		intr_restore(s);
		return KE_NOTFOUND_HANDLER;
	}
	handlers[irq].handler = 0;
	intr_restore(s);
	return KE_OK;
}

int EnableIntr(int irq)
{
	u32 bit;
	if (irq < 0 || irq >= NUM_IRQ)
		return KE_ILLEGAL_INTRCODE;
	u32 s = intr_save();
	u32 reg = dma_reg(irq, &bit);
	if (reg) {
		u32 v = REG32(reg) & 0x00FFFFFFu;
		dma_set_enables(reg, v | bit | 0x800000u); // + master enable
		REG32(I_MASK) |= 1u << IOP_IRQ_DMA;
	} else if (irq < 0x20) {
		REG32(I_MASK) |= 1u << irq;
	}
	intr_restore(s);
	return KE_OK;
}

int DisableIntr(int irq, int *res)
{
	u32 bit;
	int ret = KE_OK;
	if (irq < 0 || irq >= NUM_IRQ)
		return KE_ILLEGAL_INTRCODE;
	u32 s = intr_save();
	u32 reg = dma_reg(irq, &bit);
	if (reg) {
		u32 v = REG32(reg) & 0x00FFFFFFu;
		if (!(v & bit))
			ret = KE_INTRDISABLE;
		dma_set_enables(reg, v & ~bit);
	} else if (irq < 0x20) {
		if (!(REG32(I_MASK) & (1u << irq)))
			ret = KE_INTRDISABLE;
		REG32(I_MASK) &= ~(1u << irq);
	}
	intr_restore(s);
	if (res)
		*res = ret == KE_OK ? irq : 0;
	return ret;
}

int CpuDisableIntr(void)
{
	return intr_save() ? KE_OK : KE_CPUDI;
}

int CpuEnableIntr(void)
{
	intr_restore(1);
	return KE_OK;
}

int CpuSuspendIntr(int *state)
{
	u32 s = intr_save();
	if (state)
		*state = (int)s;
	return s ? KE_OK : KE_CPUDI;
}

int CpuResumeIntr(int state)
{
	intr_restore((u32)state);
	return KE_OK;
}

int QueryIntrContext(void)
{
	return iop_intr_depth != 0;
}

// --- Dispatch --------------------------------------------------------------

static int call(int irq)
{
	if (!handlers[irq].handler)
		return 0;
	return iop_call_gp((void *)handlers[irq].handler, (u32)handlers[irq].arg, 0, handlers[irq].gp);
}

// One DMA controller: run the handlers of the channels whose flag is set.
static void dma_dispatch_reg(u32 reg, int first_irq, int nchan)
{
	u32 v = REG32(reg);
	u32 flags = (v >> 24) & ((1u << nchan) - 1);
	if (reg == DICR && (v & 0x8000u)) { // bus error
		dma_set_enables(reg, v & ~0x8000u);
		call(DMA_BERR);
	}
	for (int n = 0; n < nchan; n++) {
		if (!(flags & (1u << n)))
			continue;
		u32 en = REG32(reg) & 0x00FFFFFFu;
		REG32(reg) = en | (1u << (24 + n)); // clear this flag only
		if (!call(first_irq + n))
			dma_set_enables(reg, REG32(reg) & ~(1u << (16 + n)));
	}
}

static void dma_dispatch(void)
{
	dma_dispatch_reg(DICR, 0x20, 7);
	dma_dispatch_reg(DICR2, 0x28, 6);
}

void intr_dispatch(void)
{
	for (;;) {
		u32 pending = REG32(I_STAT) & REG32(I_MASK);
		if (!pending)
			break;
		for (int irq = 0; irq < 32; irq++) {
			u32 bit = 1u << irq;
			if (!(pending & bit))
				continue;
			REG32(I_STAT) = ~bit; // acknowledge first (edge-latched)
			if (irq == IOP_IRQ_DMA)
				dma_dispatch();
			else if (!call(irq))
				REG32(I_MASK) &= ~bit;
		}
	}
}

// Unexpected exceptions: print what happened and stop this CPU.
static void fatal(iop_frame_t *f, u32 code)
{
	iop_puts("IOP: exception ");
	iop_puthex(code);
	iop_puts(" at EPC ");
	iop_puthex(f->epc);
	iop_puts(" cause ");
	iop_puthex(f->cause);
	iop_puts(" ra ");
	iop_puthex(f->regs[30]);
	iop_puts(" sp ");
	iop_puthex(f->regs[28]);
	iop_putc('\n');
	for (;;) {
	}
}

iop_frame_t *iop_exception(iop_frame_t *f)
{
	u32 code = (f->cause >> 2) & 31;
	if (code == 0) {
		intr_dispatch();
	} else if (code == 8) { // syscall: a thread asked for a switch
		f->epc += 4;
	} else {
		fatal(f, code);
	}
	if (iop_intr_depth == 1)
		return thread_schedule(f);
	return f;
}

extern u32 iop_exc_stub[], iop_exc_stub_end[];

void iop_vectors_install(void)
{
	// General exception vector, written through kseg1 (uncached).
	volatile u32 *vec = (volatile u32 *)0xA0000080u;
	for (u32 *p = iop_exc_stub; p < iop_exc_stub_end; p++)
		*vec++ = *p;
	// SR: BEV = 0 (vectors in RAM), interrupt line 0 unmasked (IM2),
	// interrupts still off.
	__asm__ volatile("mtc0 %0, $12\n\tnop" : : "r"(0x400u) : "memory");
}

void intr_init(void)
{
	REG32(I_MASK) = 0;
	REG32(I_STAT) = 0;
	dma_set_enables(DICR, 0);
	REG32(DICR) = 0x7F000000u;  // clear stale flags
	dma_set_enables(DICR2, 0);
	REG32(DICR2) = 0x3F000000u;
	iop_vectors_install();
	REG32(I_CTRL) = 1;
}
