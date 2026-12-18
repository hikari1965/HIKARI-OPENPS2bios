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
#include <hikari/iop_sif.h>
#include <hikari/iop_cdrom.h>
#include <hikari/iop_cdvdman.h>
#include <hikari/iop_kernel.h>
#include <hikari/libc.h>
#include <hikari/iop_printf.h>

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
	case 0x01: // sceCdReadClock: result, sceCdCLOCK
		out[0] = sceCdReadClock((cd_clock_t *)&out[1]);
		return out;
	case 0x03: // sceCdGetDiskType
		out[0] = sceCdGetDiskType();
		return out;
	case 0x04: // sceCdGetError
		out[0] = sceCdGetError();
		return out;
	case 0x05: // sceCdTrayReq: result, tray-opened flag
		out[0] = sceCdTrayReq((int)((u32 *)buf)[0], &out[1]);
		return out;
	case 0x0C: // sceCdStatus
		out[0] = sceCdStatus();
		return out;
	case 0x22: // sceCdMmode: set the media type; accept any
		out[0] = 1;
		return out;
	}
	log_call("S-command", fno, size);
	return out;
}

// sceCdSearchFile. Packet: sceCdlFILE (32 bytes), [attributes word],
// path[256], EE address for the result, [layer]. Sizes 0x124 (old), 0x128,
// 0x12C (dual-layer). The filled-in sceCdlFILE (+ the next word) goes back
// to the EE address; the reply word is 1 if found, 0 if not.
static void *srv_search(int fno, void *buf, int size)
{
	(void)fno;
	u8 *b = buf;
	int path_off = size == 0x124 ? 32 : 36;
	const char *path = (const char *)b + path_off;
	u32 eedest = *(u32 *)(b + path_off + 256);
	cd_file_t f;
	memset(out, 0, sizeof(out));
	int r = cd_find_file(path, &f);
	if (r == 0)
		cd_fill_lfile((cd_lfile_t *)b, &f, path);
	out[0] = r == 0;
	printf("CDVD: search %s -> %s (sector %u, %u bytes)\n", path, r == 0 ? "found" : "not found", r ? 0 : f.lsn,
	       r ? 0 : f.size);
	sif_dma_transfer_t t = { b, (void *)eedest, size == 0x124 ? 32 : 36, 0 };
	while (!sceSifSetDma(&t, 1))
		DelayThread(500);
	// (the SIF queue keeps order: this arrives before the RPC reply)
	return out;
}

// --- 0x80000595: N-commands --------------------------------------------------
// sceCdRead into EE memory (function 1). Packet: lsn, sectors, EE address,
// read mode (tries, spindle, sector size, pad), EE address for the
// unaligned ends, EE address for the read position, [decryption value].
// The EE buffer may start and end in the middle of a 64-byte cache line:
// those bytes (up to 63 at each end) are not DMA'd but sent in a small
// block (lengths, EE addresses, 64 + 64 bytes) that the EE library copies
// itself after the reply. Everything 64-byte aligned in between goes
// straight into EE memory by SIF DMA. The reply word is the byte count.

#define BOUNCE_SECTORS 16

extern int hb_cd_trace; // cdvdman.c

typedef struct {
	u32 b1len, b2len, b1dst, b2dst;
	u8 pbuf1[64], pbuf2[64];
} cd_ends_t;

static u8 *bounce; // BOUNCE_SECTORS * 2048 bytes, 64-byte aligned
static cd_ends_t ends ALIGNED(16);
static u32 readpos[4] ALIGNED(16);

static void dma_to_ee(const void *src, u32 ee, u32 size)
{
	sif_dma_transfer_t t = { (void *)src, (void *)ee, (int)size, 0 };
	int id;
	while (!(id = (int)sceSifSetDma(&t, 1)))
		DelayThread(200);
	while (sceSifDmaStat(id) >= 0)
		; // the buffer is reused next
}

