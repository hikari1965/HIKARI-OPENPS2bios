// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP kernel self-test, run in its own thread at every boot.
// Prints "IOPTEST: PASS" or "IOPTEST: FAIL (n)" on the IOP console.
// Covers memory, thread order and preemption, sleep/wakeup, semaphores,
// event flags, delays against the system clock, alarms and the VBlank
// interrupt.

#include <hikari/iop.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_loadcore.h>
#include <hikari/iop_printf.h>
#include <hikari/libc.h>

#define TEST_PRIO 40

static int failures;
static char order[16];
static int order_len;
static int sema;
static int evf;
static volatile int counter;

static void mark(char c)
{
	if (order_len < (int)sizeof(order) - 1)
		order[order_len++] = c;
}

static void check(int ok, const char *what)
{
	iop_puts(ok ? "  ok   " : "  FAIL ");
	iop_puts(what);
	iop_putc('\n');
	if (!ok)
		failures++;
}

static int same(const char *a, const char *b)
{
	while (*a && *a == *b) {
		a++;
		b++;
	}
	return *a == *b;
}

static int spawn(void (*fn)(void *), int prio, void *arg)
{
	iop_thread_t t = { 0x02000000, 0, fn, 0x800, (u32)prio };
	int id = CreateThread(&t);
	if (id > 0)
		StartThread(id, arg);
	return id;
}

// Higher priority: runs at once, waits on the semaphore, runs again as soon
// as it is signalled.
static void high_thread(void *arg)
{
	(void)arg;
	mark('A');
	WaitSema(sema);
	mark('B');
}

// Lower priority: runs only once the test thread waits.
static void low_thread(void *arg)
{
	(void)arg;
	mark('L');
	SignalSema(sema);
}

static void sleeper(void *arg)
{
	(void)arg;
	SleepThread();
	mark('1');
	SleepThread();
	mark('2');
}

static void evf_waiter(void *arg)
{
	u32 *res = arg;
	WaitEventFlag(evf, 0x3, WEF_AND | WEF_CLEAR, res);
	mark('E');
}

static unsigned int alarm_cb(void *arg)
{
	(void)arg;
	counter++;
	if (counter < 3)
		return 36864 * 2; // again in 2 ms
	iSignalSema(sema);
	return 0;
}

static int vblank_handler(void *arg)
{
	(void)arg;
	counter++;
	if (counter == 3)
		iSignalSema(sema);
	return 1;
}

