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
// Modules in our own ROM (rom0:) are loaded, linked and started for real
// (src/iop/loadcore.c). Other devices (cdrom0:) need IOP disc reads, which
// come next: those loads are still only recorded and reported as loaded
// and resident, so a game's trace shows its whole module list.

#include <hikari/iop.h>
#include <hikari/iop_loadcore.h>
#include <hikari/iop_printf.h>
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
		if (!strncmp(path, "rom0:", 5)) {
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
		iop_puts(" (not loaded: IOP disc reads not written yet)\n");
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

void loadfile_init(void)
{
	rpc_register(0x80000006u, srv_loadfile, lf_buf, 0);
}
