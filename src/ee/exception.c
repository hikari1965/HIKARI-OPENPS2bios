// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - EE exception set-up and dispatch.

#include <hikari/ee_exception.h>
#include <hikari/libc.h>
#include <hikari/sio.h>

extern const u32 ee_vector_stubs[];

// Status: CU0-2 usable (kernel, FPU, VU0 macro), BEV=0 so vectors are in
// RAM, ERL=EXL=0, interrupts off. KSU=kernel.
#define STATUS_KERNEL 0x70000000u

u32 ee_get_status(void)
{
	u32 v;
	__asm__ volatile("mfc0 %0, $12" : "=r"(v));
	return v;
}

void ee_set_status(u32 v)
{
	__asm__ volatile("mtc0 %0, $12\n"
			 ".word 0x0000040F\n" // SYNC.P
			 :
			 : "r"(v)
			 : "memory");
}

void ee_exceptions_install(void)
{
	static const u32 vector_addr[] = {
		0x80000000, 0x80000080, 0x80000100, 0x80000180, 0x80000200,
	};

	for (u32 i = 0; i < ARRAY_SIZE(vector_addr); i++)
		memcpy((void *)vector_addr[i], &ee_vector_stubs[i * 4], 16);
	// TODO(real hardware): write back D-cache, invalidate I-cache lines.
	ee_set_status(STATUS_KERNEL);
}

static void panic(const ee_frame_t *f)
{
	static const char *const reg_names[32] = {
		"zr", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2",
		"t3", "t4", "t5", "t6", "t7", "s0", "s1", "s2", "s3", "s4", "s5",
		"s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra",
	};

	sio_puts("\n*** HIKARI BIOS: unhandled exception ***\nvector ");
	sio_puthex(f->vector);
	sio_puts(" code ");
	sio_puthex((f->cause >> 2) & 0x1F);
	sio_puts(" EPC ");
	sio_puthex(f->epc);
	sio_puts(" BadVAddr ");
	sio_puthex(f->badvaddr);
	sio_puts(" Status ");
	sio_puthex(f->status);
	sio_putc('\n');
	for (int r = 1; r < 32; r++) {
		sio_puts(reg_names[r]);
		sio_putc('=');
		sio_puthex(f->gpr[r].w[0]);
		sio_putc((r % 4 == 3) ? '\n' : ' ');
	}
	sio_puts("\nhalted\n");
	for (;;) {
	}
}

ee_frame_t *ee_exception(ee_frame_t *f)
{
	u32 code = (f->cause >> 2) & 0x1F;

	if (f->vector == VEC_COMMON && code == EXC_SYSCALL) {
		f->epc += 4; // resume after SYSCALL (never in a delay slot)
		syscall_dispatch(f);
	} else if (f->vector == VEC_INTERRUPT || (f->vector == VEC_COMMON && code == EXC_INT)) {
#ifdef HB_TRACE_SYSCALLS
		{ // make TRACE=1: sample where interrupted code runs (finds busy loops)
			static u32 samples;
			if (++samples % 128 == 0) {
				sio_puts("[trace] interrupt: thread ");
				sio_puthex((u32)threads_current());
				sio_puts(" epc ");
				sio_puthex(f->epc);
				sio_puts(" ra ");
				sio_puthex(f->gpr[31].w[0]);
				sio_putc('\n');
			}
		}
#endif
		intc_dispatch(f);
	} else {
		panic(f);
	}

	// Thread switches only happen when leaving the outermost exception.
	if (ee_exc_state.depth == 1)
		sched_run(f);
	return f;
}
