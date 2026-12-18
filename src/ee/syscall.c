// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - EE syscall dispatcher.
//
// The syscall number is in $v1; a negative number is the interrupt-context
// variant of the same call. Arguments follow the EE EABI: $a0-$a3, then
// $t0-$t3. The result goes in $v0.
//
// Every call is checked against the table. Calls that are not implemented
// yet are logged on the EE console ("SYSCALL ... not implemented") the
// first time they happen, so running a game shows exactly what to write
// next. Names follow ps2sdk's public headers.

#include <hikari/ee_exception.h>
#include <hikari/gs.h>
#include <hikari/sio.h>

#define NUM_SYSCALLS 128

static const char *const names[NUM_SYSCALLS] = {
	[0] = "RFU000_FullReset", [1] = "ResetEE", [2] = "SetGsCrt",
	[4] = "Exit", [5] = "RFU005", [6] = "LoadExecPS2", [7] = "ExecPS2",
	[10] = "AddSbusIntcHandler", [11] = "RemoveSbusIntcHandler",
	[12] = "Interrupt2Iop", [13] = "SetVTLBRefillHandler",
	[14] = "SetVCommonHandler", [15] = "SetVInterruptHandler",
	[16] = "AddIntcHandler", [17] = "RemoveIntcHandler",
	[18] = "AddDmacHandler", [19] = "RemoveDmacHandler",
	[20] = "_EnableIntc", [21] = "_DisableIntc", [22] = "_EnableDmac",
	[23] = "_DisableDmac", [24] = "SetAlarm", [25] = "ReleaseAlarm",
	[26] = "_iEnableIntc", [27] = "_iDisableIntc", [28] = "_iEnableDmac",
	[29] = "_iDisableDmac", [30] = "iSetAlarm", [31] = "iReleaseAlarm",
	[32] = "CreateThread", [33] = "DeleteThread", [34] = "StartThread",
	[35] = "ExitThread", [36] = "ExitDeleteThread", [37] = "TerminateThread",
	[38] = "iTerminateThread", [39] = "DisableDispatchThread",
	[40] = "EnableDispatchThread", [41] = "ChangeThreadPriority",
	[42] = "iChangeThreadPriority", [43] = "RotateThreadReadyQueue",
	[44] = "iRotateThreadReadyQueue", [45] = "ReleaseWaitThread",
	[46] = "iReleaseWaitThread", [47] = "GetThreadId",
	[48] = "ReferThreadStatus", [49] = "iReferThreadStatus",
	[50] = "SleepThread", [51] = "WakeupThread", [52] = "iWakeupThread",
	[53] = "CancelWakeupThread", [54] = "iCancelWakeupThread",
	[55] = "SuspendThread", [56] = "iSuspendThread", [57] = "ResumeThread",
	[58] = "iResumeThread", [60] = "SetupThread", [61] = "SetupHeap",
	[62] = "EndOfHeap", [64] = "CreateSema", [65] = "DeleteSema",
	[66] = "SignalSema", [67] = "iSignalSema", [68] = "WaitSema",
	[69] = "PollSema", [70] = "iPollSema", [71] = "ReferSemaStatus",
	[72] = "iReferSemaStatus", [74] = "SetOsdConfigParam",
	[75] = "GetOsdConfigParam", [76] = "GetGsHParam", [77] = "GetGsVParam",
	[78] = "SetGsHParam", [79] = "SetGsVParam",
	[92] = "EnableIntcHandler", [93] = "DisableIntcHandler",
	[94] = "EnableDmacHandler", [95] = "DisableDmacHandler",
	[96] = "KSeg0", [97] = "EnableCache", [98] = "DisableCache",
	[99] = "GetCop0", [100] = "FlushCache", [102] = "CpuConfig",
	[103] = "iGetCop0", [104] = "iFlushCache", [106] = "iCpuConfig",
	[107] = "SifStopDma", [108] = "SetCPUTimerHandler",
	[109] = "SetCPUTimer", [110] = "SetOsdConfigParam2",
	[111] = "GetOsdConfigParam2", [112] = "GsGetIMR", [113] = "GsPutIMR",
	[114] = "SetPgifHandler", [115] = "SetVSyncFlag", [116] = "SetSyscall",
	[117] = "_print", [118] = "SifDmaStat", [119] = "SifSetDma",
	[120] = "SifSetDChain", [121] = "SifSetReg", [122] = "SifGetReg",
	[123] = "ExecOSD", [124] = "Deci2Call", [125] = "PSMode",
	[126] = "MachineType", [127] = "GetMemorySize",
};

