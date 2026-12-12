// SPDX-License-Identifier: GPL-3.0-or-later
// EE exception handling: register frame and entry points.
#ifndef HIKARI_EE_EXCEPTION_H
#define HIKARI_EE_EXCEPTION_H

#include <hikari/types.h>

// Exception vectors (kseg0, Status.BEV = 0). Source: ps2tek "EE exceptions".
enum {
	VEC_TLB_REFILL = 0, // 0x80000000
	VEC_COUNTER = 1,    // 0x80000080
	VEC_DEBUG = 2,      // 0x80000100
	VEC_COMMON = 3,     // 0x80000180
	VEC_INTERRUPT = 4,  // 0x80000200
};

// Cause.ExcCode values
enum {
	EXC_INT = 0,
	EXC_TLB_MOD = 1,
	EXC_TLB_LOAD = 2,
	EXC_TLB_STORE = 3,
	EXC_ADDR_LOAD = 4,
	EXC_ADDR_STORE = 5,
	EXC_BUS_INSN = 6,
	EXC_BUS_DATA = 7,
	EXC_SYSCALL = 8,
	EXC_BREAK = 9,
	EXC_RESERVED_INSN = 10,
	EXC_COP_UNUSABLE = 11,
	EXC_OVERFLOW = 12,
	EXC_TRAP = 13,
};

// The R5900 has 128-bit GPRs; the handler saves all of them (layout must
// match src/ee/vectors.S).
typedef struct {
	u32 w[4];
} qword_t;

typedef struct {
	qword_t gpr[32]; // 0x000
	u64 hi, lo;      // 0x200, 0x208
	u64 hi1, lo1;    // 0x210, 0x218
	u32 epc;         // 0x220
	u32 cause;       // 0x224
	u32 status;      // 0x228
	u32 badvaddr;    // 0x22C
	u32 vector;      // 0x230
	u32 sa;          // 0x234
	u32 fcr31;       // 0x238
	u32 pad;         // 0x23C
	u32 fpr[32];     // 0x240
} ee_frame_t;        // 0x2C0 bytes

_Static_assert(sizeof(ee_frame_t) == 0x2C0, "frame layout must match vectors.S");

typedef struct {
	u32 vector;
	u32 depth; // exception nesting level, 1 = outermost
} ee_exc_state_t;
extern ee_exc_state_t ee_exc_state;

// Status for running threads: CU0-2, EIE, IM2 (INTC), IM3 (DMAC), IE.
#define STATUS_THREAD 0x70010C01u
#define STATUS_EXL (1u << 1)
#define STATUS_EIE (1u << 16)

u32 ee_get_status(void);
void ee_set_status(u32 v);
s32 ee_call_with_gp(u32 fn, u32 gp, u32 a0, u32 a1, u32 a2);
extern const u32 ee_thread_exit_stub[];
extern const u32 ee_idle_loop[];

void ee_exceptions_install(void);
// Called from vectors.S; returns the frame to resume.
ee_frame_t *ee_exception(ee_frame_t *f);

// Kernel-side syscall (same path a game takes). Used by the kernel itself.
static inline s32 ee_syscall(s32 n, u32 a0, u32 a1, u32 a2, u32 a3)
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

// Syscalls (src/ee/syscall.c)
void syscall_dispatch(ee_frame_t *f);
const char *syscall_name(u32 n);
u32 syscall_arg(const ee_frame_t *f, int i);

// Threads and semaphores (src/ee/thread.c)
void threads_init(void);
s32 threads_current(void);
void sched_run(ee_frame_t *f); // switch threads if needed (outermost only)
s32 sys_thread_call(u32 n, ee_frame_t *f, int *handled);
void threads_exec(ee_frame_t *f, u32 entry, u32 gp, s32 argc, const char *const *argv);

// Interrupt handlers (src/ee/intc.c)
void intc_dispatch(ee_frame_t *f);
s32 sys_intc_call(u32 n, ee_frame_t *f, int *handled);
void intc_reset(void);
void syscalls_reset_user(void);

// Program loading (src/ee/exec.c) and the TLB (src/ee/tlb.c)
s32 sys_exec_call(u32 n, ee_frame_t *f, int *handled);
s32 ee_call_user_syscall(u32 fn, u32 gp, const ee_frame_t *f);

// SIF and system configuration (src/ee/sif.c)
s32 sys_sif_call(u32 n, ee_frame_t *f, int *handled);
void sif_boot_init(void);
u32 tlb_init(void);

#endif
