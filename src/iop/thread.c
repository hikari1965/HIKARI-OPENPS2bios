// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP thread manager: threads, sleep/wakeup, delays, alarms
// and the system clock (thbase), semaphores (thsemap), event flags
// (thevent).
//
// Sources (behaviour only, no code copied): ps2sdk's threadman headers and
// open reimplementation (structures, states, error codes, wait-flag
// rules such as WEF_CLEAR clearing all bits, alarm callbacks returning the
// next interval); uITRON 3.0 semantics that these libraries follow
// (priority 1 = highest, FIFO within a priority, preempted threads keep
// their place); PCSX2's IopCounters (32-bit timer modes, reading the mode
// register re-arms the interrupt). Our own design and code.
//
// Scheduling: the highest-priority RUN/READY thread runs; between equal
// priorities the one that became ready first. Switches happen only on the
// way out of an exception (src/iop/vectors.S): a thread that blocks raises
// a syscall exception (iop_kswitch), interrupt handlers just change states.
//
// System clock and alarms: IOP timer 5 alone (32 bits, 36.864 MHz bus
// clock, extended to 64 bits in software; its target register points at
// the earliest alarm). Timers 0-4 are free for modules (timrman); real
// game drivers (Silent Hill 2's SOUNDCD) need two 32-bit timers.

#include <hikari/iop.h>
#include <hikari/iop_hw.h>
#include <hikari/iop_kernel.h>
#include <hikari/libc.h>

#define MAX_THREADS 64
#define MAX_SEMAS 128
#define MAX_EVFS 64
#define MAX_ALARMS 64
#define IDLE_PRIORITY 127
#define MIN_STACK 0x130
#define MIN_ALARM_CLOCKS 0x200u // ~14 us

#define T5_COUNT 0xBF8014A0u
#define T5_MODE 0xBF8014A4u
#define T5_TARGET 0xBF8014A8u
#define I_STAT 0xBF801070u

#define SR_NEW_THREAD 0x404u // IM2 (interrupt line 0) + IEp: interrupts on after RFE

typedef struct thread {
	iop_frame_t *ctx;
	u8 used, status, delete_on_exit;
	s16 prio, init_prio;
	u32 attr, option;
	void (*entry)(void *);
	u8 *stack;
	u32 stack_size;
	u32 gp;
	int wait_type, wait_id, wait_result, wakeup_count;
	u32 seq, wait_seq;
	u32 ef_bits;
	int ef_mode;
	u32 *ef_res;
} thread_t;

typedef struct {
	u8 used;
	u32 attr, option;
	int count, max, initial;
} sema_t;

typedef struct {
	u8 used;
	u32 attr, option, bits, init;
} evf_t;

typedef struct {
	u8 used;
	u64 when;
	unsigned int (*cb)(void *);
	void *arg;
	u32 gp; // the caller's gp, for module callbacks
} alarm_t;

static thread_t threads[MAX_THREADS];
static sema_t semas[MAX_SEMAS];
static evf_t evfs[MAX_EVFS];
static alarm_t alarms[MAX_ALARMS];
static thread_t *cur;
static u32 seq_counter;
static int dispatch_disabled;
static u32 time_hi;


// --- Small helpers ----------------------------------------------------------

static int tid(thread_t *t)
{
	return (int)(t - threads) + 1;
}

static thread_t *thread_of(int id)
{
	if (id == TH_SELF)
		return iop_intr_depth ? 0 : cur;
	if (id < 1 || id > MAX_THREADS || !threads[id - 1].used)
		return 0;
	return &threads[id - 1];
}

// 64 / 32 division by shifting (no libgcc in a freestanding kernel).
static u64 udiv64(u64 n, u32 d, u32 *rem)
{
	u64 q = 0, r = 0;
	for (int i = 63; i >= 0; i--) {
		r = (r << 1) | ((n >> i) & 1);
		if (r >= d) {
			r -= d;
			q |= (u64)1 << i;
		}
	}
	if (rem)
		*rem = (u32)r;
	return q;
}

static thread_t *pick(void)
{
	thread_t *best = 0;
	for (int i = 0; i < MAX_THREADS; i++) {
		thread_t *t = &threads[i];
		if (!t->used || !(t->status == THS_RUN || t->status == THS_READY))
			continue;
		if (!best || t->prio < best->prio || (t->prio == best->prio && t->seq < best->seq))
			best = t;
	}
	return best;
}

