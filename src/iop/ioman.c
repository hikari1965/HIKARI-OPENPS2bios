// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - ioman: the IOP's device and file layer, with two built-in
// devices: "tty" (console, files 0 and 1) and "cdrom" (ISO 9660, read
// only). Drivers in modules (for example the game's MCMAN, device "mc")
// register with io_AddDrv; their operations are called with the driver's
// gp.
//
// Sources (behaviour only, no code copied): ps2sdk's open ioman
// (iop/system/ioman: export numbers, "device[unit]:name" parsing with the
// unit number at the end of the device name, file descriptors are table
// indexes, read needs O_RDONLY and write O_WRONLY in the open mode, errors
// are negative errno values) and the public ioman.h / io_common.h
// structure layouts that drivers are compiled against.

#include <hikari/iop.h>
#include <hikari/iop_cdrom.h>
#include <hikari/iop_ioman.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_printf.h>
#include <hikari/libc.h>

#define MAX_DEVICES 16
#define MAX_FILES 32

static iop_device_t *devices[MAX_DEVICES];
static u32 device_gp[MAX_DEVICES];
static iop_file_t files[MAX_FILES];

static int dev_index(iop_device_t *d)
{
	for (int i = 0; i < MAX_DEVICES; i++)
		if (devices[i] == d)
			return i;
	return -1;
}

// Call operation number op (index into iop_device_ops_t) with the
// driver's gp. Missing operations answer -EIO.
static int dev_call(iop_device_t *d, int op, u32 a0, u32 a1, u32 a2, u32 a3)
{
	void *fn = ((void **)d->ops)[op];
	if (!fn)
		return -IO_EIO;
	int i = dev_index(d);
	return iop_call_gp4(fn, i >= 0 ? device_gp[i] : iop_get_gp(), a0, a1, a2, a3);
}

enum { OP_INIT, OP_DEINIT, OP_FORMAT, OP_OPEN, OP_CLOSE, OP_READ, OP_WRITE, OP_LSEEK, OP_IOCTL, OP_REMOVE,
       OP_MKDIR, OP_RMDIR, OP_DOPEN, OP_DCLOSE, OP_DREAD, OP_GETSTAT, OP_CHSTAT };

int io_AddDrv(iop_device_t *dev)
{
	u32 gp = iop_get_gp();
	u32 s = intr_save();
	int slot = -1;
	for (int i = 0; i < MAX_DEVICES; i++) {
		if (devices[i] && !strcmp(devices[i]->name, dev->name)) {
			intr_restore(s);
			return -1;
		}
		if (!devices[i] && slot < 0)
			slot = i;
	}
	if (slot < 0) {
		intr_restore(s);
		return -1;
	}
	devices[slot] = dev;
	device_gp[slot] = gp;
	intr_restore(s);
	printf("IOMAN: device %s: added (%s)\n", dev->name, dev->desc ? dev->desc : "");
	if (dev->ops && dev->ops->init && dev_call(dev, OP_INIT, (u32)dev, 0, 0, 0) < 0) {
		devices[slot] = 0;
		return -1;
	}
	return 0;
}

int io_DelDrv(const char *name)
{
	for (int i = 0; i < MAX_DEVICES; i++) {
		if (devices[i] && !strcmp(devices[i]->name, name)) {
			iop_device_t *d = devices[i];
			if (d->ops && d->ops->deinit)
				dev_call(d, OP_DEINIT, (u32)d, 0, 0, 0);
			devices[i] = 0;
			return 0;
		}
	}
	return -1;
}

// "cdrom0:\PATH" -> device "cdrom", unit 0, name "\PATH". Returns the name
// part or 0 if there is no such device.
static const char *parse(const char *path, iop_device_t **dev, int *unit)
{
	char canon[32];
	while (*path == ' ')
		path++;
	const char *colon = strchr(path, ':');
	if (!colon || colon - path >= (int)sizeof(canon))
		return 0;
	int len = (int)(colon - path);
	memcpy(canon, path, (u32)len);
	canon[len] = 0;
	int num_at = len;
	while (num_at > 0 && canon[num_at - 1] >= '0' && canon[num_at - 1] <= '9')
		num_at--;
	int u = 0;
	for (int i = num_at; i < len; i++)
		u = u * 10 + canon[i] - '0';
	canon[num_at] = 0;
	for (int i = 0; i < MAX_DEVICES; i++) {
		if (devices[i] && !strcmp(devices[i]->name, canon)) {
			*dev = devices[i];
			*unit = u;
			return colon + 1;
		}
	}
	printf("IOMAN: unknown device '%s' (%s)\n", canon, path);
	return 0;
}