// Copy n bytes starting at byte offset off of the data that begins at
// sector lsn.
static int read_bytes(u32 lsn, u32 off, u8 *dst, u32 n)
{
	u32 first = off / 2048, end = (off + n + 2047) / 2048;
	int r = cd_read_sectors(lsn + first, end - first, bounce);
	if (r == 0)
		memcpy(dst, bounce + off % 2048, n);
	return r;
}

static void *ncmd_read_ee(const u32 *w)
{
	u32 lsn = w[0], sectors = w[1], paddr = w[2] & 0x1FFFFFFFu;
	u8 pattern = ((const u8 *)w)[14];
	u32 total = sectors * 2048;
	u32 psize = (paddr & 0x3F) ? 0x40 - (paddr & 0x3F) : 0;
	u32 saddr = (paddr + total) & ~0x3Fu;
	u32 bsize = saddr - (paddr + psize);
	u32 ssize = paddr + total - saddr;
	u32 done = 0;
	int r = 0;
	if (pattern)
		printf("CDVD: read with sector size pattern %d: only 2048 written yet\n", pattern);
	memset(&ends, 0, sizeof(ends));
	if (psize)
		r = read_bytes(lsn, 0, ends.pbuf1, psize);
	if (r == 0)
		done = psize;
	while (r == 0 && done < psize + bsize) {
		u32 off = done % 2048;
		u32 len = (BOUNCE_SECTORS * 2048 - off) & ~0x3Fu;
		if (len > psize + bsize - done)
			len = psize + bsize - done;
		u32 n = (off + len + 2047) / 2048;
		r = cd_read_sectors(lsn + done / 2048, n, bounce);
		if (r)
			break;
		u8 *src = bounce + off;
		if (off & 15) { // the SIF DMA source must be 16-byte aligned
			memmove(bounce, src, len);
			src = bounce;
		}
		dma_to_ee(src, paddr + done, len);
		done += len;
	}
	if (r == 0 && ssize) {
		r = read_bytes(lsn, done, ends.pbuf2, ssize);
		if (r == 0)
			done += ssize;
	}
	ends.b1len = r == 0 ? psize : 0;
	ends.b2len = r == 0 ? ssize : 0;
	ends.b1dst = paddr;
	ends.b2dst = saddr;
	readpos[0] = done;
	if (w[4])
		dma_to_ee(&ends, w[4], sizeof(ends));
	if (w[5])
		dma_to_ee(readpos, w[5], 16);
	if (r)
		printf("CDVD: read %u sectors at %u to EE %p failed after %u bytes\n", sectors, lsn, (void *)paddr, done);
	else if (hb_cd_trace)
		printf("CDVD: read %u sectors at %u to EE %p done\n", sectors, lsn, (void *)paddr);
	out[0] = done;
	return out;
}

static void *srv_ncmd(int fno, void *buf, int size)
{
	memset(out, 0, sizeof(out));
	switch (fno) {
	case 0x01: // sceCdRead into EE memory
		return ncmd_read_ee(buf);
	case 0x05: // sceCdSeek
	case 0x06: // sceCdStandby
	case 0x07: // sceCdStop
	case 0x08: // sceCdPause
		out[0] = 1;
		return out;
	case 0x0E: // sceCdDiskReady
		out[0] = cd_drive_ready() ? 2 : 6;
		return out;
	}
	log_call("N-command", fno, size);
	return out;
}

void cdvd_init(void)
{
	bounce = AllocSysMemory(ALLOC_LAST, BOUNCE_SECTORS * 2048, 0);
	sif_rpc_queue_t *q = hb_rpc_queue(10);
	hb_rpc_register(q, 0x80000592u, srv_init, init_buf);
	hb_rpc_register(q, 0x8000059Au, srv_diskready, ready_buf);
	hb_rpc_register(q, 0x8000059Cu, srv_diskready, ready_buf);
	hb_rpc_register(q, 0x80000593u, srv_scmd, scmd_buf);
	hb_rpc_register(q, 0x80000597u, srv_search, search_buf);
	hb_rpc_register(q, 0x80000595u, srv_ncmd, ncmd_buf);
}
