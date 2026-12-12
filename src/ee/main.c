// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - EE kernel main.

#include <hikari/ee_exception.h>
#include <hikari/gs.h>
#include <hikari/romdir.h>
#include <hikari/sio.h>

void kmain(void);

static void log_romver(void)
{
	romfile_t romver;

	if (romdir_find(ROM0_BASE, "ROMVER", &romver) != 0) {
		sio_puts("ROMVER: missing\n");
		return;
	}
	sio_puts("ROMVER: ");
	const char *s = romver.data;
	for (u32 i = 0; i < romver.size && s[i] != '\n'; i++)
		sio_putc(s[i]);
	sio_putc('\n');
}

static void draw_boot_screen(void)
{
	const rgb_t sky_top = { 0x10, 0x16, 0x3A };
	const rgb_t sky_bottom = { 0x02, 0x02, 0x08 };
	const rgb_t light = { 0xFF, 0xF4, 0xD8 };
	const rgb_t gold = { 0xFF, 0xC4, 0x5A };
	const rgb_t dim = { 0x8A, 0x92, 0xB8 };

	gs_gradient(0, 0, GS_WIDTH, GS_HEIGHT, sky_top, sky_bottom);

	gs_text_centered(150, 7, light, "HIKARI");
	gs_rect(200, 212, 440, 215, gold);
	gs_text_centered(232, 3, gold, "BIOS");

	gs_text_centered(330, 2, dim, "VERSION " HB_VERSION " - FREE SOFTWARE (GPL-3.0)");
	gs_text_centered(360, 2, dim, "KERNEL: THREADS, INTERRUPTS, ELF LOADER (ROM0).");
	gs_flush();
}

// Boot self-test: calls the kernel the way a game does (SYSCALL) and checks
// the results, so every boot exercises syscalls, threads, semaphores and
// interrupts. Results go to the EE console.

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

enum {
	SYS_CreateThread = 32, SYS_StartThread = 34, SYS_GetThreadId = 47,
	SYS_ChangeThreadPriority = 41, SYS_CreateSema = 64, SYS_SignalSema = 66,
	SYS_iSignalSema = -67, SYS_WaitSema = 68, SYS_AddIntcHandler = 16,
	SYS_EnableIntc = 20, SYS_DisableIntc = 21, SYS_RemoveIntcHandler = 17,
};

#define INTC_VBLANK_START 2

static volatile s32 order[8];
static volatile int order_n;
static s32 test_sema, vblank_sema;
static volatile u32 vblanks;
static u8 worker_stack[4096] ALIGNED(16);

static s32 call0(s32 n) { return ee_syscall(n, 0, 0, 0, 0); }
static s32 call1(s32 n, u32 a) { return ee_syscall(n, a, 0, 0, 0); }

static void worker(u32 arg)
{
	order[order_n++] = (s32)arg;
	call1(SYS_WaitSema, (u32)test_sema);
	order[order_n++] = (s32)arg + 1;
	// returning runs ExitThread
}

static s32 vblank_handler(s32 cause)
{
	(void)cause;
	vblanks++;
	call1(SYS_iSignalSema, (u32)vblank_sema);
	return 0;
}

static int check(int ok, const char *what)
{
	sio_puts(ok ? "  ok   " : "  FAIL ");
	sio_puts(what);
	sio_putc('\n');
	return ok ? 0 : 1;
}

static int self_test(void)
{
	int failures = 0;

	sio_puts("Self-test:\n");
	failures += check(call0(127) == 32 * 1024 * 1024, "GetMemorySize");
	s32 old = call1(113, 0xFF00); // GsPutIMR
	failures += check(call0(112) == 0xFF00 && old == 0x7F00, "GsPutIMR/GsGetIMR");
	call1(113, 0x7F00);
	ee_syscall(117, (u32) "  _print: %s %d 0x%x\n", (u32) "ok", (u32)-42, 0xBEEF);

	// Threads + semaphore: a higher-priority worker runs at once, blocks,
	// and resumes when main signals. Expected order: 10, 1, 11, 2.
	failures += check(call0(SYS_GetThreadId) == 1, "GetThreadId == 1 (main)");
	ee_syscall(SYS_ChangeThreadPriority, 0, 64, 0, 0);
	sema_param_t sp = { .init_count = 0, .max_count = 1 };
	test_sema = call1(SYS_CreateSema, (u32)&sp);
	thread_param_t tp = {
		.func = (u32)worker,
		.stack = (u32)worker_stack,
		.stack_size = sizeof(worker_stack),
		.initial_priority = 32,
	};
	s32 tid = call1(SYS_CreateThread, (u32)&tp);
	failures += check(test_sema > 0 && tid > 1, "CreateSema, CreateThread");
	ee_syscall(SYS_StartThread, (u32)tid, 10, 0, 0);
	order[order_n++] = 1;
	call1(SYS_SignalSema, (u32)test_sema);
	order[order_n++] = 2;
	failures += check(order_n == 4 && order[0] == 10 && order[1] == 1 &&
				  order[2] == 11 && order[3] == 2,
			  "thread order 10,1,11,2 (preemption, WaitSema, SignalSema, exit)");

	// Interrupts: VBlank handler signals a semaphore from interrupt context;
	// main blocks on it, so the idle thread runs in between.
	vblank_sema = call1(SYS_CreateSema, (u32)&sp);
	s32 hid = ee_syscall(SYS_AddIntcHandler, INTC_VBLANK_START, (u32)vblank_handler, 0, 0);
	call1(SYS_EnableIntc, INTC_VBLANK_START);
	for (int i = 0; i < 3; i++)
		call1(SYS_WaitSema, (u32)vblank_sema);
	call1(SYS_DisableIntc, INTC_VBLANK_START);
	ee_syscall(SYS_RemoveIntcHandler, INTC_VBLANK_START, (u32)hid, 0, 0);
	failures += check(hid > 0 && vblanks >= 3, "3 VBlank interrupts woke main via iSignalSema");

	sio_puts(failures ? "Self-test: FAILED\n" : "Self-test: passed\n");
	return failures;
}

void kmain(void)
{
	sio_puts("\nHIKARI BIOS " HB_VERSION ": EE kernel started\n");
	log_romver();

	ee_exceptions_install();
	threads_init();
	u32 tlb = tlb_init();
	sif_boot_init();
	sio_puts("Exception vectors, threads and TLB (");
	sio_puthex(tlb);
	sio_puts(" entries) ready\n");

	// Set the video mode through the syscall, as games do; PCSX2 watches
	// SetGsCrt to pick its output timing.
	gs_reset();
	ee_syscall(2, 1 /* interlaced */, 2 /* NTSC */, 1 /* FRAME mode */, 0);
	gs_init_draw();
	sio_puts("GS: NTSC 640x448 interlaced\n");

	self_test();
	draw_boot_screen();
	sio_puts("Boot screen drawn.\n");

	romfile_t bootelf;
	if (romdir_find(ROM0_BASE, "BOOTELF", &bootelf) == 0)
		ee_syscall(6, (u32) "rom0:BOOTELF", 0, 0, 0); // LoadExecPS2: no return
	sio_puts("No rom0:BOOTELF. EE idle.\n");

	for (;;) {
	}
}
