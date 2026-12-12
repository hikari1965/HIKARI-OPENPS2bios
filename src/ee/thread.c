// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - EE threads, semaphores and the scheduler.
//
// Behaviour follows the publicly documented EE kernel model (ps2sdk headers
// and documentation, Play!'s behaviour as a reference, not its code):
// - priorities 0-127, lower number runs first; no time slicing. A thread
//   runs until it waits, exits, or a higher-priority thread becomes ready.
// - equal priorities run in FIFO order; RotateThreadReadyQueue moves the
//   running thread to the back of its priority.
// - thread 1 is the main thread (the boot thread, later the game's).
// - the idle thread (id 0, internal) runs when everything else waits.
//
// A thread's saved context is a full exception frame. Switching copies the
// live frame out and the next thread's frame in; vectors.S restores it.

#include <hikari/ee_exception.h>
#include <hikari/libc.h>
#include <hikari/sio.h>

#define MAX_THREADS 256
#define MAX_SEMAS 256
#define IDLE_PRIORITY 128 // below every real priority
#define MAIN_THREAD 1
#define RAM_TOP 0x02000000u

enum {
	THS_RUN = 0x01,
	THS_READY = 0x02,
	THS_WAIT = 0x04,
	THS_SUSPEND = 0x08,
	THS_WAITSUSPEND = 0x0C,
	THS_DORMANT = 0x10,
};

enum { WAIT_NONE = 0, WAIT_SLEEP = 1, WAIT_SEMA = 2 };

typedef struct {
	ee_frame_t ctx; // first, so it keeps the array's 64-byte alignment
	u8 used;
	u8 status;
	u8 wait_type;
	s32 wait_id;
	u32 func, stack, stack_size, gp, attr, option;
	s32 init_prio, prio;
	s32 wakeup_count;
	u32 seq; // FIFO order: ready queue position, or wait queue position
} thread_t;

typedef struct {
	u8 used;
	s32 count, max_count, init_count, waiting;
	u32 attr, option;
} sema_t;

// The game-visible parameter blocks (ps2sdk ee_thread_t / ee_sema_t layout).
typedef struct {
	s32 status;
	u32 func, stack;
	s32 stack_size;
	u32 gp_reg;
	s32 initial_priority, current_priority;
	u32 attr, option, wait_type, wait_id, wakeup_count;
} thread_param_t;

typedef struct {
	s32 count, max_count, init_count, wait_threads;
	u32 attr, option;
} sema_param_t;

static thread_t threads[MAX_THREADS] ALIGNED(64);
static sema_t semas[MAX_SEMAS];
static s32 current = MAIN_THREAD;
static u32 seq_counter;
static int need_resched;
static u32 heap_end;

static u8 idle_stack[1024] ALIGNED(16);

// Arguments for the program started by ExecPS2, handed over by SetupThread
// in the layout ps2sdk's crt0 expects: argc, argv[16], then string payload.
#define EXEC_MAX_ARGS 16
#define EXEC_PAYLOAD 256
typedef struct {
	s32 argc;
	u32 argv[EXEC_MAX_ARGS];
	char payload[EXEC_PAYLOAD];
} exec_args_t;
static exec_args_t exec_args;

s32 threads_current(void)
{
	return current;
}

static u32 next_seq(void)
{
	return ++seq_counter;
}

static thread_t *thread_get(s32 id)
{
	if (id == 0)
		id = current; // TH_SELF
	if (id <= 0 || id >= MAX_THREADS || !threads[id].used)
		return NULL;
	return &threads[id];
}

static void make_ready(thread_t *t)
{
	t->status = THS_READY;
	t->wait_type = WAIT_NONE;
	t->seq = next_seq();
	need_resched = 1;
}

