// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - ioman: devices and files on the IOP (src/iop/ioman.c).
// Structure layouts are the module interface (as in ps2sdk's public
// ioman.h / io_common.h): drivers such as the game's MCMAN fill them in.
#ifndef HIKARI_IOP_IOMAN_H
#define HIKARI_IOP_IOMAN_H

#include <hikari/types.h>

#define IO_O_RDONLY 0x0001
#define IO_O_WRONLY 0x0002
#define IO_O_RDWR 0x0003
#define IO_O_DIROPEN 0x0008
#define IO_O_CREAT 0x0200

#define IO_S_IFDIR 0x1000
#define IO_S_IFREG 0x2000
#define IO_SO_IFREG 0x0010
#define IO_SO_IFDIR 0x0020

#define IO_EIO 5
#define IO_ENOENT 2
#define IO_EBADF 9
#define IO_EINVAL 22
#define IO_EMFILE 24
#define IO_ENODEV 19
#define IO_EROFS 30
#define IO_ENOTDIR 20

typedef struct {
	u32 mode;
	u32 attr;
	u32 size;
	u8 ctime[8];
	u8 atime[8];
	u8 mtime[8];
	u32 hisize;
} io_stat_t;

typedef struct {
	io_stat_t stat;
	char name[256];
	void *privdata;
} io_dirent_t;

struct iop_device;

typedef struct {
	int mode;
	int unit;
	struct iop_device *device;
	void *privdata;
} iop_file_t;

typedef struct iop_device_ops {
	int (*init)(struct iop_device *dev);
	int (*deinit)(struct iop_device *dev);
	int (*format)(iop_file_t *f);
	int (*open)(iop_file_t *f, const char *name, int flags);
	int (*close)(iop_file_t *f);
	int (*read)(iop_file_t *f, void *ptr, int size);
	int (*write)(iop_file_t *f, void *ptr, int size);
	int (*lseek)(iop_file_t *f, int offset, int whence);
	int (*ioctl)(iop_file_t *f, int cmd, void *param);
	int (*remove)(iop_file_t *f, const char *name);
	int (*mkdir)(iop_file_t *f, const char *path);
	int (*rmdir)(iop_file_t *f, const char *path);
	int (*dopen)(iop_file_t *f, const char *path);
	int (*dclose)(iop_file_t *f);
	int (*dread)(iop_file_t *f, io_dirent_t *buf);
	int (*getstat)(iop_file_t *f, const char *name, io_stat_t *st);
	int (*chstat)(iop_file_t *f, const char *name, io_stat_t *st, unsigned int mask);
} iop_device_ops_t;

typedef struct iop_device {
	const char *name;
	u32 type;
	u32 version;
	const char *desc;
	iop_device_ops_t *ops;
} iop_device_t;

void ioman_init(void);
int io_open(const char *name, int mode);
int io_close(int fd);
int io_read(int fd, void *ptr, int size);
int io_write(int fd, void *ptr, int size);
int io_lseek(int fd, int offset, int whence);
int io_ioctl(int fd, int cmd, void *param);
int io_remove(const char *name);
int io_mkdir(const char *path);
int io_rmdir(const char *path);
int io_dopen(const char *path, int mode);
int io_dclose(int fd);
int io_dread(int fd, io_dirent_t *buf);
int io_getstat(const char *name, io_stat_t *st);
int io_chstat(const char *name, io_stat_t *st, unsigned int mask);
int io_format(const char *dev);
int io_AddDrv(iop_device_t *dev);
int io_DelDrv(const char *name);

void fileio_init(void);

#endif