static iop_file_t *new_file(void)
{
	u32 s = intr_save();
	for (int i = 0; i < MAX_FILES; i++) {
		if (!files[i].device) {
			files[i].device = (iop_device_t *)-1; // taken
			files[i].mode = 0;
			files[i].unit = 0;
			files[i].privdata = 0;
			intr_restore(s);
			return &files[i];
		}
	}
	intr_restore(s);
	return 0;
}

static iop_file_t *get_file(int fd)
{
	if (fd < 0 || fd >= MAX_FILES || !files[fd].device || files[fd].device == (iop_device_t *)-1)
		return 0;
	return &files[fd];
}

// Open-like calls (open, dopen): a file slot that stays allocated.
static int open_common(const char *name, int mode, int op)
{
	iop_file_t *f = new_file();
	if (!f)
		return -IO_EMFILE;
	iop_device_t *d;
	const char *rest = parse(name, &d, &f->unit);
	if (!rest) {
		f->device = 0;
		return -IO_ENODEV;
	}
	f->device = d;
	f->mode = mode;
	int r = dev_call(d, op, (u32)f, (u32)rest, (u32)mode, 0);
	if (r < 0) {
		f->device = 0;
		f->mode = 0;
		return r;
	}
	return (int)(f - files);
}

// Path calls (remove, mkdir, getstat, ...): a temporary file slot.
static int path_call(const char *name, int op, u32 a2, u32 a3)
{
	iop_file_t *f = new_file();
	if (!f)
		return -IO_EMFILE;
	iop_device_t *d;
	const char *rest = parse(name, &d, &f->unit);
	int r = -IO_ENODEV;
	if (rest) {
		f->device = d;
		r = dev_call(d, op, (u32)f, (u32)rest, a2, a3);
	}
	f->device = 0;
	return r;
}

int io_open(const char *name, int mode)
{
	return open_common(name, mode, OP_OPEN);
}

int io_dopen(const char *path, int mode)
{
	(void)mode;
	return open_common(path, IO_O_DIROPEN, OP_DOPEN);
}

static int close_common(int fd, int op)
{
	iop_file_t *f = get_file(fd);
	if (!f)
		return -IO_EBADF;
	int r = dev_call(f->device, op, (u32)f, 0, 0, 0);
	f->mode = 0;
	f->device = 0;
	return r;
}

int io_close(int fd)
{
	return close_common(fd, OP_CLOSE);
}

int io_dclose(int fd)
{
	return close_common(fd, OP_DCLOSE);
}

int io_read(int fd, void *ptr, int size)
{
	iop_file_t *f = get_file(fd);
	if (!f || !(f->mode & IO_O_RDONLY))
		return -IO_EBADF;
	return dev_call(f->device, OP_READ, (u32)f, (u32)ptr, (u32)size, 0);
}

int io_write(int fd, void *ptr, int size)
{
	iop_file_t *f = get_file(fd);
	if (!f || !(f->mode & IO_O_WRONLY))
		return -IO_EBADF;
	return dev_call(f->device, OP_WRITE, (u32)f, (u32)ptr, (u32)size, 0);
}

int io_lseek(int fd, int offset, int whence)
{
	iop_file_t *f = get_file(fd);
	if (!f)
		return -IO_EBADF;
	if (whence < 0 || whence > 2)
		return -IO_EINVAL;
	return dev_call(f->device, OP_LSEEK, (u32)f, (u32)offset, (u32)whence, 0);
}

int io_ioctl(int fd, int cmd, void *param)
{
	iop_file_t *f = get_file(fd);
	if (!f)
		return -IO_EBADF;
	return dev_call(f->device, OP_IOCTL, (u32)f, (u32)cmd, (u32)param, 0);
}