// Thread context, interrupts disabled: switch now if someone better is ready.
static void maybe_yield(void)
{
	if (!iop_intr_depth && !dispatch_disabled && pick() != cur)
		iop_kswitch();
}

// Called on the way out of the outermost exception.
iop_frame_t *thread_schedule(iop_frame_t *f)
{
	if (!cur)
		return f;
	cur->ctx = f;
	if (dispatch_disabled && cur->status == THS_RUN)
		return f;
	thread_t *t = pick();
	if (t && t != cur) {
		if (cur->status == THS_RUN)
			cur->status = THS_READY;
		t->status = THS_RUN;
		cur = t;
	}
	return cur->ctx;
}

static void set_ready(thread_t *t)
{
	t->status = THS_READY;
	t->seq = ++seq_counter;
}

static unsigned int delay_done(void *arg);
static int alarm_cancel(unsigned int (*cb)(void *), void *arg);

// End a thread's wait with a result.
static void release(thread_t *t, int result)
{
	if (t->wait_type == TSW_DELAY)
		alarm_cancel(delay_done, t);
	t->wait_result = result;
	t->wait_type = 0;
	t->wait_id = 0;
	if (t->status == THS_WAITSUSPEND)
		t->status = THS_SUSPEND;
	else
		set_ready(t);
}

// Block the current thread (interrupts disabled, thread context).
static int block(int type, int id)
{
	cur->status = THS_WAIT;
	cur->wait_type = type;
	cur->wait_id = id;
	cur->wait_result = KE_OK;
	cur->wait_seq = ++seq_counter;
	iop_kswitch();
	return cur->wait_result;
}

static int can_block(void)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	if (dispatch_disabled)
		return KE_CAN_NOT_WAIT;
	return KE_OK;
}

// --- System clock and alarms -------------------------------------------------

// The upper 32 bits count wraps of timer 5, seen by comparing with the
// last value read (the overflow interrupt guarantees a read per wrap, every
// ~116 s), so a pending target interrupt cannot be mistaken for a wrap.
static u32 last_lo;

static u64 now(void) // interrupts disabled
{
	u32 lo = REG32(T5_COUNT);
	if (lo < last_lo)
		time_hi++;
	last_lo = lo;
	return ((u64)time_hi << 32) | lo;
}

// Point timer 5's target at the earliest alarm (it keeps counting: the
// mode register is never written again, as writing it resets the count).
static void alarm_rearm(void)
{
	u64 t = now(), first = ~(u64)0;
	for (int i = 0; i < MAX_ALARMS; i++)
		if (alarms[i].used && alarms[i].when < first)
			first = alarms[i].when;
	u64 delta = first > t ? first - t : 0;
	u32 d = delta > 0xFFFFFF00ull ? 0xFFFFFF00u : (u32)delta; // none: far away
	if (d < MIN_ALARM_CLOCKS)
		d = MIN_ALARM_CLOCKS;
	REG32(T5_TARGET) = (u32)t + d;
}

static int alarm_add(u64 when, unsigned int (*cb)(void *), void *arg)
{
	for (int i = 0; i < MAX_ALARMS; i++) {
		if (alarms[i].used && alarms[i].cb == cb && alarms[i].arg == arg)
			return KE_FOUND_HANDLER;
	}
	for (int i = 0; i < MAX_ALARMS; i++) {
		if (!alarms[i].used) {
			alarms[i].used = 1;
			alarms[i].when = when;
			alarms[i].cb = cb;
			alarms[i].arg = arg;
			alarms[i].gp = iop_get_gp();
			alarm_rearm();
			return KE_OK;
		}
	}
	return KE_NO_MEMORY;
}

static int alarm_cancel(unsigned int (*cb)(void *), void *arg)
{
	for (int i = 0; i < MAX_ALARMS; i++) {
		if (alarms[i].used && alarms[i].cb == cb && alarms[i].arg == arg) {
			alarms[i].used = 0;
			alarm_rearm();
			return KE_OK;
		}
	}
	return KE_NOTFOUND_HANDLER;
}

// Timer 5 reached its target (an alarm is due) or wrapped around.
static int timer5_handler(void *arg)
{
	(void)arg;
	(void)REG32(T5_MODE); // acknowledge, re-arm
	for (;;) {
		u64 t = now();
		int fired = 0;
		for (int i = 0; i < MAX_ALARMS; i++) {
			alarm_t *a = &alarms[i];
			if (!a->used || a->when > t)
				continue;
			fired = 1;
			unsigned int next = (unsigned int)iop_call_gp((void *)a->cb, (u32)a->arg, 0, a->gp);
			if (!a->used) // the callback cancelled it
				continue;
			if (!next) {
				a->used = 0;
			} else {
				if (next < MIN_ALARM_CLOCKS)
					next = MIN_ALARM_CLOCKS;
				a->when += next;
			}
		}
		if (!fired)
			break;
	}
	alarm_rearm();
	return 1;
}

