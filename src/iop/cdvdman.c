// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - cdvdman (the IOP's CD/DVD library for modules) and the
// small libraries game modules link against next to it: modload (13),
// ioman (device table), secrman (memory card authentication hooks) and
// timrman (hardware timers 0-3).
//
// Sources (behaviour only, no code copied): ps2sdk's exports.tab files and
// headers for cdvdman, modload, ioman, secrman and timrman (function
// numbers, arguments, return values: sceCdRead starts a read and returns 1,
// 0 if the drive is busy; sceCdSync(0) waits, sceCdSync(1) answers 1 while
// busy; the callback gets the finished function's number, 1 for a read;
// sceCdDiskReady answers 2 = ready, 6 = not ready; sceCdlFILE and
// sceCdCLOCK layouts; AllocHardTimer(source, size, prescale) returns a
// timer id, SetupHardTimer / StartHardTimer / SetTimerHandler); ps2tek and
// PCSX2's IopCounters for the IOP timer registers. Our own code, on top
// of src/iop/cdrom.c.

#include <hikari/iop.h>
#include <hikari/iop_cdrom.h>
#include <hikari/iop_hw.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_printf.h>
#include <hikari/iop_cdvdman.h>
#include <hikari/libc.h>

#ifdef HB_TRACE_RPC
int hb_cd_trace = 1; // make TRACE=1: log every disc read
#else
int hb_cd_trace;
#endif

// --- cdvdman ----------------------------------------------------------------------

int sceCdInit(int mode)
{
	(void)mode;
	return 1;
}

int sceCdStandby(void) { return 1; }
int sceCdStop(void) { return 1; }
int sceCdPause(void) { return 1; }
int sceCdBreak(void) { return 1; }
int sceCdSeek(u32 lsn) { (void)lsn; return 1; }
int sceCdMmode(int media) { (void)media; return 1; }

int sceCdRead(u32 lsn, u32 sectors, void *buf, void *mode)
{
	(void)mode; // 2048-byte data sectors only; retries / speed: drive default
	int r = cd_start_read(lsn, sectors, buf, 1); // SCECdFuncRead
	if (hb_cd_trace)
		printf("CDVDMAN: sceCdRead %u sectors at %u to %p -> %d\n", sectors, lsn, buf, r);
	return r;
}

int sceCdSync(int mode)
{
	if (mode == 1 || mode == 17)
		return cd_busy() ? 1 : 0;
	cd_wait();
	return 0;
}

int sceCdGetError(void)
{
	return cd_last_error();
}

int sceCdGetToc(u8 *toc)
{
	memset(toc, 0, 1024);
	return 1;
}

int sceCdSearchFile(cd_lfile_t *fp, const char *name)
{
	cd_file_t f;
	if (cd_find_file(name, &f))
		return 0;
	cd_fill_lfile(fp, &f, name);
	return 1;
}

int sceCdGetDiskType(void)
{
	return cd_disc_type();
}

int sceCdDiskReady(int mode)
{
	if (mode == 0) { // wait
		while (!cd_drive_ready())
			DelayThread(2000);
		return 2;
	}
	return cd_drive_ready() ? 2 : 6;
}

int sceCdTrayReq(int param, u32 *traychk)
{
	(void)param;
	if (traychk)
		*traychk = 0; // the tray has not been opened
	return 1;
}

static u32 from_bcd(u8 v) { return (v >> 4) * 10 + (v & 15); }
static u8 to_bcd(u32 v) { return (u8)((v / 10) << 4 | v % 10); }

// Disc position (minute, second, sector in BCD) <-> sector number.
u32 sceCdPosToInt(cd_loccd_t *p)
{
	return (from_bcd(p->minute) * 60 + from_bcd(p->second)) * 75 + from_bcd(p->sector) - 150;
}

cd_loccd_t *sceCdIntToPos(u32 i, cd_loccd_t *p)
{
	i += 150;
	p->minute = to_bcd(i / (60 * 75));
	p->second = to_bcd(i / 75 % 60);
	p->sector = to_bcd(i % 75);
	p->track = 0;
	return p;
}

// The drive's clock (S-command 8): stat, second, minute, hour, pad, day,
// month, year, BCD.
int sceCdReadClock(cd_clock_t *c)
{
	cd_scmd(0x08, 0, 0, (u8 *)c, 8);
	c->pad = 0;
	c->month &= 0x7F;
	return 1;
}

int sceCdRC(cd_clock_t *c)
{
	return cd_scmd(0x08, 0, 0, (u8 *)c, 8);
}

int sceCdStatus(void)
{
	return cd_drive_status();
}

void *sceCdCallback(void (*func)(int reason))
{
	void *old = (void *)cd_get_callback();
	cd_set_callback(func, iop_get_gp());
	return old;
}

u32 sceCdGetReadPos(void)
{
	return cd_read_pos();
}

// --- modload (13) -----------------------------------------------------------------

void *hb_kelf_path_cb; // kept for a future modload

int SetCheckKelfPathCallback(void *cb)
{
	hb_kelf_path_cb = cb;
	return 0;
}

// --- secrman (4-6): memory card authentication ------------------------------------------
// MCMAN hands secrman its card command functions; authentication itself
// (MagicGate) is not reimplemented: HIKARI has no keys and needs none for
// PCSX2's memory cards. SecrAuthCard answers "authenticated".

