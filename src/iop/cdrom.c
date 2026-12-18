// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP disc access: sector reads from the CD/DVD drive and an
// ISO 9660 file lookup, so the IOP can load cdrom0: modules itself.
//
// Sources (behaviour only, no code copied): ps2tek (CDVD registers at
// 0x1F402000, N-commands, IOP DMA channel 3); PCSX2's CDVD.cpp and
// Ps1CD.cpp (what the emulated drive expects: 11 parameter bytes for a
// read - sector, count, retries, spindle, mode - written one by one to
// 0x1F402005, the command to 0x1F402004; "ready" bit 0x40, "error" bit
// 0x01 in 0x1F402005, the error code in 0x1F402006, interrupt reasons in
// 0x1F402008 (bit 0 = command complete; write 1s to clear), IRQ 2 when a
// command ends; S-commands: parameters to 0x1F402017, command to
// 0x1F402016, result bytes from 0x1F402018; data through DMA 3 started as
// 0x41000200 with the block count in BCR's upper half, one 2048-byte
// sector taking 2048 / (block size * 4) blocks); ECMA-119 (ISO 9660)
// for the volume descriptor and directory records. Our own code.

#include <hikari/iop.h>
#include <hikari/iop_hw.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_printf.h>
#include <hikari/iop_cdrom.h>
#include <hikari/iop_cdvdman.h>
#include <hikari/libc.h>

#define CDVD_NCMD 0xBF402004u
#define CDVD_NREADY 0xBF402005u // read: drive state; write: N parameter
#define CDVD_ERROR 0xBF402006u
#define CDVD_ISTAT 0xBF402008u
#define CDVD_STATUS 0xBF40200Au
#define CDVD_TYPE 0xBF40200Fu
#define CDVD_SCMD 0xBF402016u
#define CDVD_SREADY 0xBF402017u // read: 0x40 = no result bytes left, 0x80 = busy; write: S parameter
#define CDVD_SRESULT 0xBF402018u
#define REG8(a) (*(volatile u8 *)(a))

#define READY_BIT 0x40
#define BUSY_BIT 0x80
#define ERROR_BIT 0x01
#define ISTAT_DONE 0x01 // command complete (bit 0)

#define N_READ 0x06

#define DMA3_MADR 0xBF8010B0u
#define DMA3_BCR 0xBF8010B4u
#define DMA3_CHCR 0xBF8010B8u
#define DPCR 0xBF8010F0u
#define BLOCK_WORDS 32 // DMA block: 128 bytes, 16 per sector

#define IRQ_CDVD 2

static int drive_lock; // serialises our own (synchronous) readers
static int drive_ef;   // bit 0: the last command finished
static volatile int busy;
static volatile int last_error;
static volatile u32 read_buf;
static void (*done_cb)(int reason);
static u32 done_cb_gp;
static int done_reason;

// IRQ 2: the drive finished a command (or the tray moved). Runs the
// caller's callback (cdvdman's sceCdCallback) in interrupt context.
static int cdvd_interrupt(void *arg)
{
	(void)arg;
	u8 st = REG8(CDVD_ISTAT);
	REG8(CDVD_ISTAT) = st;
	if ((st & ISTAT_DONE) && busy) {
		int err = 0;
		if (REG8(CDVD_NREADY) & ERROR_BIT) {
			err = REG8(CDVD_ERROR);
			if (!err)
				err = 0xFF;
		}
		last_error = err;
		busy = 0;
		iSetEventFlag(drive_ef, 1);
		if (done_cb && done_reason)
			iop_call_gp((void *)done_cb, (u32)done_reason, 0, done_cb_gp);
	}
	return 1;
}

int cd_drive_ready(void)
{
	u8 r = REG8(CDVD_NREADY);
	return (r & READY_BIT) && !(r & BUSY_BIT) && !busy;
}

// Start reading n sectors (2048 bytes) from lsn into buf; returns 0 if the
// drive is busy. reason: passed to the completion callback (0 = none).
int cd_start_read(u32 lsn, u32 n, void *buf, int reason)
{
	if (((u32)buf & 3) || !n || n > 4095)
		return 0;
	u32 s = intr_save();
	if (busy || !(REG8(CDVD_NREADY) & READY_BIT)) {
		intr_restore(s);
		return 0;
	}
	busy = 1;
	last_error = 0;
	done_reason = reason;
	read_buf = (u32)buf;
	ClearEventFlag(drive_ef, ~1u);
	REG8(CDVD_ISTAT) = REG8(CDVD_ISTAT); // forget old reasons
	(void)REG8(CDVD_ERROR);

	REG32(DPCR) |= 0x8000u; // DMA channel 3 on
	REG32(DMA3_CHCR) = 0;
	REG32(DMA3_MADR) = (u32)buf & 0xFFFFFFu;
	REG32(DMA3_BCR) = (n * (2048 / (BLOCK_WORDS * 4))) << 16 | BLOCK_WORDS;
	REG32(DMA3_CHCR) = 0x41000200u; // to memory, block slices, start

	u8 p[11] = { (u8)lsn, (u8)(lsn >> 8), (u8)(lsn >> 16), (u8)(lsn >> 24),
	             (u8)n, (u8)(n >> 8), (u8)(n >> 16), (u8)(n >> 24),
	             0,   // retries: drive default
	             0,   // spindle: drive default (fastest)
	             0 }; // 2048-byte sectors
	for (int i = 0; i < 11; i++)
		REG8(CDVD_NREADY) = p[i];
	REG8(CDVD_NCMD) = N_READ;
	intr_restore(s);
	return 1;
}