static int set_alarm(iop_sys_clock_t *clock, unsigned int (*cb)(void *), void *arg)
{
	u64 d = ((u64)clock->hi << 32) | clock->lo;
	if (d < MIN_ALARM_CLOCKS)
		d = MIN_ALARM_CLOCKS;
	u32 s = intr_save();
	int r = alarm_add(now() + d, cb, arg);
	intr_restore(s);
	return r;
}

int SetAlarm(iop_sys_clock_t *clock, unsigned int (*cb)(void *), void *arg)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	return set_alarm(clock, cb, arg);
}

int iSetAlarm(iop_sys_clock_t *clock, unsigned int (*cb)(void *), void *arg)
{
	return set_alarm(clock, cb, arg);
}

int CancelAlarm(unsigned int (*cb)(void *), void *arg)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	int r = alarm_cancel(cb, arg);
	intr_restore(s);
	return r;
}

int iCancelAlarm(unsigned int (*cb)(void *), void *arg)
{
	u32 s = intr_save();
	int r = alarm_cancel(cb, arg);
	intr_restore(s);
	return r;
}

int GetSystemTime(iop_sys_clock_t *clock)
{
	u32 s = intr_save();
	u64 t = now();
	intr_restore(s);
	clock->lo = (u32)t;
	clock->hi = (u32)(t >> 32);
	return KE_OK;
}

u32 GetSystemTimeLow(void)
{
	return REG32(T5_COUNT);
}

// 36.864 clocks per microsecond = 4608 / 125.
void USec2SysClock(u32 usec, iop_sys_clock_t *clock)
{
	u64 c = (u64)(usec / 125) * 4608u + ((usec % 125) * 4608u) / 125;
	clock->lo = (u32)c;
	clock->hi = (u32)(c >> 32);
}

void SysClock2USec(iop_sys_clock_t *clock, u32 *sec, u32 *usec)
{
	u64 c = ((u64)clock->hi << 32) | clock->lo;
	u32 rem;
	u64 s = udiv64(c, 36864000u, &rem);
	if (sec)
		*sec = (u32)s;
	if (usec)
		*usec = (u32)udiv64((u64)rem * 125u, 4608u, 0);
}

static unsigned int delay_done(void *arg)
{
	thread_t *t = arg;
	if (t->status & THS_WAIT && t->wait_type == TSW_DELAY) {
		t->wait_type = 0; // the alarm is being removed by returning 0
		t->wait_result = KE_OK;
		if (t->status == THS_WAITSUSPEND)
			t->status = THS_SUSPEND;
		else
			set_ready(t);
	}
	return 0;
}

int DelayThread(int usec)
{
	int r = can_block();
	if (r)
		return r;
	iop_sys_clock_t c;
	USec2SysClock((u32)usec, &c);
	u32 s = intr_save();
	r = set_alarm(&c, delay_done, cur);
	if (r == KE_OK)
		r = block(TSW_DELAY, 0);
	intr_restore(s);
	return r;
}

// --- Threads --------------------------------------------------------------

static void thread_exit_trampoline(void)
{
	ExitThread();
}

int CreateThread(iop_thread_t *p)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	if (!p->thread)
		return KE_ILLEGAL_ENTRY;
	if (p->priority < HIGHEST_PRIORITY || p->priority > LOWEST_PRIORITY)
		return KE_ILLEGAL_PRIORITY;
	if (p->stacksize < MIN_STACK)
		return KE_ILLEGAL_STACK_SIZE;
	u32 size = (p->stacksize + 0xFF) & ~0xFFu;
	u8 *stack = AllocSysMemory(ALLOC_LAST, (int)size, 0);
	if (!stack)
		return KE_NO_MEMORY;
	if (!(p->attr & TH_NO_FILLSTACK))
		memset(stack, 0xFF, size);

	u32 s = intr_save();
	thread_t *t = 0;
	for (int i = 1; i < MAX_THREADS; i++) {
		if (!threads[i].used) {
			t = &threads[i];
			break;
		}
	}
	if (!t) {
		intr_restore(s);
		FreeSysMemory(stack);
		return KE_NO_MEMORY;
	}
	memset(t, 0, sizeof(*t));
	t->used = 1;
	t->status = THS_DORMANT;
	t->prio = t->init_prio = (s16)p->priority;
	t->attr = p->attr;
	t->option = p->option;
	t->entry = p->thread;
	t->stack = stack;
	t->stack_size = size;
	t->gp = iop_get_gp();
	intr_restore(s);
	return tid(t);
}