const char *syscall_name(u32 n)
{
	if (n < NUM_SYSCALLS && names[n])
		return names[n];
	return "(reserved)";
}

// --- Argument access ------------------------------------------------------

u32 syscall_arg(const ee_frame_t *f, int i)
{
	// a0-a3 are GPR 4-7, t0-t3 are GPR 8-11.
	return f->gpr[4 + i].w[0];
}

#define arg syscall_arg

// --- Implementations ----------------------------------------------------

typedef s32 (*syscall_fn)(ee_frame_t *f);

static u64 gs_imr = 0x7F00; // all GS interrupts masked

static s32 sys_SetGsCrt(ee_frame_t *f)
{
	gs_set_crt(arg(f, 0), arg(f, 1), arg(f, 2));
	return 0;
}

static s32 sys_GsGetIMR(ee_frame_t *f)
{
	(void)f;
	return (s32)gs_imr;
}

static s32 sys_GsPutIMR(ee_frame_t *f)
{
	u64 old = gs_imr;
	gs_imr = arg(f, 0);
	gs_put_imr(gs_imr);
	return (s32)old;
}

static s32 sys_FlushCache(ee_frame_t *f)
{
	// PCSX2 does not emulate the EE caches by default.
	// TODO(real hardware): mode 0 = write back D-cache, 2 = invalidate I-cache.
	(void)f;
	return 0;
}

static s32 sys_GetMemorySize(ee_frame_t *f)
{
	(void)f;
	return 32 * 1024 * 1024;
}

// _print(fmt, ...): a small printf for the EE console (%s %d %u %x %c %p %%).
static s32 sys_print(ee_frame_t *f)
{
	const char *s = (const char *)arg(f, 0);
	int next = 1;
	static const char hex[] = "0123456789abcdef";

	for (; *s; s++) {
		if (*s != '%') {
			sio_putc(*s);
			continue;
		}
		s++;
		while (*s == '-' || *s == '0' || (*s >= '1' && *s <= '9') || *s == 'l')
			s++; // width and length flags are ignored
		u32 v = next < 8 ? arg(f, next) : 0;
		switch (*s) {
		case 's':
			sio_puts(v ? (const char *)v : "(null)");
			next++;
			break;
		case 'c':
			sio_putc((char)v);
			next++;
			break;
		case 'd':
		case 'i':
		case 'u': {
			char buf[12];
			int n = 0;
			if (*s != 'u' && (s32)v < 0) {
				sio_putc('-');
				v = (u32)(-(s32)v);
			}
			do {
				buf[n++] = (char)('0' + v % 10);
				v /= 10;
			} while (v);
			while (n)
				sio_putc(buf[--n]);
			next++;
			break;
		}
		case 'x':
		case 'X':
		case 'p': {
			int started = 0;
			for (int sh = 28; sh >= 0; sh -= 4) {
				int d = (v >> sh) & 0xF;
				if (d || started || sh == 0) {
					sio_putc(hex[d]);
					started = 1;
				}
			}
			next++;
			break;
		}
		case '%':
			sio_putc('%');
			break;
		case '\0':
			return 0;
		default:
			sio_putc('%');
			sio_putc(*s);
		}
	}
	return 0;
}


