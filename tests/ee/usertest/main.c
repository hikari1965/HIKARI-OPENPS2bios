// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS user test: runs as a normal program (rom0:BOOTELF) and checks
// the kernel from the outside, the way a game uses it. Prints results with
// _print; the last line is "USERTEST: PASS" or "USERTEST: FAIL (n)".

typedef unsigned int u32;
typedef int s32;

static s32 sys(s32 n, u32 a0, u32 a1, u32 a2, u32 a3)
{
	register s32 v1 __asm__("$3") = n;
	register u32 r4 __asm__("$4") = a0;
	register u32 r5 __asm__("$5") = a1;
	register u32 r6 __asm__("$6") = a2;
	register u32 r7 __asm__("$7") = a3;
	register s32 v0 __asm__("$2");
	__asm__ volatile("syscall" : "=r"(v0) : "r"(v1), "r"(r4), "r"(r5), "r"(r6), "r"(r7) : "memory");
	return v0;
}

#define print(fmt, a, b) sys(117, (u32)(fmt), (u32)(a), (u32)(b), 0)

typedef struct {
	s32 count, max_count, init_count, wait_threads;
	u32 attr, option;
} sema_param_t;

typedef struct {
	s32 status;
	u32 func, stack;
	s32 stack_size;
	u32 gp_reg;
	s32 initial_priority, current_priority;
	u32 attr, option, wait_type, wait_id, wakeup_count;
} thread_param_t;

extern char _end[];
static int failures;
static volatile u32 shared_word;
static s32 done_sema;
static volatile float worker_result;
static unsigned char worker_stack[8192] __attribute__((aligned(16)));

static void check(int ok, const char *what)
{
	print(ok ? "  ok   %s\n" : "  FAIL %s\n", what, 0);
	if (!ok)
		failures++;
}

static s32 add_in_kernel(s32 a, s32 b)
{
	return a + b;
}

static void worker(u32 arg)
{
	volatile float a = 2.25f, b = (float)arg;
	worker_result = a * b; // FPU use in another thread
	sys(66, (u32)done_sema, 0, 0, 0); // SignalSema
}

int main(int argc, char **argv)
{
	print("USERTEST: started, argc=%d argv[0]=%s\n", argc, argc > 0 ? argv[0] : "(none)");
	check(argc == 1 && argv[0][0] == 'r', "arguments from ExecPS2 via SetupThread");
	check(sys(47, 0, 0, 0, 0) == 1, "GetThreadId == 1");
	check((u32)sys(62, 0, 0, 0, 0) > (u32)_end, "EndOfHeap above the program");

	// TLB mirrors of main RAM.
	u32 addr = (u32)&shared_word;
	shared_word = 0x1234ABCD;
	check(*(volatile u32 *)(addr | 0x20000000) == 0x1234ABCD, "uncached mirror 0x2xxxxxxx");
	check(*(volatile u32 *)(addr | 0x30000000) == 0x1234ABCD, "accelerated mirror 0x3xxxxxxx");
	*(volatile u32 *)0x70000010 = 0xCAFEF00D;
	check(*(volatile u32 *)0x70000010 == 0xCAFEF00D, "scratchpad at 0x70000000");
	check((*(volatile u32 *)0x1000F010 & ~0x7FFFu) == 0, "I/O registers at 0x10000000");

	// FPU state survives a thread switch.
	volatile float mine = 1.5f;
	sema_param_t sp = { 0, 1, 0, 0, 0, 0 };
	done_sema = sys(64, (u32)&sp, 0, 0, 0);
	thread_param_t tp = { 0, (u32)worker, (u32)worker_stack, sizeof(worker_stack), 0, 16, 0, 0, 0, 0, 0, 0 };
	s32 tid = sys(32, (u32)&tp, 0, 0, 0);
	sys(34, (u32)tid, 4, 0, 0); // StartThread(tid, 4); main (priority 0) keeps running
	sys(68, (u32)done_sema, 0, 0, 0); // WaitSema: lets the worker run
	check(worker_result == 9.0f && mine * 2.0f == 3.0f, "FPU values across a thread switch");

	// SetSyscall: install our own handler as syscall 200 and call it.
	sys(116, 200, (u32)add_in_kernel, 0, 0);
	check(sys(200, 40, 2, 0, 0) == 42, "SetSyscall handler runs with arguments");
	u32 osd = 0;
	sys(75, (u32)&osd, 0, 0, 0); // GetOsdConfigParam
	check(((osd >> 16) & 31) == 1, "GetOsdConfigParam: language English");

	if (failures)
		print("USERTEST: FAIL (%d)\n", failures, 0);
	else
		print("USERTEST: PASS\n", 0, 0);
	return 0;
}