static void free_thread(thread_t *t)
{
	FreeSysMemory(t->stack);
	t->used = 0;
}

int DeleteThread(int thid)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;
	u32 s = intr_save();
	thread_t *t = thread_of(thid);
	int r = KE_OK;
	if (!t)
		r = KE_UNKNOWN_THID;
	else if (t->status != THS_DORMANT)
		r = KE_NOT_DORMANT;
	else
		free_thread(t);
	intr_restore(s);
	return r;
}

// Build the first frame of a thread at the top of its stack.
static void setup_frame(thread_t *t, u32 a0, const void *argp, u32 args)
{
	u32 top = ((u32)t->stack + t->stack_size) & ~15u;
	u32 a1 = 0;
	if (argp && args) {
		top = (top - args) & ~15u;
		memcpy((void *)top, argp, args);
		a1 = top;
	}
	u32 sp = top - 16; // o32 argument save area
	iop_frame_t *f = (iop_frame_t *)(sp - IOP_FRAME_SIZE);
	memset(f, 0, sizeof(*f));
	f->regs[4 - 1] = a0;
	f->regs[5 - 1] = a1;
	f->regs[28 - 1] = t->gp;
	f->regs[29 - 1] = sp;
	f->regs[31 - 1] = (u32)thread_exit_trampoline;
	f->epc = (u32)t->entry;
	f->sr = SR_NEW_THREAD;
	t->ctx = f;
}

static int start(int thid, u32 a0, const void *argp, u32 args)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;
	u32 s = intr_save();
	thread_t *t = thread_of(thid);
	int r = KE_OK;
	if (!t) {
		r = KE_UNKNOWN_THID;
	} else if (t->status != THS_DORMANT) {
		r = KE_NOT_DORMANT;
	} else {
		t->prio = t->init_prio;
		t->wakeup_count = 0;
		t->wait_type = 0;
		setup_frame(t, a0, argp, args);
		set_ready(t);
		maybe_yield();
	}
	intr_restore(s);
	return r;
}

int StartThread(int thid, void *arg)
{
	return start(thid, (u32)arg, 0, 0);
}

int StartThreadArgs(int thid, int args, void *argp)
{
	return start(thid, (u32)args, argp, (u32)args);
}

static int exit_thread(int del)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	intr_save();
	cur->status = THS_DORMANT;
	if (del)
		free_thread(cur); // nothing allocates before we switch away
	iop_kswitch();
	for (;;) { // never resumed
	}
}

int ExitThread(void)
{
	return exit_thread(0);
}

int ExitDeleteThread(void)
{
	return exit_thread(1);
}

static int terminate(int thid)
{
	thread_t *t = thread_of(thid);
	if (!t)
		return KE_UNKNOWN_THID;
	if (t == cur && !iop_intr_depth)
		return KE_ILLEGAL_THID;
	if (t->status == THS_DORMANT)
		return KE_DORMANT;
	if (t->status & THS_WAIT && t->wait_type == TSW_DELAY)
		alarm_cancel(delay_done, t);
	t->status = THS_DORMANT;
	t->wait_type = 0;
	return KE_OK;
}

int TerminateThread(int thid)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;
	u32 s = intr_save();
	int r = terminate(thid);
	intr_restore(s);
	return r;
}

int iTerminateThread(int thid)
{
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;
	u32 s = intr_save();
	int r = terminate(thid);
	intr_restore(s);
	return r;
}

int DisableDispatchThread(void)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	dispatch_disabled = 1;
	return KE_OK;
}

int EnableDispatchThread(void)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	dispatch_disabled = 0;
	maybe_yield();
	intr_restore(s);
	return KE_OK;
}

static int change_priority(int thid, int priority)
{
	thread_t *t = thread_of(thid);
	if (!t)
		return thid == TH_SELF ? KE_ILLEGAL_CONTEXT : KE_UNKNOWN_THID;
	if (priority == 0)
		priority = t->init_prio;
	if (priority < HIGHEST_PRIORITY || priority > LOWEST_PRIORITY)
		return KE_ILLEGAL_PRIORITY;
	if (t->status == THS_DORMANT)
		return KE_DORMANT;
	t->prio = (s16)priority;
	if (t->status == THS_READY || t->status == THS_RUN)
		t->seq = ++seq_counter; // goes behind its new priority's threads
	maybe_yield();
	return KE_OK;
}