void *hb_mc_command_handler, *hb_mc_devid_handler; // kept for a future secrman

void SecrSetMcCommandHandler(void *handler)
{
	hb_mc_command_handler = handler;
}

void SecrSetMcDevIDHandler(void *handler)
{
	hb_mc_devid_handler = handler;
}

int SecrAuthCard(int port, int slot, int cnum)
{
	(void)port;
	(void)slot;
	(void)cnum;
	return 1;
}

// --- timrman: hardware timers 0-4 for modules (5 belongs to the kernel) -------------------
// Timer id: (index + 1) << 28 | register address >> 4 (the encoding modules
// see from the SDK's timrman). Handlers return the next compare value, or
// 0 to stop the timer.

#define NTIMERS 5
#define T_COUNT 0x0
#define T_MODE 0x4
#define T_TARGET 0x8

typedef struct {
	u32 base;
	u8 sources, size, irq;
	u16 max_prescale;
	u8 used, running;
	u32 config, compare;
	unsigned int (*handler)(void *);
	void *arg;
	u32 gp;
} hw_timer_t;

static hw_timer_t timers[NTIMERS] = {
	{ .base = 0xBF801100u, .sources = 0xB, .size = 16, .irq = 4, .max_prescale = 1 },
	{ .base = 0xBF801110u, .sources = 0xD, .size = 16, .irq = 5, .max_prescale = 1 },
	{ .base = 0xBF801120u, .sources = 0x1, .size = 16, .irq = 6, .max_prescale = 8 },
	{ .base = 0xBF801480u, .sources = 0x5, .size = 32, .irq = 14, .max_prescale = 1 },
	{ .base = 0xBF801490u, .sources = 0x1, .size = 32, .irq = 15, .max_prescale = 256 },
};

static hw_timer_t *timer_of(int id)
{
	u32 i = ((u32)id >> 28) - 1;
	return i < NTIMERS ? &timers[i] : 0;
}

static int timer_intr(void *arg)
{
	hw_timer_t *t = arg;
	u32 mode = REG32(t->base + T_MODE); // reading re-arms the interrupt
	if (!t->handler || !(mode & 0x800))
		return 1;
	unsigned int next = (unsigned int)iop_call_gp((void *)t->handler, (u32)t->arg, 0, t->gp);
	if (!next) {
		t->running = 0;
		REG32(t->base + T_MODE) = 0;
		return 0; // disables the interrupt
	}
	REG32(t->base + T_TARGET) = next;
	return 1;
}

int AllocHardTimer(int source, int size, int prescale)
{
	u32 s = intr_save();
	for (int i = NTIMERS - 1; i >= 0; i--) {
		hw_timer_t *t = &timers[i];
		if (t->used || !(t->sources & source) || t->size != size || t->max_prescale < prescale)
			continue;
		t->used = 1;
		t->running = 0;
		t->handler = 0;
		t->config = 0;
		intr_restore(s);
		printf("TIMRMAN: timer %d for source %d, %d bits, prescale %d\n", i, source, size, prescale);
		return (int)((u32)(i + 1) << 28 | (t->base >> 4 & 0x0FFFFFFF));
	}
	intr_restore(s);
	printf("TIMRMAN: no timer for source %d, %d bits, prescale %d (5 is the kernel's)\n", source, size,
	       prescale);
	return KE_NO_TIMER;
}

int SetTimerHandler(int id, u32 compare, unsigned int (*handler)(void *), void *arg)
{
	hw_timer_t *t = timer_of(id);
	if (!t)
		return KE_ILLEGAL_TIMERID;
	u32 s = intr_save();
	t->compare = compare;
	t->handler = handler;
	t->arg = arg;
	t->gp = iop_get_gp();
	intr_restore(s);
	return KE_OK;
}

// mode: gate bits 0-2; source 2 / 4: external clock; prescale 1, 8, 16, 256.
int SetupHardTimer(int id, int source, int mode, int prescale)
{
	hw_timer_t *t = timer_of(id);
	if (!t)
		return KE_ILLEGAL_TIMERID;
	u32 m = (u32)mode & 7;
	if (source == 2 || source == 4)
		m |= 0x100;
	if (prescale == 8)
		m |= t->size == 32 ? 0x2000 : 0x200;
	else if (prescale == 16)
		m |= 0x4000;
	else if (prescale == 256)
		m |= 0x6000;
	t->config = m;
	return KE_OK;
}

int StartHardTimer(int id)
{
	hw_timer_t *t = timer_of(id);
	if (!t)
		return KE_ILLEGAL_TIMERID;
	u32 s = intr_save();
	u32 m = t->config;
	if (t->handler)
		m |= 0x08 | 0x10 | 0x40; // reset on target, interrupt on target, repeat
	REG32(t->base + T_MODE) = 0;
	REG32(t->base + T_COUNT) = 0;
	REG32(t->base + T_TARGET) = t->compare;
	if (t->handler) {
		ReleaseIntrHandler(t->irq);
		RegisterIntrHandler(t->irq, 1, timer_intr, t);
		EnableIntr(t->irq);
	}
	REG32(t->base + T_MODE) = m;
	(void)REG32(t->base + T_MODE);
	t->running = 1;
	intr_restore(s);
	return KE_OK;
}
