// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - CD/DVD RPC servers built into the IOP kernel, answering the
// EE's CD/DVD library (sceCdInit, sceCdDiskReady, sceCdSearchFile,
// sceCdRead, ...).
//
// Sources (behaviour only, no code copied): ps2sdk common/include/
// libcdvd-rpc.h for the packet layouts, iop/cdvd/cdvdfsv (an open
// reimplementation) for which server id answers what.
//
// Server ids:
//   0x80000592  init            -> { 1, server version, driver version, 0 }
//   0x8000059A  disk ready      -> { 2 = ready }  (also 0x8000059C)
//   0x80000593  S-commands      (clock, disc type, status, ...)
//   0x80000597  file search     (ISO 9660 path -> sector and size)
//   0x80000595  N-commands      (sector reads into EE memory, ...)
//
// Step by step: every function the game asks for and we do not know yet is
// logged, so the Silent Hill 2 trace shows what to add next.

#include <hikari/iop.h>
#include <hikari/iop_hw.h>
#include <hikari/libc.h>

#define CDVDFSV_VERSION 0x0101
#define CDVDMAN_VERSION 0x0101

static u32 out[64] ALIGNED(16); // replies (all servers run one at a time)

static void log_call(const char *server, int fno, int size)
{
	iop_puts("CDVD: ");
	iop_puts(server);
	iop_puts(" function ");
	iop_puthex((u32)fno);
	iop_puts(" size ");
	iop_puthex((u32)size);
	iop_putc('\n');
}

// --- 0x80000592: init -------------------------------------------------------

static u32 init_buf[4] ALIGNED(16);

static void *srv_init(int fno, void *buf, int size)
{
	(void)fno;
	(void)size;
	iop_puts("CDVD: init, mode ");
	iop_puthex(((u32 *)buf)[0]);
	iop_putc('\n');
	out[0] = 1;
	out[1] = CDVDFSV_VERSION;
	out[2] = CDVDMAN_VERSION;
	out[3] = 0;
	return out;
}

// --- 0x8000059A / 0x8000059C: disk ready ------------------------------------

static u32 ready_buf[4] ALIGNED(16);

static void *srv_diskready(int fno, void *buf, int size)
{
	(void)fno;
	(void)buf;
	(void)size;
	out[0] = 2; // SCECdComplete: the drive is ready
	return out;
}

// --- not written yet: log and answer 0 --------------------------------------

static u32 scmd_buf[64] ALIGNED(16);
static u32 search_buf[80] ALIGNED(16);
static u32 ncmd_buf[64] ALIGNED(16);

static void *srv_scmd(int fno, void *buf, int size)
{
	(void)buf;
	memset(out, 0, sizeof(out));
	switch (fno) {
	case 0x22: // sceCdMmode: set the media type; accept any
		out[0] = 1;
		return out;
	}
	log_call("S-command", fno, size);
	return out;
}

static void *srv_search(int fno, void *buf, int size)
{
	log_call("search file", fno, size);
	iop_puts("CDVD:   path ");
	// file record (32 bytes), then the path; larger packets have an
	// attribute word before the path
	iop_puts((const char *)buf + (size == 0x124 ? 32 : 36));
	iop_putc('\n');
	memset(out, 0, sizeof(out));
	return out;
}

static void *srv_ncmd(int fno, void *buf, int size)
{
	(void)buf;
	log_call("N-command", fno, size);
	memset(out, 0, sizeof(out));
	return out;
}

void cdvd_init(void)
{
	rpc_register(0x80000592u, srv_init, init_buf, 0);
	rpc_register(0x8000059Au, srv_diskready, ready_buf, 0);
	rpc_register(0x8000059Cu, srv_diskready, ready_buf, 0);
	rpc_register(0x80000593u, srv_scmd, scmd_buf, 0);
	rpc_register(0x80000597u, srv_search, search_buf, 0);
	rpc_register(0x80000595u, srv_ncmd, ncmd_buf, 0);
}