int ChangeThreadPriority(int thid, int priority)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	int r = change_priority(thid, priority);
	intr_restore(s);
	return r;
}

int iChangeThreadPriority(int thid, int priority)
{
	u32 s = intr_save();
	int r = change_priority(thid, priority);
	intr_restore(s);
	return r;
}

static int rotate(int priority)
{
	if (priority == 0)
		priority = cur->prio;
	if (priority < HIGHEST_PRIORITY || priority > IDLE_PRIORITY)
		return KE_ILLEGAL_PRIORITY;
	thread_t *first = 0;
	for (int i = 0; i < MAX_THREADS; i++) {
		thread_t *t = &threads[i];
		if (t->used && t->prio == priority && (t->status == THS_READY || t->status == THS_RUN) &&
		    (!first || t->seq < first->seq))
			first = t;
	}
	if (first)
		first->seq = ++seq_counter;
	maybe_yield();
	return KE_OK;
}

int RotateThreadReadyQueue(int priority)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	int r = rotate(priority);
	intr_restore(s);
	return r;
}

int iRotateThreadReadyQueue(int priority)
{
	u32 s = intr_save();
	int r = rotate(priority);
	intr_restore(s);
	return r;
}

static int release_wait(int thid)
{
	thread_t *t = thread_of(thid);
	if (!t)
		return KE_UNKNOWN_THID;
	if (!(t->status & THS_WAIT))
		return KE_NOT_WAIT;
	release(t, KE_RELEASE_WAIT);
	maybe_yield();
	return KE_OK;
}

int ReleaseWaitThread(int thid)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;
	u32 s = intr_save();
	int r = release_wait(thid);
	intr_restore(s);
	return r;
}

int iReleaseWaitThread(int thid)
{
	u32 s = intr_save();
	int r = release_wait(thid);
	intr_restore(s);
	return r;
}

int GetThreadId(void)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	return tid(cur);
}

static int refer(int thid, iop_thread_info_t *info)
{
	thread_t *t = thread_of(thid);
	if (!t)
		return KE_UNKNOWN_THID;
	memset(info, 0, sizeof(*info));
	info->attr = t->attr;
	info->option = t->option;
	info->status = t->status;
	info->entry = (void *)t->entry;
	info->stack = t->stack;
	info->stackSize = (int)t->stack_size;
	info->gpReg = (void *)t->gp;
	info->initPriority = t->init_prio;
	info->currentPriority = t->prio;
	info->waitType = (t->status & THS_WAIT) ? t->wait_type : 0;
	info->waitId = (t->status & THS_WAIT) ? t->wait_id : 0;
	info->wakeupCount = t->wakeup_count;
	info->regContext = (s32 *)t->ctx;
	return KE_OK;
}

int ReferThreadStatus(int thid, iop_thread_info_t *info)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	int r = refer(thid, info);
	intr_restore(s);
	return r;
}

int iReferThreadStatus(int thid, iop_thread_info_t *info)
{
	u32 s = intr_save();
	int r = refer(thid, info);
	intr_restore(s);
	return r;
}

int SleepThread(void)
{
	int r = can_block();
	if (r)
		return r;
	u32 s = intr_save();
	if (cur->wakeup_count > 0) {
		cur->wakeup_count--;
		r = KE_OK;
	} else {
		r = block(TSW_SLEEP, 0);
	}
	intr_restore(s);
	return r;
}

static int wakeup(int thid)
{
	thread_t *t = thread_of(thid);
	if (!t)
		return KE_UNKNOWN_THID;
	if (t->status == THS_DORMANT)
		return KE_DORMANT;
	if ((t->status & THS_WAIT) && t->wait_type == TSW_SLEEP) {
		release(t, KE_OK);
		maybe_yield();
	} else {
		t->wakeup_count++;
	}
	return KE_OK;
}

int WakeupThread(int thid)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	int r = wakeup(thid);
	intr_restore(s);
	return r;
}

int iWakeupThread(int thid)
{
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;
	u32 s = intr_save();
	int r = wakeup(thid);
	intr_restore(s);
	return r;
}

static int cancel_wakeup(int thid)
{
	thread_t *t = thread_of(thid);
	if (!t)
		return KE_UNKNOWN_THID;
	int n = t->wakeup_count;
	t->wakeup_count = 0;
	return n;
}