static void init_context(thread_t *t, u32 entry, u32 sp, u32 gp, u32 arg)
{
	memset(&t->ctx, 0, sizeof(t->ctx));
	t->ctx.epc = entry;
	t->ctx.status = STATUS_THREAD;
	t->ctx.gpr[4].w[0] = arg;                       // a0
	t->ctx.gpr[28].w[0] = gp;                       // gp
	t->ctx.gpr[29].w[0] = sp;                       // sp
	t->ctx.gpr[31].w[0] = (u32)ee_thread_exit_stub; // ra: returning exits
}

void threads_init(void)
{
	thread_t *idle = &threads[0];
	idle->used = 1;
	idle->status = THS_READY;
	idle->prio = idle->init_prio = IDLE_PRIORITY;
	init_context(idle, (u32)ee_idle_loop, (u32)idle_stack + sizeof(idle_stack) - 16, 0, 0);

	thread_t *main = &threads[MAIN_THREAD];
	main->used = 1;
	main->status = THS_RUN;
	main->prio = main->init_prio = 0;
	current = MAIN_THREAD;

	// The boot thread now runs with interrupts enabled at the CPU; sources
	// stay masked in the INTC/DMAC until something enables them.
	ee_set_status(STATUS_THREAD);
}

// Pick the thread that should run: lowest priority number, then FIFO.
static s32 pick_next(void)
{
	s32 best = -1;
	for (s32 i = 0; i < MAX_THREADS; i++) {
		thread_t *t = &threads[i];
		if (!t->used || (t->status != THS_READY && t->status != THS_RUN))
			continue;
		if (best < 0 || t->prio < threads[best].prio ||
		    (t->prio == threads[best].prio && t->seq < threads[best].seq))
			best = i;
	}
	return best;
}

void sched_run(ee_frame_t *f)
{
	if (!need_resched)
		return;
	need_resched = 0;

	thread_t *cur = &threads[current];
	s32 next = pick_next();
	if (next < 0)
		return;
	if (next == current) {
		cur->status = THS_RUN; // e.g. rotated, but still the best choice
		return;
	}
	if (cur->status == THS_RUN && cur->prio <= threads[next].prio)
		return; // nothing better is ready

	memcpy(&cur->ctx, f, sizeof(*f));
	if (cur->status == THS_RUN) {
		// Preempted by a higher priority: stays at the front of its queue.
		cur->status = THS_READY;
		cur->seq = 0;
	}
	current = next;
	threads[next].status = THS_RUN;
	memcpy(f, &threads[next].ctx, sizeof(*f));
}

// Block the running thread; the scheduler switches away on exit.
static void block_current(u8 wait_type, s32 wait_id)
{
	thread_t *t = &threads[current];
	t->status = THS_WAIT;
	t->wait_type = wait_type;
	t->wait_id = wait_id;
	t->seq = next_seq();
	need_resched = 1;
}

static void release_wait(thread_t *t)
{
	if (t->wait_type == WAIT_SEMA && t->wait_id > 0 && t->wait_id < MAX_SEMAS)
		semas[t->wait_id].waiting--;
	if (t->status == THS_WAITSUSPEND) {
		t->status = THS_SUSPEND;
		t->wait_type = WAIT_NONE;
	} else {
		make_ready(t);
	}
}

// --- Thread syscalls ------------------------------------------------------

static s32 create_thread(const thread_param_t *p)
{
	if (p == NULL || p->initial_priority < 0 || p->initial_priority >= 128)
		return -1;
	for (s32 id = 2; id < MAX_THREADS; id++) {
		thread_t *t = &threads[id];
		if (t->used)
			continue;
		memset(t, 0, sizeof(*t));
		t->used = 1;
		t->status = THS_DORMANT;
		t->func = p->func;
		t->stack = p->stack;
		t->stack_size = (u32)p->stack_size;
		t->gp = p->gp_reg;
		t->init_prio = t->prio = p->initial_priority;
		t->attr = p->attr;
		t->option = p->option;
		return id;
	}
	return -1;
}