int cd_busy(void)
{
	return busy;
}

int cd_last_error(void)
{
	return last_error;
}

// Bytes of the current (or last) read already in memory.
u32 cd_read_pos(void)
{
	return (REG32(DMA3_MADR) & 0xFFFFFFu) - (read_buf & 0xFFFFFFu);
}

void cd_wait(void)
{
	while (busy)
		WaitEventFlag(drive_ef, 1, WEF_OR, 0);
}

void cd_set_callback(void (*cb)(int reason), u32 gp)
{
	u32 s = intr_save();
	done_cb = cb;
	done_cb_gp = gp;
	intr_restore(s);
}

void (*cd_get_callback(void))(int)
{
	return done_cb;
}

// Stop waiting for a command that never finished.
static void cd_abort(void)
{
	u32 s = intr_save();
	REG32(DMA3_CHCR) = 0;
	busy = 0;
	intr_restore(s);
}

// One synchronous read: start (when the drive is free), wait up to ~10 s.
static int read_once(u32 lsn, u32 n, void *buf)
{
	int tries = 5000;
	while (!cd_start_read(lsn, n, buf, 0)) {
		if (--tries <= 0)
			return CD_ERR_NOT_READY;
		DelayThread(1000);
	}
	for (tries = 10000; busy; tries--) {
		if (tries <= 0) {
			cd_abort();
			return CD_ERR_TIMEOUT;
		}
		if (PollEventFlag(drive_ef, 1, WEF_OR, 0) != KE_OK)
			DelayThread(1000);
	}
	return last_error ? -last_error : 0;
}

int cd_read_sectors(u32 lsn, u32 n, void *buf)
{
	if (((u32)buf & 3) || !n)
		return CD_ERR_ARG;
	WaitSema(drive_lock);
	int r = 0;
	u8 *p = buf;
	while (n) {
		u32 chunk = n > 256 ? 256 : n;
		for (int attempt = 0; attempt < 3; attempt++) {
			r = read_once(lsn, chunk, p);
			if (r == 0)
				break;
		}
		if (r)
			break;
		lsn += chunk;
		n -= chunk;
		p += chunk * 2048;
	}
	SignalSema(drive_lock);
	if (r) {
		iop_puts("CDROM: read error ");
		iop_puthex((u32)-r);
		iop_puts(" at sector ");
		iop_puthex(lsn);
		iop_putc('\n');
	}
	return r;
}

// S-command (drive controller): parameters in, result bytes out.
int cd_scmd(u8 cmd, const u8 *in, int inlen, u8 *out, int outlen)
{
	WaitSema(drive_lock);
	for (int i = 0; i < 1000 && (REG8(CDVD_SREADY) & 0x80); i++)
		DelayThread(100);
	while (!(REG8(CDVD_SREADY) & 0x40)) // drain an old result
		(void)REG8(CDVD_SRESULT);
	for (int i = 0; i < inlen; i++)
		REG8(CDVD_SREADY) = in[i];
	REG8(CDVD_SCMD) = cmd;
	for (int i = 0; i < 1000 && (REG8(CDVD_SREADY) & 0x80); i++)
		DelayThread(100);
	int n = 0;
	while (n < outlen && !(REG8(CDVD_SREADY) & 0x40))
		out[n++] = REG8(CDVD_SRESULT);
	while (n < outlen)
		out[n++] = 0;
	SignalSema(drive_lock);
	return 1;
}

// --- ISO 9660 -------------------------------------------------------------------

static u8 sector[2048] ALIGNED(16);
static int fs_lock;
static u32 root_lsn, root_size;

static u32 le32(const u8 *p)
{
	return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24;
}

static int upper(int c)
{
	return c >= 'a' && c <= 'z' ? c - 32 : c;
}

// Does the directory record name (with its ";1" version) match the path
// component [name, name + len)?
static int name_match(const u8 *rec_name, int rec_len, const char *name, int len)
{
	int n = rec_len;
	for (int i = 0; i < rec_len; i++) {
		if (rec_name[i] == ';') {
			n = i;
			break;
		}
	}
	if (n > 0 && rec_name[n - 1] == '.') // "NAME." for names without extension
		n--;
	int m = len;
	for (int i = 0; i < len; i++) {
		if (name[i] == ';') {
			m = i;
			break;
		}
	}
	if (n != m)
		return 0;
	for (int i = 0; i < n; i++)
		if (upper(rec_name[i]) != upper(name[i]))
			return 0;
	return 1;
}

