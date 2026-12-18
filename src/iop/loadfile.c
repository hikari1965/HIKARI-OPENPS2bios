// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - LOADFILE RPC server (0x80000006): the EE asks the IOP to load
// modules (SifLoadModule) and programs.
//
// Sources (behaviour only, no code copied): ps2sdk common/include/
// loadfile-common.h (function numbers, packet layout) and
// ee/kernel/src/loadfile.c (what the EE reads back).
//
// Packet (512 bytes): result/argument length, module result, path[252],
// arguments[252]. The EE reads back the first 8 bytes: the module id (or a
// negative error) and the module's start result.
//
// Modules in our own ROM (rom0:) and on the disc (cdrom0:, since 0.9) are
// loaded, linked and started for real (src/iop/loadcore.c, cdrom.c).
// Other devices (host:, mc0: ...) are not supported yet: those loads are
// only recorded and reported as loaded and resident, so a trace shows the
// whole module list.

#include <hikari/iop.h>
#include <hikari/iop_loadcore.h>
#include <hikari/iop_printf.h>
#include <hikari/iop_sif.h>
#include <hikari/iop_cdrom.h>
#include <hikari/iop_ioman.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_hw.h>
#include <hikari/libc.h>

#define LF_F_MOD_LOAD 0
#define LF_F_MG_MOD_LOAD 4
#define LF_F_MOD_BUF_LOAD 6
#define LF_F_GET_VERSION 0xFF

static u32 lf_buf[128] ALIGNED(16); // 512 bytes: one request
static s32 lf_out[4] ALIGNED(16);
static s32 next_id = 2;

static void *srv_loadfile(int fno, void *buf, int size)
{
	const char *path = (const char *)buf + 8;
	(void)size;
	memset(lf_out, 0, sizeof(lf_out));
	switch (fno) {
	case LF_F_MOD_LOAD:
	case LF_F_MG_MOD_LOAD:
		if (!strncmp(path, "rom0:", 5) || !strncmp(path, "cdrom0:", 7)) {
			const s32 *w = buf;
			int arglen = w[0] > 0 && w[0] <= 252 ? w[0] : 0;
			int r = 0;
			lf_out[0] = hb_load_start_module(path, (const char *)buf + 8 + 252, arglen, &r);
			lf_out[1] = r;
			return lf_out;
		}
		iop_puts("LOADFILE: load module ");
		iop_puts(path);
		iop_puts(" -> id ");
		iop_puthex((u32)next_id);
		iop_puts(" (not loaded: device not supported yet)\n");
		lf_out[0] = next_id++; // module id
		lf_out[1] = 0;         // start result: resident
		return lf_out;
	case LF_F_GET_VERSION:
		// The SDK release as four ASCII digits, read as a little-endian word
		// ("3100" = SDK 3.1.0 in the open LOADFILE). Games compare it as a
		// number: Silent Hill 2 refuses every module load with "3100"
		// (0x30303133 is less than its own "2420", 0x30323432) and with no
		// answer at all, and loads them with "2420", the SDK release of the
		// LOADFILE in its own IOPRP242 image (found 2026-12-12).
		lf_out[0] = '2' | '4' << 8 | '2' << 16 | '0' << 24;
		return lf_out;
	}
	iop_puts("LOADFILE: function ");
	iop_puthex((u32)fno);
	iop_puts(" not written yet\n");
	lf_out[0] = -1;
	return lf_out;
}

// --- IOP heap server (0x80000003): the EE allocates IOP memory ------------------
// Sources (behaviour only): ps2sdk ee/kernel/src/iopheap.c and
// common/include/iopheap-common.h. Function 1: allocate (size -> IOP
// address, 0 if none), 2: free (address -> result), 3: load a file into
// IOP memory (address + path[252] -> 0 or an error).

static u32 heap_buf[64] ALIGNED(16);
static s32 heap_out[4] ALIGNED(16);

static void *srv_heap(int fno, void *buf, int size)
{
	(void)size;
	u32 *w = buf;
	memset(heap_out, 0, sizeof(heap_out));
	switch (fno) {
	case 1:
		heap_out[0] = (s32)iop_phys(AllocSysMemory(ALLOC_FIRST, (int)w[0], 0));
		printf("IOPHEAP: alloc %u bytes -> %p\n", w[0], (void *)heap_out[0]);
		break;
	case 2:
		heap_out[0] = FreeSysMemory((void *)w[0]);
		break;
	case 3: { // load a file (any device) into IOP memory
		const char *path = (const char *)&w[1];
		int fd = io_open(path, IO_O_RDONLY);
		if (fd < 0) {
			heap_out[0] = -1;
			break;
		}
		int fsize = io_lseek(fd, 0, 2);
		io_lseek(fd, 0, 0);
		int r = io_read(fd, (void *)(w[0] & 0x1FFFFFu), fsize);
		io_close(fd);
		printf("IOPHEAP: %s (%d bytes) loaded at %p\n", path, r, (void *)w[0]);
		heap_out[0] = r == fsize ? 0 : -1;
		break;
	}
	default:
		printf("IOPHEAP: function %d not written yet\n", fno);
		heap_out[0] = -1;
	}
	return heap_out;
}

void loadfile_init(void)
{
	// Its own thread: module start-up code runs in it and may block.
	sif_rpc_queue_t *q = hb_rpc_queue(12);
	hb_rpc_register(q, 0x80000006u, srv_loadfile, lf_buf);
	hb_rpc_register(q, 0x80000003u, srv_heap, heap_buf);
}
