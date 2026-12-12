/* SPDX-License-Identifier: MIT */
/* Loads the rom0: drivers a game would use and exercises each one.
   Build with -DXMODULES for the XSIO2MAN/XPADMAN/XMCMAN/XMCSERV set. */
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <libpad.h>
#include <libmc.h>
#include <tamtypes.h>

#ifdef XMODULES
#define PRE "rom0:X"
#define MCTYPE MC_TYPE_XMC
#define TAG "XTEST"
#else
#define PRE "rom0:"
#define MCTYPE MC_TYPE_MC
#define TAG "ROM0TEST"
#endif

static char padbuf[256] __attribute__((aligned(64)));
static sceMcTblGetDir dir[8] __attribute__((aligned(64)));
static char data[1024] __attribute__((aligned(64)));

static void load(const char *path) {
    int ret = 0, id = SifLoadStartModule(path, 0, NULL, &ret);
    printf(TAG " load %s id=%d ret=%d\n", path, id, ret);
}
static int sync(void) { int r; mcSync(0, NULL, &r); return r; }

int main(void) {
    int type = 0, freec = 0, fmt = 0, r, i, fd, state = -1;
    SifInitRpc(0);
    printf(TAG " start\n");
    load(PRE "SIO2MAN");
    load(PRE "PADMAN");
    load(PRE "MCMAN");
    load(PRE "MCSERV");
    load("rom0:LIBSD");
    printf(TAG " padInit=%d\n", padInit(0));
    printf(TAG " padPortOpen=%d\n", padPortOpen(0, 0, padbuf));
    for (i = 0; i < 300; ++i) {
        state = padGetState(0, 0);
        if (state == PAD_STATE_STABLE || state == PAD_STATE_FINDCTP1) break;
        nopdelay();
    }
    printf(TAG " padState=%d\n", state);
    printf(TAG " mcInit=%d\n", mcInit(MCTYPE));
    mcGetInfo(0, 0, &type, &freec, &fmt); r = sync();
    printf(TAG " mcGetInfo r=%d type=%d free=%d format=%d\n", r, type, freec, fmt);
    if (!fmt) { mcFormat(0, 0); printf(TAG " mcFormat=%d\n", sync()); }
    mcGetInfo(0, 0, &type, &freec, &fmt); r = sync();
    printf(TAG " mcGetInfo r=%d type=%d free=%d format=%d\n", r, type, freec, fmt);
    mcMkDir(0, 0, "OPENBIOS"); printf(TAG " mcMkDir=%d\n", sync());
    mcOpen(0, 0, "OPENBIOS/test.txt", 0x0203 /* SCE_RDWR | SCE_CREAT */); fd = sync();
    printf(TAG " mcOpen=%d\n", fd);
    strcpy(data, "save data written through " TAG);
    mcWrite(fd, data, sizeof(data)); printf(TAG " mcWrite=%d\n", sync());
    mcClose(fd); sync();
    memset(data, 0, sizeof(data));
    mcOpen(0, 0, "OPENBIOS/test.txt", 0x0001 /* SCE_RDONLY */); fd = sync();
    mcRead(fd, data, sizeof(data)); r = sync(); mcClose(fd); sync();
    printf(TAG " mcRead=%d text=\"%s\"\n", r, data);
    mcGetDir(0, 0, "OPENBIOS/*", 0, 8, dir); r = sync();
    for (i = 0; i < r; ++i) printf(TAG " dir %s %d\n", dir[i].EntryName, (int)dir[i].FileSizeByte);
    printf(TAG " done\n");
    for (;;) SleepThread();
    return 0;
}