static s32 start_thread(s32 id, u32 arg)
{
	thread_t *t = thread_get(id);
	if (t == NULL || t->status != THS_DORMANT)
		return -1;
	t->prio = t->init_prio;
	t->wakeup_count = 0;
	init_context(t, t->func, t->stack + t->stack_size - 16, t->gp, arg);
	make_ready(t);
	return id;
}

static s32 terminate(thread_t *t)
{
	if (t->status & THS_WAIT)
		release_wait(t);
	t->status = THS_DORMANT;
	t->wait_type = WAIT_NONE;
	return 0;
}

static s32 refer_thread_status(s32 id, thread_param_t *info)
{
	thread_t *t = thread_get(id);
	if (t == NULL)
		return -1;
	if (info) {
		info->status = t->status;
		info->func = t->func;
		info->stack = t->stack;
		info->stack_size = (s32)t->stack_size;
		info->gp_reg = t->gp;
		info->initial_priority = t->init_prio;
		info->current_priority = t->prio;
		info->attr = t->attr;
		info->option = t->option;
		info->wait_type = t->wait_type;
		info->wait_id = (u32)t->wait_id;
		info->wakeup_count = (u32)t->wakeup_count;
	}
	return t->status;
}

// --- Semaphores -----------------------------------------------------------

static sema_t *sema_get(s32 id)
{
	if (id <= 0 || id >= MAX_SEMAS || !semas[id].used)
		return NULL;
	return &semas[id];
}

static thread_t *first_waiter(s32 sema_id)
{
	thread_t *best = NULL;
	for (s32 i = 1; i < MAX_THREADS; i++) {
		thread_t *t = &threads[i];
		if (t->used && (t->status & THS_WAIT) && t->wait_type == WAIT_SEMA &&
		    t->wait_id == sema_id && (best == NULL || t->seq < best->seq))
			best = t;
	}
	return best;
}

static s32 create_sema(const sema_param_t *p)
{
	if (p == NULL || p->init_count < 0)
		return -1;
	for (s32 id = 1; id < MAX_SEMAS; id++) {
		sema_t *s = &semas[id];
		if (s->used)
			continue;
		s->used = 1;
		s->count = p->init_count;
		s->init_count = p->init_count;
		s->max_count = p->max_count;
		s->waiting = 0;
		s->attr = p->attr;
		s->option = p->option;
		return id;
	}
	return -1;
}

static s32 signal_sema(s32 id)
{
	sema_t *s = sema_get(id);
	if (s == NULL)
		return -1;
	thread_t *t = first_waiter(id);
	if (t != NULL)
		release_wait(t); // its WaitSema returns the id (already in its v0)
	else
		s->count++;
	return id;
}

static s32 wait_sema(s32 id, ee_frame_t *f)
{
	sema_t *s = sema_get(id);
	if (s == NULL)
		return -1;
	if (s->count > 0) {
		s->count--;
		return id;
	}
	if (ee_exc_state.depth > 1)
		return -1; // cannot block inside an interrupt handler
	s->waiting++;
	f->gpr[2].w[0] = (u32)id; // the value WaitSema returns once woken
	block_current(WAIT_SEMA, id);
	return id;
}

static s32 delete_sema(s32 id)
{
	sema_t *s = sema_get(id);
	if (s == NULL)
		return -1;
	thread_t *t;
	while ((t = first_waiter(id)) != NULL) {
		t->ctx.gpr[2].w[0] = (u32)-1; // their WaitSema fails
		release_wait(t);
	}
	s->used = 0;
	return id;
}

static s32 refer_sema_status(s32 id, sema_param_t *info)
{
	sema_t *s = sema_get(id);
	if (s == NULL)
		return -1;
	if (info) {
		info->count = s->count;
		info->max_count = s->max_count;
		info->init_count = s->init_count;
		info->wait_threads = s->waiting;
		info->attr = s->attr;
		info->option = s->option;
	}
	return id;
}

// --- Dispatch from syscall.c ----------------------------------------------

#define A(i) syscall_arg(f, (i))