// --- Program-installed handlers (SetSyscall) --------------------------------

// SetSyscall(n, fn) replaces syscall n with a program's own function, run in
// kernel mode. SDK libraries use it to run short pieces of code with kernel
// rights. Numbers 0-255 are kept; others are ignored.
#define USER_SYSCALLS 256
static u32 user_table[USER_SYSCALLS];

static s32 sys_SetSyscall(ee_frame_t *f)
{
	u32 n = arg(f, 0), fn = arg(f, 1);
	if (n < USER_SYSCALLS)
		user_table[n] = fn;
	else
		sio_puts("SetSyscall: number above 255 ignored\n");
	return 0;
}

void syscalls_reset_user(void)
{
	for (u32 i = 0; i < USER_SYSCALLS; i++)
		user_table[i] = 0;
}

// --- Dispatcher -------------------------------------------------------------

static const syscall_fn table[NUM_SYSCALLS] = {
	[2] = sys_SetGsCrt,
	[100] = sys_FlushCache,
	[104] = sys_FlushCache, // iFlushCache
	[112] = sys_GsGetIMR,
	[113] = sys_GsPutIMR,
	[116] = sys_SetSyscall,
	[117] = sys_print,
	[127] = sys_GetMemorySize,
};

static u8 reported[NUM_SYSCALLS + 1];

static void report_missing(s32 number, u32 n, const ee_frame_t *f)
{
	u32 slot = n < NUM_SYSCALLS ? n : NUM_SYSCALLS;
	if (reported[slot])
		return;
	reported[slot] = 1;

	sio_puts("SYSCALL ");
	sio_puthex((u32)number);
	sio_puts(number < 0 ? " (interrupt) " : " ");
	sio_puts(syscall_name(n));
	sio_puts(" not implemented; a0=");
	sio_puthex(arg(f, 0));
	sio_puts(" a1=");
	sio_puthex(arg(f, 1));
	sio_puts(" ra=");
	sio_puthex(f->gpr[31].w[0]);
	sio_putc('\n');
}

#ifdef HB_TRACE_SYSCALLS
// make TRACE=1: log every syscall (up to a limit) to the EE console.
// Calls repeating one of the last few (number, return address) pairs are
// counted instead of logged, so polling loops do not flood the log.
#define TRACE_LIMIT 1500
#define TRACE_RECENT 8
static u32 traced, recent[TRACE_RECENT], recent_pos, skipped;

// Probe (trace builds): registers and stack of a thread entering
// WaitSema(HB_PROBE_SEMA) (thread 3 for now), to see what a waiting loop polls.
#ifdef HB_PROBE_SEMA
static void probe(u32 n, const ee_frame_t *f, u32 thread)
{
	static int shown;
	if (n != 68 || syscall_arg(f, 0) != HB_PROBE_SEMA || shown >= 6 || thread != 3)
		return;
	shown++;
	sio_puts("[probe] thread ");
	sio_puthex(thread);
	for (int r = 16; r <= 23; r++) { // s0-s7
		sio_puts(r == 16 ? " s0-s7" : "");
		sio_putc(' ');
		sio_puthex(f->gpr[r].w[0]);
	}
	sio_puts(" sp ");
	sio_puthex(f->gpr[29].w[0]);
	sio_puts(" fp ");
	sio_puthex(f->gpr[30].w[0]);
	sio_puts("\n[probe] stack");
	const volatile u32 *sp = (const volatile u32 *)(f->gpr[29].w[0] | 0x80000000u);
	for (int i = 0; i < 24; i++) {
		sio_putc(' ');
		sio_puthex(sp[i]);
	}
	sio_putc('\n');
	for (int r = 16; r <= 18; r += 2) { // memory at s0 and s2
		u32 base = f->gpr[r].w[0];
		if (base < 0x00100000u || base >= 0x02000000u)
			continue;
		sio_puts("[probe] mem ");
		sio_puthex(base);
		const volatile u32 *m = (const volatile u32 *)(base | 0x80000000u);
		for (int i = 0; i < 24; i++) {
			sio_putc(' ');
			sio_puthex(m[i]);
		}
		sio_putc('\n');
	}
}
#endif

