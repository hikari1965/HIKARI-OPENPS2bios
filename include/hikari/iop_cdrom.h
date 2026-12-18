// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP disc access (src/iop/cdrom.c): sector reads and ISO 9660.
#ifndef HIKARI_IOP_CDROM_H
#define HIKARI_IOP_CDROM_H

#include <hikari/types.h>

#define CD_ERR_ARG -1000
#define CD_ERR_NOT_READY -1001
#define CD_ERR_TIMEOUT -1002
#define CD_ERR_DRIVE -1003
#define CD_ERR_NOFS -1004
#define CD_ERR_NOFILE -1005

typedef struct {
	u32 lsn;
	u32 size;
	u8 flags;   // ISO 9660 file flags (bit 1: directory)
	u8 date[7]; // ISO 9660 recording date (years since 1900, month, day, h, m, s, tz)
} cd_file_t;

void cdrom_init(void);
int cd_read_sectors(u32 lsn, u32 n, void *buf); // 2048-byte sectors, buf word aligned
int cd_find_file(const char *path, cd_file_t *out);
void *cd_load_file(const char *path, u32 *size); // sysmem block, free with FreeSysMemory
void cd_forget_volume(void);
int cd_disc_type(void);
int cd_drive_status(void);
int cd_drive_ready(void);
// Asynchronous reads (cdvdman): reason != 0 calls the callback at the end.
int cd_start_read(u32 lsn, u32 n, void *buf, int reason);
int cd_busy(void);
int cd_last_error(void);
u32 cd_read_pos(void);
void cd_wait(void);
void cd_set_callback(void (*cb)(int reason), u32 gp);
void (*cd_get_callback(void))(int);
int cd_scmd(u8 cmd, const u8 *in, int inlen, u8 *out, int outlen);

#endif