static void run(void *arg)
{
	(void)arg;
	iop_puts("IOP self-test:\n");

	// Memory
	u32 before = QueryTotalFreeMemSize();
	void *lo = AllocSysMemory(ALLOC_FIRST, 1000, 0);
	void *hi = AllocSysMemory(ALLOC_LAST, 1000, 0);
	check(lo && hi && (u32)lo < (u32)hi && QueryBlockSize(lo) == 1024 &&
	          QueryTotalFreeMemSize() == before - 2048,
	      "AllocSysMemory first/last, 256-byte units");
	FreeSysMemory(lo);
	FreeSysMemory(hi);
	check(QueryTotalFreeMemSize() == before, "FreeSysMemory");

	// Threads, preemption, semaphores
	iop_sema_t sp = { 0, 0, 0, 1 };
	sema = CreateSema(&sp);
	order_len = 0;
	spawn(high_thread, TEST_PRIO - 1, 0); // runs now: A, then waits
	mark('T');
	spawn(low_thread, TEST_PRIO + 1, 0); // does not run yet
	mark('U');
	SignalSema(sema); // wakes A at once: B
	mark('V');
	WaitSema(sema); // nothing left: low runs, L signals, we continue
	mark('W');
	order[order_len] = 0;
	check(same(order, "ATUBVLW"), "thread order ATUBVLW (preemption, WaitSema, SignalSema, exit)");
	check(PollSema(sema) == KE_SEMA_ZERO, "PollSema on an empty semaphore");
	iop_sema_info_t si;
	check(ReferSemaStatus(sema, &si) == KE_OK && si.max == 1 && si.current == 0, "ReferSemaStatus");

	// Sleep / wakeup with a pending wakeup count
	order_len = 0;
	iop_thread_t tp = { 0x02000000, 0, sleeper, 0x800, TEST_PRIO - 1 };
	int sl = CreateThread(&tp);
	WakeupThread(sl); // dormant: refused
	StartThread(sl, 0);
	order[order_len] = 0;
	check(order_len == 0, "sleeper sleeps");
	WakeupThread(sl); // sleeper runs at once: 1, sleeps again
	WakeupThread(sl); // 2, exits
	mark('w');
	order[order_len] = 0;
	check(same(order, "12w"), "WakeupThread wakes a sleeping thread at once");
	check(WakeupThread(sl) == KE_DORMANT, "WakeupThread on a dormant thread");
	iop_thread_info_t ti;
	check(ReferThreadStatus(sl, &ti) == KE_OK && ti.status == THS_DORMANT, "finished thread is dormant");
	check(DeleteThread(sl) == KE_OK, "DeleteThread");

	// Event flags
	order_len = 0;
	iop_event_t ep = { 0, 0, 0 };
	evf = CreateEventFlag(&ep);
	u32 res = 0;
	spawn(evf_waiter, TEST_PRIO - 1, &res);
	SetEventFlag(evf, 0x1); // AND 0x3 not met
	mark('x');
	SetEventFlag(evf, 0x2); // met: waiter runs, clears
	mark('y');
	order[order_len] = 0;
	iop_event_info_t ei;
	ReferEventFlagStatus(evf, &ei);
	check(same(order, "xEy") && res == 0x3 && ei.currBits == 0, "WaitEventFlag AND + CLEAR");
	check(PollEventFlag(evf, 1, WEF_OR, 0) == KE_EVF_COND, "PollEventFlag condition not met");

	// Clock and delays
	iop_sys_clock_t c;
	USec2SysClock(1000000, &c);
	u32 sec = 0, usec = 0;
	c.lo += 36864 * 5; // + 5 ms
	SysClock2USec(&c, &sec, &usec);
	check(c.hi == 0 && sec == 1 && usec == 5000, "USec2SysClock / SysClock2USec");

	iop_sys_clock_t t0, t1;
	GetSystemTime(&t0);
	DelayThread(10000);
	GetSystemTime(&t1);
	u32 elapsed = t1.lo - t0.lo;
	check(elapsed >= 368640 && elapsed < 368640 * 3, "DelayThread(10 ms) against the system clock");

	// Alarms: three calls, 2 ms apart
	counter = 0;
	iop_sys_clock_t ac = { 36864 * 2, 0 };
	check(SetAlarm(&ac, alarm_cb, 0) == KE_OK, "SetAlarm");
	WaitSema(sema);
	check(counter == 3, "alarm repeated by its return value");
	check(CancelAlarm(alarm_cb, 0) == KE_NOTFOUND_HANDLER, "finished alarm is gone");

	// VBlank interrupt
	counter = 0;
	check(RegisterIntrHandler(IOP_IRQ_VBLANK, 1, vblank_handler, 0) == KE_OK, "RegisterIntrHandler(VBlank)");
	EnableIntr(IOP_IRQ_VBLANK);
	WaitSema(sema);
	int r;
	DisableIntr(IOP_IRQ_VBLANK, &r);
	ReleaseIntrHandler(IOP_IRQ_VBLANK);
	check(counter >= 3, "3 VBlank interrupts woke the test via iSignalSema");

	DeleteEventFlag(evf);
	DeleteSema(sema);

	// Module loader: our own test module rom0:TESTIRX (tests/iop/testirx)
	char out[48];
	sprintf(out, "%d|%5s|%-3x|%03d|%c", -42, "ab", 0xA, 7, 'z');
	check(!strcmp(out, "-42|   ab|a  |007|z"), "sprintf formats");
	// The EE user test loads the same module through LOADFILE at about the
	// same time; whichever load comes first stays resident, the other one
	// finds the library registered and unloads itself.
	u32 free_before = QueryTotalFreeMemSize();
	int mr = -1;
	int mid = hb_load_start_module("rom0:TESTIRX", "bias=0", 7, &mr);
	int ours = mr == MODULE_RESIDENT_END;
	check(mid > 0 && (ours || mr == MODULE_NO_RESIDENT_END), "TESTIRX loaded, linked and started");
	int (*add)(int, int) = hb_library_function("hikatest", 4);
	int (*ticks)(void) = hb_library_function("hikatest", 5);
	check(add && add(2, 3) == (ours ? 5 : 1005), "module library hikatest: function 4 = add (data + arguments)");
	DelayThread(20000);
	check(ticks && ticks() == 5, "module thread: 5 delays counted");
	check(ours ? QueryTotalFreeMemSize() < free_before : QueryTotalFreeMemSize() == free_before,
	      "module memory: kept when resident, freed when not");
	int mr2 = -1;
	hb_load_start_module("rom0:TESTIRX", 0, 0, &mr2);
	check(mr2 == MODULE_NO_RESIDENT_END, "second load: library exists, module unloads itself");

#ifdef HB_PROBE_IRX
	// make PROBE_IRX="a b ...": try modules from elsewhere (local experiments)
	for (int i = 1; i <= HB_PROBE_IRX; i++) {
		char path[16];
		sprintf(path, "rom0:PROBE%d", i);
		int pr = -1;
		int pid = hb_load_start_module(path, 0, 0, &pr);
		printf("PROBE: %s -> id %d, start result %d\n", path, pid, pr);
	}
#endif
	if (failures) {
		iop_puts("IOPTEST: FAIL (");
		iop_puthex((u32)failures);
		iop_puts(")\n");
	} else {
		iop_puts("IOPTEST: PASS\n");
	}
}

void iop_selftest(void)
{
	spawn(run, TEST_PRIO, 0);
}
