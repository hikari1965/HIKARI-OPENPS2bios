// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS test module (rom0:TESTIRX): exercises the IRX loader.
// - start: prints its arguments (stdio import, relocated strings),
//   registers the library "hikatest" (loadcore import) and starts a thread
//   (thbase imports) that counts 5 x 1 ms delays.
// - hikatest function 4: add(a, b) + a value from the data section.
// - hikatest function 5: the thread's count.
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

static void *ret0(void)
{
	return 0;
}

static export_t exports = {
	0x41C00000, 0, 0x0101, 0, "hikatest",
	{ ret0, ret0, ret0, ret0, add, get_ticks, 0, 0 },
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
	return 0; // MODULE_RESIDENT_END
}