int io_dread(int fd, io_dirent_t *buf)
{
	iop_file_t *f = get_file(fd);
	if (!f || !(f->mode & IO_O_DIROPEN))
		return -IO_EBADF;
	return dev_call(f->device, OP_DREAD, (u32)f, (u32)buf, 0, 0);
}

int io_remove(const char *name) { return path_call(name, OP_REMOVE, 0, 0); }
int io_mkdir(const char *path) { return path_call(path, OP_MKDIR, 0, 0); }
int io_rmdir(const char *path) { return path_call(path, OP_RMDIR, 0, 0); }

int io_getstat(const char *name, io_stat_t *st)
{
	return path_call(name, OP_GETSTAT, (u32)st, 0);
}

int io_chstat(const char *name, io_stat_t *st, unsigned int mask)
{
	return path_call(name, OP_CHSTAT, (u32)st, mask);
}

int io_format(const char *dev)
{
	iop_file_t *f = new_file();
	if (!f)
		return -IO_EMFILE;
	iop_device_t *d;
	int r = -IO_ENODEV;
	if (parse(dev, &d, &f->unit)) {
		f->device = d;
		r = dev_call(d, OP_FORMAT, (u32)f, 0, 0, 0);
	}
	f->device = 0;
	return r;
}

// --- tty: the console ---------------------------------------------------------------

static int dev_ok(void) { return 0; }

static int tty_write(iop_file_t *f, void *ptr, int size)
{
	(void)f;
	const char *p = ptr;
	for (int i = 0; i < size; i++)
		iop_putc(p[i]);
	return size;
}

static int tty_read(iop_file_t *f, void *ptr, int size)
{
	(void)f;
	(void)ptr;
	(void)size;
	return 0;
}

static iop_device_ops_t tty_ops = {
	.init = (void *)dev_ok, .deinit = (void *)dev_ok, .open = (void *)dev_ok, .close = (void *)dev_ok,
	.read = tty_read, .write = tty_write,
};
static iop_device_t tty_dev = { "tty", 3, 1, "console", &tty_ops };

// --- cdrom: ISO 9660 files, read only ----------------------------------------------------

typedef struct {
	u32 lsn, size, pos;
	u8 used, dir;
} cd_open_t;

static cd_open_t cd_files[16];
static u8 cd_sector[2048] ALIGNED(16);
static u32 cd_sector_lsn = 0xFFFFFFFFu;
static int cd_lock;

static int cdfs_open(iop_file_t *f, const char *name, int mode)
{
	if (mode & IO_O_WRONLY)
		return -IO_EROFS;
	cd_file_t cf;
	int r = cd_find_file(name, &cf);
	if (r) {
		printf("IOMAN: cdrom: %s not found\n", name);
		return -IO_ENOENT;
	}
	for (int i = 0; i < 16; i++) {
		if (!cd_files[i].used) {
			cd_files[i] = (cd_open_t){ cf.lsn, cf.size, 0, 1, (cf.flags & 2) != 0 };
			f->privdata = &cd_files[i];
			return 0;
		}
	}
	return -IO_EMFILE;
}

static int cdfs_close(iop_file_t *f)
{
	cd_open_t *c = f->privdata;
	if (c)
		c->used = 0;
	return 0;
}

static int cdfs_read(iop_file_t *f, void *ptr, int size)
{
	cd_open_t *c = f->privdata;
	if (size < 0)
		return -IO_EINVAL;
	if ((u32)size > c->size - c->pos)
		size = (int)(c->size - c->pos);
	u8 *dst = ptr;
	int done = 0;
	WaitSema(cd_lock);
	while (done < size) {
		u32 pos = c->pos;
		u32 lsn = c->lsn + pos / 2048, off = pos % 2048;
		u32 left = (u32)(size - done);
		if (off == 0 && left >= 2048 && !((u32)dst & 3)) { // whole sectors straight to the caller
			u32 n = left / 2048;
			if (cd_read_sectors(lsn, n, dst))
				break;
			if (cd_sector_lsn - lsn < n)
				cd_sector_lsn = 0xFFFFFFFFu;
			dst += n * 2048;
			done += (int)(n * 2048);
			c->pos += n * 2048;
			continue;
		}
		if (cd_sector_lsn != lsn) {
			if (cd_read_sectors(lsn, 1, cd_sector)) {
				cd_sector_lsn = 0xFFFFFFFFu;
				break;
			}
			cd_sector_lsn = lsn;
		}
		u32 n = 2048 - off;
		if (n > left)
			n = left;
		memcpy(dst, cd_sector + off, n);
		dst += n;
		done += (int)n;
		c->pos += n;
	}
	SignalSema(cd_lock);
	return done < size && done == 0 ? -IO_EIO : done;
}

