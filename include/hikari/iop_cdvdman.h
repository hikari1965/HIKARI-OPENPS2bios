// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - cdvdman, modload, ioman, secrman and timrman functions for
// modules (src/iop/cdvdman.c). Structure layouts follow ps2sdk's public
// libcdvd-common.h (the interface modules are compiled against).
#ifndef HIKARI_IOP_CDVDMAN_H
#define HIKARI_IOP_CDVDMAN_H

#include <hikari/types.h>

typedef struct {
	u32 lsn;
	u32 size;
	char name[16];
	u8 date[8]; // 0: ISO flags, 1 second, 2 minute, 3 hour, 4 day, 5 month, 6-7 year
} cd_lfile_t;

typedef struct {
	u8 minute, second, sector, track; // BCD
} cd_loccd_t;

typedef struct {
	u8 stat, second, minute, hour, pad, day, month, year; // BCD
} cd_clock_t;

struct cd_file;
void cd_fill_lfile(cd_lfile_t *fp, const void *file, const char *path); // file: cd_file_t

int sceCdInit(int mode);
int sceCdStandby(void);
int sceCdRead(u32 lsn, u32 sectors, void *buf, void *mode);
int sceCdSeek(u32 lsn);
int sceCdGetError(void);
int sceCdGetToc(u8 *toc);
int sceCdSearchFile(cd_lfile_t *fp, const char *name);
int sceCdSync(int mode);
int sceCdGetDiskType(void);
int sceCdDiskReady(int mode);
int sceCdTrayReq(int param, u32 *traychk);
int sceCdStop(void);
u32 sceCdPosToInt(cd_loccd_t *p);
cd_loccd_t *sceCdIntToPos(u32 i, cd_loccd_t *p);
int sceCdReadClock(cd_clock_t *c);
int sceCdStatus(void);
void *sceCdCallback(void (*func)(int reason));
int sceCdPause(void);
int sceCdBreak(void);
u32 sceCdGetReadPos(void);
int sceCdRC(cd_clock_t *c);
int sceCdMmode(int media);

int SetCheckKelfPathCallback(void *cb);


void SecrSetMcCommandHandler(void *handler);
void SecrSetMcDevIDHandler(void *handler);
int SecrAuthCard(int port, int slot, int cnum);

#define KE_NO_TIMER -150
#define KE_ILLEGAL_TIMERID -151
int AllocHardTimer(int source, int size, int prescale);
int SetTimerHandler(int id, u32 compare, unsigned int (*handler)(void *), void *arg);
int SetupHardTimer(int id, int source, int mode, int prescale);
int StartHardTimer(int id);

#endif
