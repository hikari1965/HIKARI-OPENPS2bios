// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS test module (rom0:TESTIRX): exercises the IRX loader.
// - start: prints its arguments (stdio import, relocated strings),
//   registers the library "hikatest" (loadcore import) and starts a thread
//   (thbase imports) that counts 5 x 1 ms delays.
// - hikatest function 4: add(a, b) + a value from the data section.
// - hikatest function 5: the thread's count.
// - hikatest function 6: how many times its VBlank handler ran (vblank
//   library import).
// - an RPC server "HTST" in its own thread, built on the kernel's sifcmd
//   library the way game modules (sound and pad drivers) build theirs:
//   function 1 reverses 4 words; function 2 sends a user command (0x12)
//   with 16 bytes of extra data to the EE address it was given; function 3
//   reports sceSifCheckInit and the VBlank count.
// If "hikatest" is already registered (a second load), the module does
// not stay resident.

typedef unsigned int u32;
typedef unsigned short u16;

typedef struct {
	u32 attr, option;
	void (*thread)(void *);
	u32 stacksize, priority;
} iop_thread_t;

typedef struct {
	u32 magic;
	void *next;
	u16 version, mode;
	char name[8] __attribute__((nonstring));
	void *fptrs[8];
} export_t;

int printf(const char *fmt, ...);
int RegisterLibraryEntries(export_t *e);
int CreateThread(iop_thread_t *t);
int StartThread(int id, void *arg);
int DelayThread(int usec);
int strcmp(const char *a, const char *b);
int sprintf(char *buf, const char *fmt, ...);
int GetThreadId(void);
int sceSifCheckInit(void);
unsigned int sceSifSendCmd(int cid, void *packet, int psize, void *src, void *dest, int size);
void sceSifInitRpc(int mode);
void sceSifRegisterRpc(void *sd, int sid, void *(*func)(int, void *, int), void *buf, void *cfunc, void *cbuf,
                       void *qd);
void sceSifSetRpcQueue(void *qd, int thread_id);
void sceSifRpcLoop(void *qd);
void WaitVblankStart(void);
int RegisterVblankHandler(int edge, int priority, int (*handler)(void *), void *arg);

struct irx_id {
	const char *name;
	u16 version;
} _irx_id = { "HIKARI_test_module", 0x0101 };

static int bias = 1000; // in .data: checks data relocation
static volatile int ticks;
static char message[64];

static int add(int a, int b)
{
	return a + b + bias;
}

static int get_ticks(void)
{
	return ticks;
}

static volatile int vb_ticks;

static int get_vb_ticks(void)
{
	return vb_ticks;
}

static int vb_handler(void *arg)
{
	(void)arg;
	vb_ticks++;
	return 1; // stay registered
}

// --- RPC server "HTST" -------------------------------------------------------

static u32 rpc_queue[6];   // SifRpcDataQueue_t
static u32 rpc_server[17]; // SifRpcServerData_t
static u32 rpc_buf[16] __attribute__((aligned(16)));
static u32 cmd_pkt[8] __attribute__((aligned(16)));
static u32 cmd_data[4] __attribute__((aligned(16))) = { 0x11111111, 0x22222222, 0x33333333, 0x44444444 };

static void *rpc_func(int fno, void *data, int size)
{
	u32 *w = data;
	(void)size;
	if (fno == 1) {
		u32 t = w[0];
		w[0] = w[3];
		w[3] = t;
		t = w[1];
		w[1] = w[2];
		w[2] = t;
	} else if (fno == 2) {
		cmd_pkt[4] = 0x600DC0DE;
		cmd_pkt[5] = (u32)vb_ticks;
		w[0] = sceSifSendCmd(0x12, cmd_pkt, 24, cmd_data, (void *)w[0], 16) != 0;
	} else if (fno == 3) {
		w[0] = (u32)sceSifCheckInit();
		w[1] = (u32)vb_ticks;
	}
	return data;
}

static void rpc_thread(void *arg)
{
	(void)arg;
	sceSifInitRpc(0);
	sceSifSetRpcQueue(rpc_queue, GetThreadId());
	sceSifRegisterRpc(rpc_server, 0x48545354, rpc_func, rpc_buf, 0, 0, rpc_queue); // "HTST"
	sceSifRpcLoop(rpc_queue);
}

static void *ret0(void)
{
	return 0;
}

static export_t exports = {
	0x41C00000, 0, 0x0101, 0, "hikatest",
	{ ret0, ret0, ret0, ret0, add, get_ticks, get_vb_ticks, 0 },
};

static void counter(void *arg)
{
	(void)arg;
	for (int i = 0; i < 5; i++) {
		DelayThread(1000);
		ticks++;
	}
}

int _start(int argc, char **argv)
{
	sprintf(message, "argc=%d argv[0]=%s argv[1]=%s", argc, argv[0], argc > 1 ? argv[1] : "-");
	printf("TESTIRX: started, %s\n", message);
	if (RegisterLibraryEntries(&exports) != 0) {
		printf("TESTIRX: hikatest already registered, not staying resident\n");
		return 1; // MODULE_NO_RESIDENT_END
	}
	if (argc > 1 && !strcmp(argv[1], "bias=0"))
		bias = 0;
	iop_thread_t t = { 0x02000000, 0, counter, 0x400, 30 };
	StartThread(CreateThread(&t), 0);
	RegisterVblankHandler(0, 64, vb_handler, 0);
	iop_thread_t r = { 0x02000000, 0, rpc_thread, 0x800, 32 };
	StartThread(CreateThread(&r), 0);
	return 0; // MODULE_RESIDENT_END
}
