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
	u32 epc;         // 0x210
	u32 cause;       // 0x214
	u32 status;      // 0x218
	u32 badvaddr;    // 0x21C
	u32 vector;      // 0x220
	u32 pad[3];
} ee_frame_t;

void ee_exceptions_install(void);
void ee_exception(ee_frame_t *f); // called from vectors.S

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

#endif