s32 sys_thread_call(u32 n, ee_frame_t *f, int *handled)
{
	thread_t *t;
	*handled = 1;

	switch (n) {
	case 32: // CreateThread
		return create_thread((const thread_param_t *)A(0));
	case 33: // DeleteThread
		t = thread_get((s32)A(0));
		if (t == NULL || t->status != THS_DORMANT || t == &threads[current])
			return -1;
		t->used = 0;
		return (s32)A(0);
	case 34: // StartThread
		return start_thread((s32)A(0), A(1));
	case 35: // ExitThread
	case 36: // ExitDeleteThread
		t = &threads[current];
		t->status = THS_DORMANT;
		if (n == 36 && current != MAIN_THREAD)
			t->used = 0;
		need_resched = 1;
		return 0;
	case 37: // TerminateThread
	case 38: // iTerminateThread
		t = thread_get((s32)A(0));
		if (t == NULL || t == &threads[current])
			return -1;
		terminate(t);
		return (s32)A(0);
	case 39: // DisableDispatchThread
	case 40: // EnableDispatchThread
		return 0; // TODO: honour dispatch disabling
	case 41: // ChangeThreadPriority
	case 42: { // iChangeThreadPriority
		s32 prio = (s32)A(1);
		t = thread_get((s32)A(0));
		if (t == NULL || prio < 0 || prio >= 128)
			return -1;
		s32 old = t->prio;
		t->prio = prio;
		need_resched = 1;
		return old;
	}
	case 43: // RotateThreadReadyQueue
	case 44: { // iRotateThreadReadyQueue
		// Move the running thread to the back of its priority if it has
		// this priority, else the first ready thread with this priority.
		s32 prio = (s32)A(0);
		thread_t *victim = NULL;
		if (threads[current].prio == prio) {
			victim = &threads[current];
		} else {
			for (s32 i = 1; i < MAX_THREADS; i++) {
				t = &threads[i];
				if (t->used && t->status == THS_READY && t->prio == prio &&
				    (victim == NULL || t->seq < victim->seq))
					victim = t;
			}
		}
		if (victim != NULL) {
			victim->status = THS_READY;
			victim->seq = next_seq();
			need_resched = 1;
		}
		return prio;
	}
	case 45: // ReleaseWaitThread
	case 46: // iReleaseWaitThread
		t = thread_get((s32)A(0));
		if (t == NULL || !(t->status & THS_WAIT))
			return -1;
		t->ctx.gpr[2].w[0] = (u32)-1;
		release_wait(t);
		return (s32)A(0);
	case 47: // GetThreadId
		return current;
	case 48: // ReferThreadStatus
	case 49: // iReferThreadStatus
		return refer_thread_status((s32)A(0), (thread_param_t *)A(1));
	case 50: // SleepThread
		t = &threads[current];
		if (t->wakeup_count > 0) {
			t->wakeup_count--;
			return current;
		}
		f->gpr[2].w[0] = (u32)current;
		block_current(WAIT_SLEEP, 0);
		return current;
	case 51: // WakeupThread
	case 52: // iWakeupThread
		t = thread_get((s32)A(0));
		if (t == NULL || t == &threads[current])
			return -1;
		if ((t->status & THS_WAIT) && t->wait_type == WAIT_SLEEP)
			release_wait(t);
		else
			t->wakeup_count++;
		return (s32)A(0);
	case 53: // CancelWakeupThread
	case 54: { // iCancelWakeupThread
		t = thread_get((s32)A(0));
		if (t == NULL)
			return -1;
		s32 old = t->wakeup_count;
		t->wakeup_count = 0;
		return old;
	}
	case 55: // SuspendThread
	case 56: // iSuspendThread
		t = thread_get((s32)A(0));
		if (t == NULL || t == &threads[current])
			return -1;
		if (t->status == THS_READY)
			t->status = THS_SUSPEND;
		else if (t->status == THS_WAIT)
			t->status = THS_WAITSUSPEND;
		else
			return -1;
		return (s32)A(0);
	case 57: // ResumeThread
	case 58: // iResumeThread
		t = thread_get((s32)A(0));
		if (t == NULL)
			return -1;
		if (t->status == THS_SUSPEND)
			make_ready(t);
		else if (t->status == THS_WAITSUSPEND)
			t->status = THS_WAIT;
		else
			return -1;
		return (s32)A(0);
	case 60: { // SetupThread(gp, stack, stack_size, args, root)
		u32 size = A(2);
		u32 stack = A(1) == 0xFFFFFFFFu ? RAM_TOP - size : A(1);
		t = &threads[current];
		t->gp = A(0);
		t->stack = stack;
		t->stack_size = size;
		if (A(3) != 0) {
			// Copy the exec arguments, rebasing argv into the caller's buffer.
			exec_args_t *dst = (exec_args_t *)A(3);
			memcpy(dst, &exec_args, sizeof(*dst));
			for (s32 i = 0; i < exec_args.argc && i < EXEC_MAX_ARGS; i++)
				dst->argv[i] = (u32)dst->payload +
					       (exec_args.argv[i] - (u32)exec_args.payload);
		}
		return (s32)(stack + size);
	}
	case 61: // SetupHeap(start, size)
		heap_end = A(1) == 0xFFFFFFFFu ? threads[current].stack : A(0) + A(1);
		return (s32)heap_end;
	case 62: // EndOfHeap
		return (s32)heap_end;
	case 64: // CreateSema
		return create_sema((const sema_param_t *)A(0));
	case 65: // DeleteSema
		return delete_sema((s32)A(0));
	case 66: // SignalSema
	case 67: // iSignalSema
		return signal_sema((s32)A(0));
	case 68: // WaitSema
		return wait_sema((s32)A(0), f);
	case 69: // PollSema
	case 70: { // iPollSema
		sema_t *s = sema_get((s32)A(0));
		if (s == NULL || s->count <= 0)
			return -1;
		s->count--;
		return (s32)A(0);
	}
	case 71: // ReferSemaStatus
	case 72: // iReferSemaStatus
		return refer_sema_status((s32)A(0), (sema_param_t *)A(1));
	}
	*handled = 0;
	return 0;
}

