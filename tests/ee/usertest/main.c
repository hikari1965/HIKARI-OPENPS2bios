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

// --- A minimal SIF command client (our own), to test the IOP kernel --------

#define SIF_CMD_SET_SREG 0x80000001u
#define SIF_CMD_INIT_CMD 0x80000002u
#define SIF_STAT_CMDINIT 0x20000u
#define UNCACHED(p) ((u32)(p) | 0x20000000u)

static unsigned char ee_pktbuf[128] __attribute__((aligned(64)));
static u32 out_pkt[8] __attribute__((aligned(64)));
static volatile u32 sregs[32];
static volatile u32 sif_packets;
// Entry stubs record $sp before any C prologue touches it, then jump to the
// C function. The kernel must call program code with a 16-byte aligned stack.
volatile u32 entry_sp_bits;
#define SP_PROBE(stub, target)                                            \
	__asm__(".text\n.set push\n.set noreorder\n.set noat\n.globl " #stub \
		"\n" #stub ":\n"                                          \
		"	lui $1, %hi(entry_sp_bits)\n"                     \
		"	lw $25, %lo(entry_sp_bits)($1)\n"                 \
		"	andi $24, $29, 15\n"                               \
		"	or $25, $25, $24\n"                                \
		"	j " #target "\n"                                    \
		"	sw $25, %lo(entry_sp_bits)($1)\n"                 \
		".set pop\n")

s32 sif0_handler(s32 channel);
s32 add_in_kernel(s32 a, s32 b);
s32 sif0_handler_entry(s32 channel);
s32 add_in_kernel_entry(s32 a, s32 b);
SP_PROBE(sif0_handler_entry, sif0_handler);
SP_PROBE(add_in_kernel_entry, add_in_kernel);

s32 sif0_handler(s32 channel)
{
	(void)channel;
	// Same order as SDK handlers: copy the packet, re-arm SIF0 with a
	// syscall from interrupt context, then act on the copy. This checks
	// that a nested syscall returns with the handler's state intact.
	volatile u32 *p = (volatile u32 *)UNCACHED(ee_pktbuf);
	u32 pkt[6];
	for (int i = 0; i < 6; i++)
		pkt[i] = p[i];
	p[0] = 0;
	sys(-120, 0, 0, 0, 0); // iSifSetDChain: receive the next packet
	if (pkt[0] & 0xFF) {
		if (pkt[2] == SIF_CMD_SET_SREG && pkt[4] < 32)
			sregs[pkt[4]] = pkt[5];
		sif_packets++;
	}
	return 0;
}

typedef struct {
	u32 src, dest;
	s32 size;
	u32 attr;
} sif_dma_t;

static int sif_send(u32 iopbuf, u32 cid, u32 opt, u32 psize, u32 word4)
{
	volatile u32 *p = (volatile u32 *)UNCACHED(out_pkt);
	p[0] = psize;
	p[1] = 0;
	p[2] = cid;
	p[3] = opt;
	p[4] = word4;
	sif_dma_t t = { UNCACHED(out_pkt), iopbuf, (s32)psize, 0x40 | 0x4 };
	s32 id = sys(119, (u32)&t, 1, 0, 0); // SifSetDma
	for (int i = 0; id != 0 && sys(118, (u32)id, 0, 0, 0) >= 0 && i < 10000000; i++) {
	}
	return id != 0;
}

static void test_sif(void)
{
	sys(18, 5, (u32)sif0_handler_entry, 0, 0); // AddDmacHandler(SIF0)
	sys(22, 5, 0, 0, 0);                 // EnableDmac(SIF0)
	sys(120, 0, 0, 0, 0);                // SifSetDChain

	int ready = 0;
	for (int i = 0; i < 20000000 && !ready; i++)
		ready = (sys(122, 4, 0, 0, 0) & SIF_STAT_CMDINIT) != 0; // SMFLAG
	check(ready, "IOP kernel up: SMFLAG.CMDINIT");
	if (!ready)
		return;
	u32 iopbuf = (u32)sys(122, 2, 0, 0, 0); // SUBADDR (SMCOM)
	check(iopbuf != 0, "IOP command buffer address in SMCOM");

	check(sif_send(iopbuf, SIF_CMD_INIT_CMD, 0, 20, UNCACHED(ee_pktbuf)), "SifSetDma: INIT_CMD to the IOP");
	sif_send(iopbuf, SIF_CMD_INIT_CMD, 1, 16, 0); // RPC start-up
	for (int i = 0; i < 20000000 && !sregs[0]; i++) {
	}
	check(sregs[0] == 1 && sif_packets == 1, "IOP answered over SIF0 (SET_SREG RPCINIT)");
	check(entry_sp_bits == 0, "program code called with a 16-byte aligned stack (LQ/SQ)");
}

s32 add_in_kernel(s32 a, s32 b)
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
	sys(116, 200, (u32)add_in_kernel_entry, 0, 0);
	check(sys(200, 40, 2, 0, 0) == 42, "SetSyscall handler runs with arguments");
	u32 osd = 0;
	sys(75, (u32)&osd, 0, 0, 0); // GetOsdConfigParam
	check(((osd >> 16) & 31) == 1, "GetOsdConfigParam: language English");

	test_sif();

	if (failures)
		print("USERTEST: FAIL (%d)\n", failures, 0);
	else
		print("USERTEST: PASS\n", 0, 0);
	return 0;
}