static void trace(s32 number, u32 n, const ee_frame_t *f, u32 thread)
{
#ifdef HB_PROBE_SEMA
	probe(n, f, thread);
#endif
	if (traced >= TRACE_LIMIT || n == 117 /* _print: shown anyway */)
		return;

	u32 key = (u32)number ^ (f->gpr[31].w[0] << 8);
#ifdef HB_TRACE_NEW
	key ^= syscall_arg(f, 0) * 0x9E3779B1u; // the first argument counts too
	{ // TRACE_NEW=1: log each (syscall, caller, first argument) once
		static u32 seen_keys[2048];
		static u32 nseen;
		for (u32 i = 0; i < nseen; i++)
			if (seen_keys[i] == key)
				return;
		if (nseen == 2048)
			return;
		seen_keys[nseen++] = key;
		goto print;
	}
#endif
	for (int i = 0; i < TRACE_RECENT; i++)
		if (recent[i] == key) {
			if (++skipped % 256 != 1)
				return;
			sio_puts("[trace] (repeating) ");
			goto print; // show one of every 256 repeats
		}
	recent[recent_pos++ % TRACE_RECENT] = key;
	if (skipped) {
		sio_puts("[trace] (");
		sio_puthex(skipped);
		sio_puts(" repeated calls not shown)\n");
		skipped = 0;
	}
print:
#ifdef HB_TRACE_SKIP
	{ // do not print the first HB_TRACE_SKIP lines (to reach late calls)
		static u32 seen;
		if (seen < HB_TRACE_SKIP) {
			if (++seen == HB_TRACE_SKIP)
				sio_puts("[trace] skipped lines end here\n");
			return;
		}
	}
#endif
#ifndef HB_TRACE_NEW
	if (++traced == TRACE_LIMIT)
#else
	if (0)
#endif
		sio_puts("[trace] limit reached, further calls not logged\n");
	sio_puts("[trace] th");
	sio_puthex(thread);
	sio_puts(number < 0 ? " i " : "   ");
	if (n < USER_SYSCALLS && user_table[n]) {
		sio_puts("user#");
		sio_puthex(n);
	} else {
		sio_puts(syscall_name(n));
	}
	sio_puts("(");
	for (int i = 0; i < 4; i++) {
		sio_puthex(syscall_arg(f, i));
		sio_puts(i < 3 ? ", " : ")");
	}
	sio_puts(" ra ");
	sio_puthex(f->gpr[31].w[0]);
	sio_putc('\n');
}
#endif

void syscall_dispatch(ee_frame_t *f)
{
	s32 number = (s32)f->gpr[3].w[0];
	u32 n = (u32)(number < 0 ? -number : number);
	s32 result = 0;

#ifdef HB_TRACE_SYSCALLS
	trace(number, n, f, (u32)threads_current());
#endif

	int handled = 0;

	if (n < USER_SYSCALLS && user_table[n]) {
		result = ee_call_user_syscall(user_table[n], f->gpr[28].w[0], f);
		handled = 1;
	} else if (n < NUM_SYSCALLS && table[n]) {
		result = table[n](f);
		handled = 1;
	}
	if (!handled)
		result = sys_thread_call(n, f, &handled);
	if (!handled)
		result = sys_intc_call(n, f, &handled);
	if (!handled)
		result = sys_exec_call(n, f, &handled);
	if (!handled)
		result = sys_sif_call(n, f, &handled);
	if (!handled)
		report_missing(number, n, f);

	// Return value in $v0, sign-extended to 64 bits.
	f->gpr[2].w[0] = (u32)result;
	f->gpr[2].w[1] = result < 0 ? 0xFFFFFFFFu : 0;
}