static int mount(void)
{
	if (root_lsn)
		return 0;
	// Disc type 0: no disc (fail at once); 1-5: the drive is still
	// detecting the disc (wait up to 20 s).
	for (int i = 0; i < 200 && cd_disc_type() >= 1 && cd_disc_type() <= 5; i++)
		DelayThread(100000);
	if (cd_disc_type() == 0)
		return CD_ERR_NOT_READY;
	int r = cd_read_sectors(16, 1, sector);
	if (r)
		return r;
	if (sector[0] != 1 || memcmp(&sector[1], "CD001", 5)) {
		iop_puts("CDROM: no ISO 9660 volume\n");
		return CD_ERR_NOFS;
	}
	root_lsn = le32(&sector[156 + 2]);
	root_size = le32(&sector[156 + 10]);
	return 0;
}

// Look up a name in the directory at (lsn, size).
static int lookup(u32 lsn, u32 size, const char *name, int len, cd_file_t *out)
{
	for (u32 off = 0; off < size; off += 2048) {
		int r = cd_read_sectors(lsn + off / 2048, 1, sector);
		if (r)
			return r;
		for (u32 pos = 0; pos < 2048;) {
			const u8 *rec = &sector[pos];
			u32 rlen = rec[0];
			if (rlen == 0)
				break; // rest of this sector unused
			if (pos + rlen > 2048 || rlen < 34)
				break;
			int nlen = rec[32];
			if (nlen > 0 && !(nlen == 1 && rec[33] <= 1) && name_match(&rec[33], nlen, name, len)) {
				out->lsn = le32(&rec[2]);
				out->size = le32(&rec[10]);
				out->flags = rec[25];
				memcpy(out->date, &rec[18], 7);
				return 0;
			}
			pos += rlen;
		}
	}
	return CD_ERR_NOFILE;
}

// Path: "\DIR\FILE.EXT;1" ('\' or '/', with or without a device name).
int cd_find_file(const char *path, cd_file_t *out)
{
	const char *colon = strchr(path, ':');
	if (colon)
		path = colon + 1;
	WaitSema(fs_lock);
	int r = mount();
	if (r) {
		SignalSema(fs_lock);
		return r;
	}
	u32 lsn = root_lsn, size = root_size;
	r = CD_ERR_NOFILE;
	while (*path) {
		while (*path == '\\' || *path == '/')
			path++;
		if (!*path)
			break;
		int len = 0;
		while (path[len] && path[len] != '\\' && path[len] != '/')
			len++;
		r = lookup(lsn, size, path, len, out);
		if (r)
			break;
		path += len;
		lsn = out->lsn;
		size = out->size;
	}
	SignalSema(fs_lock);
	return r;
}

// Read a whole file into memory from sysmem; *size gets its length.
void *cd_load_file(const char *path, u32 *size)
{
	cd_file_t f;
	int r = cd_find_file(path, &f);
	if (r) {
		printf("CDROM: %s not found (%d)\n", path, r);
		return 0;
	}
	u32 sectors = (f.size + 2047) / 2048;
	u8 *buf = AllocSysMemory(ALLOC_LAST, (int)(sectors * 2048), 0);
	if (!buf) {
		printf("CDROM: no memory for %s (%u bytes)\n", path, f.size);
		return 0;
	}
	if (cd_read_sectors(f.lsn, sectors, buf)) {
		FreeSysMemory(buf);
		return 0;
	}
	*size = f.size;
	return buf;
}

// sceCdlFILE for a found file: lsn, size, name (last path part), date.
void cd_fill_lfile(cd_lfile_t *fp, const void *file, const char *path)
{
	const cd_file_t *f = file;
	const char *name = path;
	for (const char *p = path; *p; p++)
		if (*p == '\\' || *p == '/' || *p == ':')
			name = p + 1;
	fp->lsn = f->lsn;
	fp->size = f->size;
	memset(fp->name, 0, sizeof(fp->name));
	for (int i = 0; i < 15 && name[i]; i++)
		fp->name[i] = name[i];
	u32 year = 1900u + f->date[0];
	fp->date[0] = f->flags;
	fp->date[1] = f->date[5];
	fp->date[2] = f->date[4];
	fp->date[3] = f->date[3];
	fp->date[4] = f->date[2];
	fp->date[5] = f->date[1];
	fp->date[6] = (u8)year;
	fp->date[7] = (u8)(year >> 8);
}

// A new disc (or none): forget the mounted volume.
void cd_forget_volume(void)
{
	root_lsn = 0;
}

int cd_disc_type(void)
{
	return REG8(CDVD_TYPE);
}

int cd_drive_status(void)
{
	return REG8(CDVD_STATUS);
}

void cdrom_init(void)
{
	iop_sema_t sp = { 0, 0, 1, 1 };
	drive_lock = CreateSema(&sp);
	fs_lock = CreateSema(&sp);
	iop_event_t ep = { EA_MULTI, 0, 0 };
	drive_ef = CreateEventFlag(&ep);
	REG8(CDVD_ISTAT) = REG8(CDVD_ISTAT);
	RegisterIntrHandler(IRQ_CDVD, 1, cdvd_interrupt, 0);
	EnableIntr(IRQ_CDVD);
}