int CancelWakeupThread(int thid)
{
	u32 s = intr_save();
	int r = cancel_wakeup(thid);
	intr_restore(s);
	return r;
}

int iCancelWakeupThread(int thid)
{
	return CancelWakeupThread(thid);
}

static int suspend(int thid)
{
	thread_t *t = thread_of(thid);
	if (!t)
		return KE_UNKNOWN_THID;
	if (t == cur && !iop_intr_depth)
		return KE_ILLEGAL_THID;
	if (t->status == THS_DORMANT)
		return KE_DORMANT;
	if (t->status == THS_READY || t->status == THS_RUN)
		t->status = THS_SUSPEND;
	else if (t->status == THS_WAIT)
		t->status = THS_WAITSUSPEND;
	return KE_OK;
}

static int resume(int thid)
{
	thread_t *t = thread_of(thid);
	if (!t)
		return KE_UNKNOWN_THID;
	if (t->status == THS_SUSPEND)
		set_ready(t);
	else if (t->status == THS_WAITSUSPEND)
		t->status = THS_WAIT;
	else
		return KE_NOT_SUSPEND;
	maybe_yield();
	return KE_OK;
}

int SuspendThread(int thid)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	int r = suspend(thid);
	intr_restore(s);
	return r;
}

int iSuspendThread(int thid)
{
	u32 s = intr_save();
	int r = suspend(thid);
	intr_restore(s);
	return r;
}

int ResumeThread(int thid)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	int r = resume(thid);
	intr_restore(s);
	return r;
}

int iResumeThread(int thid)
{
	u32 s = intr_save();
	int r = resume(thid);
	intr_restore(s);
	return r;
}

// The system status event flag (EA_MULTI): bit 0x100 = the EE's SIF
// command layer is up, 0x200 = first VBlank seen, 0x800 = the EE asked for
// RPC (bit meanings from ps2sdk's sifcmd/vblank; set in sifcmd.c, vblank.c).
static int sys_status_ef;

int GetSystemStatusFlag(void)
{
	return sys_status_ef;
}

// --- Semaphores ------------------------------------------------------------

static sema_t *sema_of(int id)
{
	if (id < 1 || id > MAX_SEMAS || !semas[id - 1].used)
		return 0;
	return &semas[id - 1];
}

// The thread waiting longest (FIFO) or with the best priority (SA_THPRI).
static thread_t *first_waiter(int type, int id, int by_priority)
{
	thread_t *best = 0;
	for (int i = 0; i < MAX_THREADS; i++) {
		thread_t *t = &threads[i];
		if (!t->used || !(t->status & THS_WAIT) || t->wait_type != type || t->wait_id != id)
			continue;
		if (!best || (by_priority && t->prio < best->prio) ||
		    ((!by_priority || t->prio == best->prio) && t->wait_seq < best->wait_seq))
			best = t;
	}
	return best;
}

static int count_waiters(int type, int id)
{
	int n = 0;
	for (int i = 0; i < MAX_THREADS; i++)
		if (threads[i].used && (threads[i].status & THS_WAIT) && threads[i].wait_type == type &&
		    threads[i].wait_id == id)
			n++;
	return n;
}

static void release_all(int type, int id, int result)
{
	thread_t *t;
	while ((t = first_waiter(type, id, 0)))
		release(t, result);
}

int CreateSema(iop_sema_t *p)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	if (p->attr & ~(SA_THPRI | 0x100u))
		return KE_ILLEGAL_ATTR;
	u32 s = intr_save();
	for (int i = 0; i < MAX_SEMAS; i++) {
		if (!semas[i].used) {
			semas[i].used = 1;
			semas[i].attr = p->attr;
			semas[i].option = p->option;
			semas[i].count = semas[i].initial = p->initial;
			semas[i].max = p->max;
			intr_restore(s);
			return i + 1;
		}
	}
	intr_restore(s);
	return KE_NO_MEMORY;
}

int DeleteSema(int semid)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	sema_t *m = sema_of(semid);
	if (!m) {
		intr_restore(s);
		return KE_UNKNOWN_SEMID;
	}
	release_all(TSW_SEMA, semid, KE_WAIT_DELETE);
	m->used = 0;
	maybe_yield();
	intr_restore(s);
	return KE_OK;
}