// --- ExecPS2 support --------------------------------------------------------

// Reset threads and semaphores and turn the live frame into the start of a
// new program, run as the main thread (id 1) at priority 0.
void threads_exec(ee_frame_t *f, u32 entry, u32 gp, s32 argc, const char *const *argv)
{
	for (s32 i = 2; i < MAX_THREADS; i++)
		threads[i].used = 0;
	for (s32 i = 0; i < MAX_SEMAS; i++)
		semas[i].used = 0;
	heap_end = 0;

	// Keep the arguments in kernel memory until SetupThread asks for them.
	memset(&exec_args, 0, sizeof(exec_args));
	u32 used = 0;
	for (s32 i = 0; i < argc && i < EXEC_MAX_ARGS; i++) {
		u32 len = strlen(argv[i]) + 1;
		if (used + len > EXEC_PAYLOAD)
			break;
		memcpy(exec_args.payload + used, argv[i], len);
		exec_args.argv[i] = (u32)exec_args.payload + used;
		exec_args.argc++;
		used += len;
	}

	thread_t *main = &threads[MAIN_THREAD];
	main->used = 1;
	main->status = THS_RUN;
	main->prio = main->init_prio = 0;
	main->wakeup_count = 0;
	main->wait_type = WAIT_NONE;
	main->func = entry;
	main->gp = gp;
	current = MAIN_THREAD;
	need_resched = 0;

	init_context(main, entry, RAM_TOP - 16, gp, (u32)exec_args.argc);
	main->ctx.gpr[5].w[0] = (u32)exec_args.argv; // a1 = argv
	memcpy(f, &main->ctx, sizeof(*f));
}
