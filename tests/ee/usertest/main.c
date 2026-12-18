// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS user test: runs as a normal program (rom0:BOOTELF) and checks
// the kernel from the outside, the way a game uses it. Prints results with
// _print; the last line is "USERTEST: PASS" or "USERTEST: FAIL (n)".

typedef unsigned int u32;
typedef int s32;
typedef unsigned char u8;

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
#define SIF_CMD_RPC_END 0x80000008u
#define SIF_CMD_RPC_BIND 0x80000009u
#define SIF_CMD_RPC_CALL 0x8000000Au
static volatile u32 rpc_end[12];   // last RPC_END packet
static volatile u32 rpc_ends;
static volatile u32 user_cmd[8];   // last user command (cid < 0x80000000)
static volatile u32 user_cmds;
#define SIF_CMD_RPC_RDATA 0x8000000Cu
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
	u32 pkt[12];
	for (int i = 0; i < 12; i++)
		pkt[i] = p[i];
	p[0] = 0;
	sys(-120, 0, 0, 0, 0); // iSifSetDChain: receive the next packet
	if (pkt[0] & 0xFF) {
		if (pkt[2] == SIF_CMD_SET_SREG && pkt[4] < 32)
			sregs[pkt[4]] = pkt[5];
		if (pkt[2] == SIF_CMD_RPC_END) {
			for (int i = 0; i < 12; i++)
				rpc_end[i] = pkt[i];
			rpc_ends++;
		}
		if (!(pkt[2] & 0x80000000u)) {
			for (int i = 0; i < 8; i++)
				user_cmd[i] = pkt[i];
			user_cmds++;
		}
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

// Send a command packet of `words` words (header filled in here), with
// optional extra data that the IOP receives at `dest` first.
static u32 big_pkt[16] __attribute__((aligned(64)));
static int sif_send_words(u32 iopbuf, u32 cid, const u32 *w, u32 words, u32 extra, u32 dest, u32 size)
{
	volatile u32 *p = (volatile u32 *)UNCACHED(big_pkt);
	p[0] = words * 4 | size << 8;
	p[1] = size ? dest : 0;
	p[2] = cid;
	p[3] = 0;
	for (u32 i = 4; i < words; i++)
		p[i] = w[i];
	sif_dma_t t[2] = {
		{ extra, dest, (s32)size, 0 },
		{ UNCACHED(big_pkt), iopbuf, (s32)(words * 4), 0x40 | 0x4 },
	};
	s32 id = size ? sys(119, (u32)t, 2, 0, 0) : sys(119, (u32)&t[1], 1, 0, 0);
	for (int i = 0; id != 0 && sys(118, (u32)id, 0, 0, 0) >= 0 && i < 10000000; i++) {
	}
	return id != 0;
}

static int wait_end(u32 before)
{
	for (int i = 0; i < 20000000 && rpc_ends == before; i++) {
	}
	return rpc_ends != before;
}

// A bind and a call to the IOP kernel's test server "HIKA", the way the SDK
// client does them: the reply comes back as RPC_END.
static u32 send_data[4] __attribute__((aligned(64))) = { 10, 20, 30, 0x48494B40 };
static u32 recv_data[4] __attribute__((aligned(64)));
static void test_rpc(u32 iopbuf)
{
	u32 w[14] = { 0 };
	w[4] = 7;           // rec_id
	w[5] = 0;           // pkt_addr
	w[6] = 1;           // rpc_id
	w[7] = 0x00123450;  // client (only echoed back)
	w[8] = 0x48494B41;  // server id "HIKA"
	u32 n = rpc_ends;
	sif_send_words(iopbuf, SIF_CMD_RPC_BIND, w, 9, 0, 0, 0);
	check(wait_end(n) && rpc_end[8] == SIF_CMD_RPC_BIND && rpc_end[7] == 0x00123450 && rpc_end[9] != 0 && rpc_end[10] != 0,
	      "RPC bind: RPC_END with server and buffer");
	u32 server = rpc_end[9], buf = rpc_end[10];

	w[8] = 0x4B4B4B4B;  // unknown id: server 0, so the client retries
	n = rpc_ends;
	sif_send_words(iopbuf, SIF_CMD_RPC_BIND, w, 9, 0, 0, 0);
	check(wait_end(n) && rpc_end[9] == 0, "RPC bind to an unknown server: server 0");

	for (int i = 0; i < 4; i++)
		((volatile u32 *)UNCACHED(recv_data))[i] = 0;
	w[6] = 2;
	w[8] = 1;                    // function number
	w[9] = sizeof(send_data);    // send size
	w[10] = (u32)recv_data;      // EE receive buffer
	w[11] = sizeof(recv_data);   // receive size
	w[12] = 1;                   // rmode 1: the client waits for RPC_END
	w[13] = server;
	n = rpc_ends;
	sif_send_words(iopbuf, SIF_CMD_RPC_CALL, w, 14, UNCACHED(send_data), buf, sizeof(send_data));
	volatile u32 *r = (volatile u32 *)UNCACHED(recv_data);
	check(wait_end(n) && rpc_end[8] == SIF_CMD_RPC_CALL && r[0] == 11 && r[1] == 21 && r[2] == 31 && r[3] == 0x48494B41,
	      "RPC call: data to the IOP server and its result back");

	// RDATA (SifRpcGetOtherData): read the server's buffer on the IOP.
	for (int i = 0; i < 4; i++)
		r[i] = 0;
	u32 d[11] = { 0 };
	d[4] = 7;
	d[6] = 5;
	d[7] = 0x00ABC000;       // receive record (only echoed back)
	d[8] = buf;              // IOP source
	d[9] = (u32)recv_data;   // EE destination
	d[10] = 16;
	n = rpc_ends;
	sif_send_words(iopbuf, SIF_CMD_RPC_RDATA, d, 11, 0, 0, 0);
	check(wait_end(n) && rpc_end[8] == SIF_CMD_RPC_RDATA && r[0] == 11 && r[3] == 0x48494B41,
	      "RPC RDATA: IOP memory sent back with RPC_END");
}

// A server registered by an IOP module (rom0:TESTIRX) through the kernel's
// sifcmd library, as game drivers do.
static u32 rm_pkt[16] __attribute__((aligned(64)));
static u32 htst_send[4] __attribute__((aligned(64))) = { 1, 2, 3, 4 };
static u32 htst_recv[4] __attribute__((aligned(64)));
static u32 user_data[4] __attribute__((aligned(64)));
static void test_module_rpc(u32 iopbuf)
{
	u32 w[14] = { 0 };
	w[4] = 7;
	w[6] = 10;
	w[7] = 0x00222220;
	w[8] = 0x48545354; // "HTST"
	u32 server = 0, buf = 0;
	for (int tries = 0; tries < 200 && !server; tries++) { // the module may still be starting
		for (volatile int i = 0; tries && i < 100000; i++) {
		}
		u32 n = rpc_ends;
		sif_send_words(iopbuf, SIF_CMD_RPC_BIND, w, 9, 0, 0, 0);
		if (wait_end(n)) {
			server = rpc_end[9];
			buf = rpc_end[10];
		}
	}
	check(server != 0, "RPC bind to a module's server (TESTIRX \"HTST\")");
	if (!server)
		return;

	volatile u32 *r = (volatile u32 *)UNCACHED(htst_recv);
	for (int i = 0; i < 4; i++)
		r[i] = 0;
	w[6] = 11;
	w[8] = 1;
	w[9] = 16;
	w[10] = (u32)htst_recv;
	w[11] = 16;
	w[12] = 1;
	w[13] = server;
	u32 n = rpc_ends;
	sif_send_words(iopbuf, SIF_CMD_RPC_CALL, w, 14, UNCACHED(htst_send), buf, 16);
	check(wait_end(n) && r[0] == 4 && r[1] == 3 && r[2] == 2 && r[3] == 1, "module server call (sceSifRpcLoop)");

	// rmode 0: no RPC_END; the result and a finished packet (rec_id 0) are
	// written straight into our packet at pkt_addr.
	volatile u32 *pk = (volatile u32 *)UNCACHED(rm_pkt);
	for (int i = 0; i < 16; i++)
		pk[i] = 0xFFFFFFFF;
	for (int i = 0; i < 4; i++)
		r[i] = 0;
	w[5] = (u32)rm_pkt;
	w[6] = 12;
	w[12] = 0;
	n = rpc_ends;
	sif_send_words(iopbuf, SIF_CMD_RPC_CALL, w, 14, UNCACHED(htst_send), buf, 16);
	for (int i = 0; i < 20000000 && pk[4] != 0; i++) {
	}
	check(pk[4] == 0 && pk[6] == 0 && pk[2] == SIF_CMD_RPC_END && r[0] == 4 && r[3] == 1 && rpc_ends == n,
	      "rmode 0 call: reply written into the EE's packet, no RPC_END");
	w[5] = 0;
	w[12] = 1;

	// Function 2: the module sends us a user command with extra data.
	volatile u32 *ud = (volatile u32 *)UNCACHED(user_data);
	for (int i = 0; i < 4; i++)
		ud[i] = 0;
	((volatile u32 *)UNCACHED(htst_send))[0] = (u32)user_data;
	w[6] = 13;
	w[8] = 2;
	u32 u = user_cmds;
	n = rpc_ends;
	sif_send_words(iopbuf, SIF_CMD_RPC_CALL, w, 14, UNCACHED(htst_send), buf, 16);
	wait_end(n);
	for (int i = 0; i < 20000000 && user_cmds == u; i++) {
	}
	check(user_cmds != u && user_cmd[2] == 0x12 && user_cmd[4] == 0x600DC0DE &&
	          ud[0] == 0x11111111 && ud[3] == 0x44444444 && r[0] == 1,
	      "module sceSifSendCmd: user command 0x12 + extra data to the EE");
	if (user_cmds == u || user_cmd[2] != 0x12 || ud[0] != 0x11111111 || r[0] != 1) {
		print("    user commands %d, cid %x\n", user_cmds - u, user_cmd[2]);
		print("    data %x, result %x\n", ud[0], r[0]);
	}
	((volatile u32 *)UNCACHED(htst_send))[0] = 1;
}

// LOADFILE (0x80000006) function 0: load a module from a path, the way
// SifLoadModule does. Our own module rom0:TESTIRX: the IOP self-test loaded
// it already, so this copy starts, finds its library registered and unloads.
static u32 lf_packet[128] __attribute__((aligned(64)));
static u32 lf_result[4] __attribute__((aligned(64)));
static void test_loadfile(u32 iopbuf)
{
	u32 w[14] = { 0 };
	w[4] = 9;
	w[6] = 3;
	w[8] = 0x80000006;
	u32 n = rpc_ends;
	sif_send_words(iopbuf, SIF_CMD_RPC_BIND, w, 9, 0, 0, 0);
	if (!wait_end(n) || !rpc_end[9]) {
		check(0, "LOADFILE: bind");
		return;
	}
	u32 server = rpc_end[9], buf = rpc_end[10];
	volatile u32 *pk = (volatile u32 *)UNCACHED(lf_packet);
	volatile char *c = (volatile char *)pk;
	for (int i = 0; i < 128; i++)
		pk[i] = 0;
	const char *path = "rom0:TESTIRX";
	for (int i = 0; path[i]; i++)
		c[8 + i] = path[i];
	for (int i = 0; i < 4; i++)
		((volatile u32 *)UNCACHED(lf_result))[i] = 0xFFFFFFFF;
	w[6] = 4;
	w[8] = 0;                   // LF_F_MOD_LOAD
	w[9] = sizeof(lf_packet);
	w[10] = (u32)lf_result;
	w[11] = 8;
	w[12] = 1;
	w[13] = server;
	n = rpc_ends;
	sif_send_words(iopbuf, SIF_CMD_RPC_CALL, w, 14, UNCACHED(lf_packet), buf, sizeof(lf_packet));
	volatile s32 *r = (volatile s32 *)UNCACHED(lf_result);
	check(wait_end(n) && r[0] > 0 && (r[1] & 3) <= 1, "LOADFILE: rom0:TESTIRX loaded and started on the IOP");
}

// --- FILEIO (0x80000001): the EE's file calls ---------------------------------

static u32 fio_send[80] __attribute__((aligned(64)));
static u32 fio_recv[4] __attribute__((aligned(64)));
static u32 fio_rd[36] __attribute__((aligned(64)));  // unaligned-ends block
static u8 fio_data[256] __attribute__((aligned(64)));
static u8 fio_data2[256] __attribute__((aligned(64)));
static u32 fio_stat[16] __attribute__((aligned(64)));
static u32 fio_server, fio_buf;

static s32 fio_call(u32 iopbuf, u32 fno, u32 send_size)
{
	u32 w[14] = { 0 };
	w[4] = 9;
	w[6] = 4;
	w[8] = fno;
	w[9] = send_size;
	w[10] = (u32)fio_recv;
	w[11] = 4;
	w[12] = 1;
	w[13] = fio_server;
	((volatile s32 *)UNCACHED(fio_recv))[0] = 0x7EADBEEF;
	u32 n = rpc_ends;
	sif_send_words(iopbuf, SIF_CMD_RPC_CALL, w, 14, UNCACHED(fio_send), fio_buf, (send_size + 15) & ~15u);
	int ended = 0;
	for (int i = 0; i < 40 && !ended; i++) // the drive may still be detecting the disc
		ended = wait_end(n);
	if (!ended)
		return 0x7EADBEEF;
	return ((volatile s32 *)UNCACHED(fio_recv))[0];
}

static void fio_put_str(u32 word, const char *str)
{
	volatile char *c = (volatile char *)UNCACHED(fio_send) + word * 4;
	int i = 0;
	for (; str[i]; i++)
		c[i] = str[i];
	c[i] = 0;
}

// read(fd, ptr, size) and the copy of the unaligned ends the EE library
// does after the reply (16-byte form: buf1 at +16, buf2 at +32).
static s32 fio_read(u32 iopbuf, s32 fd, u8 *ptr, u32 size)
{
	volatile u32 *p = (volatile u32 *)UNCACHED(fio_send);
	p[0] = (u32)fd;
	p[1] = (u32)ptr;
	p[2] = size;
	p[3] = (u32)fio_rd;
	s32 r = fio_call(iopbuf, 2, 16);
	volatile u32 *rd = (volatile u32 *)UNCACHED(fio_rd);
	volatile u8 *b = (volatile u8 *)rd;
	for (u32 i = 0; i < rd[0] && i < 16; i++)
		((volatile u8 *)UNCACHED(rd[2]))[i] = b[16 + i];
	for (u32 i = 0; i < rd[1] && i < 16; i++)
		((volatile u8 *)UNCACHED(rd[3]))[i] = b[32 + i];
	return r;
}

static void test_fileio(u32 iopbuf)
{
	u32 w[9] = { 0 };
	w[4] = 9;
	w[6] = 3;
	w[8] = 0x80000001;
	u32 n = rpc_ends;
	sif_send_words(iopbuf, SIF_CMD_RPC_BIND, w, 9, 0, 0, 0);
	if (!wait_end(n) || !rpc_end[9]) {
		check(0, "FILEIO: bind");
		return;
	}
	fio_server = rpc_end[9];
	fio_buf = rpc_end[10];

	volatile u32 *p = (volatile u32 *)UNCACHED(fio_send);
	p[0] = 1;
	fio_put_str(1, "nodev:file");
	check(fio_call(iopbuf, 0, 4 + 256) == -19, "FILEIO: open on an unknown device: -ENODEV");

	const char *hello = "FILEIO: write to tty\n";
	u32 len = 0;
	while (hello[len])
		len++;
	p[0] = 1;  // stdout
	p[1] = 0;  // no data in EE memory
	p[2] = len;
	p[3] = len; // all bytes in the packet
	fio_put_str(4, hello);
	check(fio_call(iopbuf, 3, 16 + 32) == (s32)len, "FILEIO: write to file 1 (tty)");

	p[0] = 1;
	fio_put_str(1, "cdrom0:\\SYSTEM.CNF;1");
	s32 fd = fio_call(iopbuf, 0, 4 + 256);
	if (fd < 0) {
		print("  (no disc, open %d: FILEIO disc checks skipped)\n", fd, 0);
		return;
	}
	check(fd >= 2, "FILEIO: open cdrom0:\\SYSTEM.CNF;1");
	p[0] = (u32)fd;
	p[1] = 0;
	p[2] = 2;
	s32 size = fio_call(iopbuf, 4, 12); // lseek to the end
	p[0] = (u32)fd;
	p[1] = 0;
	p[2] = 0;
	s32 start = fio_call(iopbuf, 4, 12);
	check(size > 16 && size < 200 && start == 0, "FILEIO: lseek end / start");

	u8 *odd = fio_data + 3; // unaligned start: head, middle, tail
	for (int i = 0; i < 256; i++) {
		((volatile u8 *)UNCACHED(fio_data))[i] = 0xEE;
		((volatile u8 *)UNCACHED(fio_data2))[i] = 0xEE;
	}
	s32 r1 = fio_read(iopbuf, fd, odd, (u32)size);
	p[0] = (u32)fd;
	p[1] = 0;
	p[2] = 0;
	fio_call(iopbuf, 4, 12);
	s32 r2 = fio_read(iopbuf, fd, fio_data2, (u32)size);
	volatile u8 *a = (volatile u8 *)UNCACHED(odd), *b = (volatile u8 *)UNCACHED(fio_data2);
	int same = r1 == size && r2 == size;
	for (s32 i = 0; same && i < size; i++)
		same = a[i] == b[i];
	check(same && a[0] == 'B' && a[1] == 'O' && a[2] == 'O' && a[3] == 'T' && a[4] == '2' &&
	          a[size] == 0xEE && a[-1] == 0xEE,
	      "FILEIO: read SYSTEM.CNF;1 (\"BOOT2\"), unaligned and aligned buffers agree");

	p[0] = (u32)fio_stat;
	fio_put_str(1, "cdrom0:\\SYSTEM.CNF;1");
	s32 st = fio_call(iopbuf, 12, 4 + 256);
	check(st == 0 && ((volatile u32 *)UNCACHED(fio_stat))[2] == (u32)size, "FILEIO: getstat size");
	p[0] = (u32)fd;
	check(fio_call(iopbuf, 1, 4) == 0, "FILEIO: close");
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
	test_rpc(iopbuf);
	test_loadfile(iopbuf);
	test_module_rpc(iopbuf);
	test_fileio(iopbuf);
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