static int signal_sema(int semid)
{
	sema_t *m = sema_of(semid);
	if (!m)
		return KE_UNKNOWN_SEMID;
	thread_t *t = first_waiter(TSW_SEMA, semid, m->attr & SA_THPRI);
	if (t) {
		release(t, KE_OK);
		maybe_yield();
		return KE_OK;
	}
	if (m->count >= m->max)
		return KE_SEMA_OVF;
	m->count++;
	return KE_OK;
}

int SignalSema(int semid)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	int r = signal_sema(semid);
	intr_restore(s);
	return r;
}

int iSignalSema(int semid)
{
	u32 s = intr_save();
	int r = signal_sema(semid);
	intr_restore(s);
	return r;
}

int WaitSema(int semid)
{
	int r = can_block();
	if (r)
		return r;
	u32 s = intr_save();
	sema_t *m = sema_of(semid);
	if (!m) {
		r = KE_UNKNOWN_SEMID;
	} else if (m->count > 0) {
		m->count--;
		r = KE_OK;
	} else {
		r = block(TSW_SEMA, semid);
	}
	intr_restore(s);
	return r;
}

int PollSema(int semid)
{
	u32 s = intr_save();
	sema_t *m = sema_of(semid);
	int r = KE_OK;
	if (!m)
		r = KE_UNKNOWN_SEMID;
	else if (m->count > 0)
		m->count--;
	else
		r = KE_SEMA_ZERO;
	intr_restore(s);
	return r;
}

int ReferSemaStatus(int semid, iop_sema_info_t *info)
{
	u32 s = intr_save();
	sema_t *m = sema_of(semid);
	if (!m) {
		intr_restore(s);
		return KE_UNKNOWN_SEMID;
	}
	info->attr = m->attr;
	info->option = m->option;
	info->initial = m->initial;
	info->max = m->max;
	info->current = m->count;
	info->numWaitThreads = count_waiters(TSW_SEMA, semid);
	info->reserved[0] = info->reserved[1] = 0;
	intr_restore(s);
	return KE_OK;
}

int iReferSemaStatus(int semid, iop_sema_info_t *info)
{
	return ReferSemaStatus(semid, info);
}

// --- Event flags -------------------------------------------------------------

static evf_t *evf_of(int id)
{
	if (id < 1 || id > MAX_EVFS || !evfs[id - 1].used)
		return 0;
	return &evfs[id - 1];
}

static int evf_match(u32 have, u32 want, int mode)
{
	return (mode & WEF_OR) ? (have & want) != 0 : (have & want) == want;
}

int CreateEventFlag(iop_event_t *p)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	if (p->attr & ~(u32)EA_MULTI)
		return KE_ILLEGAL_ATTR;
	u32 s = intr_save();
	for (int i = 0; i < MAX_EVFS; i++) {
		if (!evfs[i].used) {
			evfs[i].used = 1;
			evfs[i].attr = p->attr;
			evfs[i].option = p->option;
			evfs[i].bits = evfs[i].init = p->bits;
			intr_restore(s);
			return i + 1;
		}
	}
	intr_restore(s);
	return KE_NO_MEMORY;
}

int DeleteEventFlag(int ef)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	evf_t *e = evf_of(ef);
	if (!e) {
		intr_restore(s);
		return KE_UNKNOWN_EVFID;
	}
	release_all(TSW_EVENTFLAG, ef, KE_WAIT_DELETE);
	e->used = 0;
	maybe_yield();
	intr_restore(s);
	return KE_OK;
}

static int set_evf(int ef, u32 bits)
{
	evf_t *e = evf_of(ef);
	if (!e)
		return KE_UNKNOWN_EVFID;
	e->bits |= bits;
	// Wake waiters in the order they started waiting.
	u32 after = 0;
	for (;;) {
		thread_t *next = 0;
		for (int i = 0; i < MAX_THREADS; i++) {
			thread_t *t = &threads[i];
			if (t->used && (t->status & THS_WAIT) && t->wait_type == TSW_EVENTFLAG && t->wait_id == ef &&
			    t->wait_seq > after && (!next || t->wait_seq < next->wait_seq))
				next = t;
		}
		if (!next)
			break;
		after = next->wait_seq;
		if (!evf_match(e->bits, next->ef_bits, next->ef_mode))
			continue;
		if (next->ef_res)
			*next->ef_res = e->bits;
		if (next->ef_mode & WEF_CLEAR)
			e->bits = 0;
		release(next, KE_OK);
	}
	maybe_yield();
	return KE_OK;
}

int SetEventFlag(int ef, u32 bits)
{
	if (iop_intr_depth)
		return KE_ILLEGAL_CONTEXT;
	u32 s = intr_save();
	int r = set_evf(ef, bits);
	intr_restore(s);
	return r;
}