static int cdfs_lseek(iop_file_t *f, int offset, int whence)
{
	cd_open_t *c = f->privdata;
	int base = whence == 0 ? 0 : whence == 1 ? (int)c->pos : (int)c->size;
	int p = base + offset;
	if (p < 0)
		return -IO_EINVAL;
	if ((u32)p > c->size)
		p = (int)c->size;
	c->pos = (u32)p;
	return p;
}

static void stat_from(io_stat_t *st, const cd_file_t *cf)
{
	memset(st, 0, sizeof(*st));
	st->mode = (cf->flags & 2) ? IO_S_IFDIR | 0x16D : IO_S_IFREG | 0x124; // r-x / r--
	st->attr = (cf->flags & 2) ? IO_SO_IFDIR : IO_SO_IFREG;
	st->size = cf->size;
	// ctime/atime/mtime: unused, second, minute, hour, day, month, year LE16
	u8 *t = st->mtime;
	u32 year = 1900u + cf->date[0];
	t[1] = cf->date[5];
	t[2] = cf->date[4];
	t[3] = cf->date[3];
	t[4] = cf->date[2];
	t[5] = cf->date[1];
	t[6] = (u8)year;
	t[7] = (u8)(year >> 8);
	memcpy(st->ctime, t, 8);
	memcpy(st->atime, t, 8);
}

static int cdfs_getstat(iop_file_t *f, const char *name, io_stat_t *st)
{
	(void)f;
	cd_file_t cf;
	if (cd_find_file(name, &cf))
		return -IO_ENOENT;
	stat_from(st, &cf);
	return 0;
}

static int cdfs_ioctl(iop_file_t *f, int cmd, void *param)
{
	(void)f;
	(void)param;
	printf("IOMAN: cdrom: ioctl 0x%x not written yet\n", cmd);
	return -IO_EINVAL;
}

static int cdfs_unsupported(void)
{
	return -IO_EROFS;
}

static int cdfs_dopen(iop_file_t *f, const char *path)
{
	(void)f;
	printf("IOMAN: cdrom: dopen %s not written yet\n", path);
	return -IO_ENOENT;
}

static iop_device_ops_t cdfs_ops = {
	.init = (void *)dev_ok,
	.deinit = (void *)dev_ok,
	.format = (void *)cdfs_unsupported,
	.open = cdfs_open,
	.close = cdfs_close,
	.read = cdfs_read,
	.write = (void *)cdfs_unsupported,
	.lseek = cdfs_lseek,
	.ioctl = cdfs_ioctl,
	.remove = (void *)cdfs_unsupported,
	.mkdir = (void *)cdfs_unsupported,
	.rmdir = (void *)cdfs_unsupported,
	.dopen = cdfs_dopen,
	.dclose = (void *)dev_ok,
	.getstat = cdfs_getstat,
	.chstat = (void *)cdfs_unsupported,
};
static iop_device_t cdfs_dev = { "cdrom", 0x10, 1, "CD/DVD (ISO 9660)", &cdfs_ops };

void ioman_init(void)
{
	cd_lock = CreateSema(&(iop_sema_t){ .initial = 1, .max = 1 });
	io_AddDrv(&tty_dev);
	io_AddDrv(&cdfs_dev);
	io_open("tty00:", IO_O_RDONLY); // file 0: stdin
	io_open("tty00:", IO_O_WRONLY); // file 1: stdout
}
