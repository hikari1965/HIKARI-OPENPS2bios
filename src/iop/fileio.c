// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - FILEIO server (SIF RPC 0x80000001): the EE's file calls
// (open, close, read, write, lseek, ioctl, remove, mkdir, rmdir, dopen,
// dclose, dread, getstat, chstat, format) on top of ioman.
//
// Sources (behaviour only, no code copied): ps2sdk common/include/
// fileio-common.h (function numbers, packet layouts), iop/fs/fileio and
// ee/kernel/src/fileio.c (how a read is split: the EE buffer's unaligned
// start and end are not DMA'd but sent in a small block that the EE copies
// itself; dread/getstat results are DMA'd to the EE address in the packet).
//
// The unaligned-read block comes in two sizes. The FILEIO of the early
// boot ROMs (and ps2sdk's EE library) uses 16-byte alignment and a 48-byte
// block (4 words + 16 + 16 bytes); the newer FILEIO in the update images
// games ship (IOPRP) uses 64-byte alignment and a 144-byte block (4 words +
// 64 + 64). HIKARI uses the newer form after the EE rebooted the IOP with
// an update image (the program was built for it), the older one otherwise.

#include <hikari/iop.h>
#include <hikari/iop_ioman.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_printf.h>
#include <hikari/iop_sif.h>
#include <hikari/libc.h>

#define XFER_SIZE (16 * 1024)

extern int hb_iop_updated; // sifcmd.c

static u32 in_buf[0x112] ALIGNED(16);
static s32 out[4] ALIGNED(16);
static u32 tmp[80] ALIGNED(16); // io_dirent_t (300 bytes) / io_stat_t
static u8 *xfer;                 // XFER_SIZE bytes

static struct {
	u32 size1, size2, dest1, dest2;
	u8 buf1[64], buf2[64];
} rd ALIGNED(16);

int hb_fileio_trace = 1;

static void dma_to_ee(const void *src, u32 ee, u32 size)
{
	sif_dma_transfer_t t = { (void *)src, (void *)ee, (int)size, 0 };
	int id;
	while (!(id = (int)sceSifSetDma(&t, 1)))
		DelayThread(200);
	while (sceSifDmaStat(id) >= 0)
		;
}

// Read size bytes of file fd to EE address ptr.
static int fio_read(int fd, u32 ptr, int size, u32 rd_ee)
{
	u32 align = hb_iop_updated ? 64 : 16;
	u32 head, mid, tail, tail_at;
	if ((u32)size >= align) {
		head = (ptr & (align - 1)) ? align - (ptr & (align - 1)) : 0;
		tail_at = (ptr + (u32)size) & ~(align - 1);
		mid = tail_at - (ptr + head);
		tail = ptr + (u32)size - tail_at;
	} else {
		head = (u32)size;
		mid = tail = tail_at = 0;
	}
	int total = 0, r;
	u32 got_head = 0, got_tail = 0;
	memset(&rd, 0, sizeof(rd));
	if (head) {
		r = io_read(fd, rd.buf1, (int)head);
		got_head = r > 0 ? (u32)r : 0;
		total = (int)got_head;
		if (r != (int)head)
			goto done;
	}
	for (u32 off = 0; off < mid;) {
		u32 n = mid - off > XFER_SIZE ? XFER_SIZE : mid - off;
		r = io_read(fd, xfer, (int)n);
		if (r > 0) {
			dma_to_ee(xfer, ptr + head + off, ((u32)r + 15) & ~15u);
			total += r;
		}
		if (r != (int)n)
			goto done;
		off += n;
	}
	if (tail) {
		r = io_read(fd, hb_iop_updated ? rd.buf2 : rd.buf1 + 16, (int)tail);
		got_tail = r > 0 ? (u32)r : 0;
		total += (int)got_tail;
	}
done:
	rd.size1 = got_head;
	rd.size2 = got_tail;
	rd.dest1 = ptr;
	rd.dest2 = tail_at;
	if (rd_ee)
		dma_to_ee(&rd, rd_ee, hb_iop_updated ? 144 : 48);
	return total;
}

// Write: the first `mis` bytes come in the packet, the rest is fetched from
// EE memory.
static int fio_write(u32 *w)
{
	int fd = (int)w[0];
	u32 ptr = w[1], size = w[2], mis = w[3];
	int total = 0;
	if (mis) {
		int r = io_write(fd, &w[4], (int)mis);
		if (r != (int)mis)
			return r > 0 ? r : total;
		total += r;
	}
	for (u32 off = mis; off < size;) {
		u32 n = size - off > XFER_SIZE ? XFER_SIZE : size - off;
		sif_rpc_receive_t rcv;
		sceSifGetOtherData(&rcv, (void *)(ptr + off), xfer, (int)n, 0);
		int r = io_write(fd, xfer, (int)n);
		if (r != (int)n)
			return total + (r > 0 ? r : 0);
		total += r;
		off += n;
	}
	return total;
}

static void *srv_fileio(int fno, void *buf, int size)
{
	(void)size;
	u32 *w = buf;
	const char *name = (const char *)&w[1];
	int r;
	memset(out, 0, sizeof(out));
	switch (fno) {
	case 0: // open: mode, name
		r = io_open(name, (int)w[0]);
		if (hb_fileio_trace)
			printf("FILEIO: open %s mode %x -> %d\n", name, w[0], r);
		break;
	case 1: r = io_close((int)w[0]); break;
	case 2: // read: fd, EE address, size, EE address of the unaligned-ends block
		r = fio_read((int)w[0], w[1], (int)w[2], w[3]);
		break;
	case 3: r = fio_write(w); break;
	case 4: r = io_lseek((int)w[0], (int)w[1], (int)w[2]); break;
	case 5: r = io_ioctl((int)w[0], (int)w[1], &w[2]); break;
	case 6: r = io_remove((const char *)w); break;
	case 7: r = io_mkdir((const char *)w); break;
	case 8: r = io_rmdir((const char *)w); break;
	case 9: r = io_dopen((const char *)w, 0); break;
	case 10: r = io_dclose((int)w[0]); break;
	case 11: // dread: fd, EE address of an io_dirent_t
		r = io_dread((int)w[0], (io_dirent_t *)tmp);
		if (r >= 0)
			dma_to_ee(tmp, w[1], 304);
		break;
	case 12: // getstat: EE address of an io_stat_t, name
		r = io_getstat(name, (io_stat_t *)tmp);
		if (hb_fileio_trace)
			printf("FILEIO: getstat %s -> %d\n", name, r);
		if (r >= 0)
			dma_to_ee(tmp, w[0], 48);
		break;
	case 13: // chstat: mask, io_stat_t (40 bytes), name
		r = io_chstat((const char *)&w[11], (io_stat_t *)&w[1], w[0]);
		break;
	case 14: r = io_format((const char *)w); break;
	case 0xFF:
		// Asked once at start-up (4 bytes in, 4 out). Answering "2420" (as
		// LOADFILE does) makes Silent Hill 2 send a newer 0x418-byte open
		// packet we do not know yet, after which it stops; answering -1 it
		// skips FILEIO and goes on (pads, movie). Kept at -1 (2026-12-13).
		r = -1;
		break;
	default:
		printf("FILEIO: function %d not written yet\n", fno);
		r = -1;
	}
	out[0] = r;
	return out;
}

void fileio_init(void)
{
	xfer = AllocSysMemory(ALLOC_LAST, XFER_SIZE, 0);
	hb_rpc_register(hb_rpc_queue(14), 0x80000001u, srv_fileio, in_buf);
}