int iSetEventFlag(int ef, u32 bits)
{
	u32 s = intr_save();
	int r = set_evf(ef, bits);
	intr_restore(s);
	return r;
}

// Clear the bits that are 0 in 'bits' (uITRON clr_flg: AND with the pattern).
int ClearEventFlag(int ef, u32 bits)
{
	u32 s = intr_save();
	evf_t *e = evf_of(ef);
	if (!e) {
		intr_restore(s);
		return KE_UNKNOWN_EVFID;
	}
	e->bits &= bits;
	intr_restore(s);
	return KE_OK;
}

int iClearEventFlag(int ef, u32 bits)
{
	return ClearEventFlag(ef, bits);
}

static int check_evf_args(evf_t *e, u32 bits, int mode)
{
	if (!e)
		return KE_UNKNOWN_EVFID;
	if (mode & ~(WEF_OR | WEF_CLEAR))
		return KE_ILLEGAL_MODE;
	if (!bits)
		return KE_EVF_ILPAT;
	return KE_OK;
}

int WaitEventFlag(int ef, u32 bits, int mode, u32 *resbits)
{
	int r = can_block();
	if (r)
		return r;
	u32 s = intr_save();
	evf_t *e = evf_of(ef);
	r = check_evf_args(e, bits, mode);
	if (r == KE_OK && !(e->attr & EA_MULTI) && count_waiters(TSW_EVENTFLAG, ef))
		r = KE_EVF_MULTI;
	if (r == KE_OK) {
		if (evf_match(e->bits, bits, mode)) {
			if (resbits)
				*resbits = e->bits;
			if (mode & WEF_CLEAR)
				e->bits = 0;
		} else {
			cur->ef_bits = bits;
			cur->ef_mode = mode;
			cur->ef_res = resbits;
			r = block(TSW_EVENTFLAG, ef);
		}
	}
	intr_restore(s);
	return r;
}

int PollEventFlag(int ef, u32 bits, int mode, u32 *resbits)
{
	u32 s = intr_save();
	evf_t *e = evf_of(ef);
	int r = check_evf_args(e, bits, mode);
	if (r == KE_OK && !(e->attr & EA_MULTI) && count_waiters(TSW_EVENTFLAG, ef))
		r = KE_EVF_MULTI;
	if (r == KE_OK) {
		if (evf_match(e->bits, bits, mode)) {
			if (resbits)
				*resbits = e->bits;
			if (mode & WEF_CLEAR)
				e->bits = 0;
		} else {
			r = KE_EVF_COND;
		}
	}
	intr_restore(s);
	return r;
}

int ReferEventFlagStatus(int ef, iop_event_info_t *info)
{
	u32 s = intr_save();
	evf_t *e = evf_of(ef);
	if (!e) {
		intr_restore(s);
		return KE_UNKNOWN_EVFID;
	}
	info->attr = e->attr;
	info->option = e->option;
	info->initBits = e->init;
	info->currBits = e->bits;
	info->numThreads = count_waiters(TSW_EVENTFLAG, ef);
	info->reserved1 = info->reserved2 = 0;
	intr_restore(s);
	return KE_OK;
}

int iReferEventFlagStatus(int ef, iop_event_info_t *info)
{
	return ReferEventFlagStatus(ef, info);
}

// --- Start-up --------------------------------------------------------------

void thread_init(void)
{
	// The boot code becomes the idle thread (id 1, below every real priority).
	thread_t *idle = &threads[0];
	idle->used = 1;
	idle->status = THS_RUN;
	idle->prio = idle->init_prio = IDLE_PRIORITY;
	cur = idle;

	// System clock and alarms on timer 5 (timers 0-4 are for timrman).
	REG32(T5_TARGET) = 0xFFFFFF00u;
	REG32(T5_MODE) = 0x70; // IRQ on target and on overflow, repeat, bus clock (resets the count)
	(void)REG32(T5_MODE);
	last_lo = 0;
	RegisterIntrHandler(IOP_IRQ_RTC5, 1, timer5_handler, 0);
	EnableIntr(IOP_IRQ_RTC5);

	iop_event_t ep = { EA_MULTI, 0, 0 };
	sys_status_ef = CreateEventFlag(&ep);
}

void thread_start_scheduler(void)
{
	u32 s = intr_save();
	(void)s;
	maybe_yield(); // run the threads created so far
	intr_restore(1);
	for (;;) { // idle
	}
}
