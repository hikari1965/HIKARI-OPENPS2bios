// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - the IOP kernel's built-in libraries, as export tables that
// modules link against. Library names, versions and function numbers are
// from ps2sdk's exports.tab files (the numbering modules are compiled
// against); "M" marks numbers we do not implement yet (they return 0 and
// are logged when a module links to them).

#include <hikari/iop.h>
#include <hikari/iop_dmac.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_loadcore.h>
#include <hikari/iop_printf.h>
#include <hikari/libc.h>

#define M ((void *)export_missing)
#define F(f) ((void *)(f))
#define LIBRARY(var, nm, major, minor, ...)                                                             \
	static irx_export_t var = { EXPORT_MAGIC, 0, (major) << 8 | (minor), 0, nm, { __VA_ARGS__, 0 } }

static int GetThreadCurrentPriority(void)
{
	iop_thread_info_t info;
	if (ReferThreadStatus(TH_SELF, &info) < 0)
		return KE_ILLEGAL_CONTEXT;
	return info.currentPriority;
}

LIBRARY(lib_loadcore, "loadcore", 1, 3,
	M, M, M, M,
	F(FlushIcache), F(FlushDcache), F(RegisterLibraryEntries), F(ReleaseLibraryEntries), // 4-7
	F(LinkLibraryEntries), F(UnLinkLibraryEntries), M, F(QueryLibraryEntryTable),        // 8-11
	M, M, M, M, M, M, M, M, M, M, M, M, M, M, M, M);                                     // 12-27

LIBRARY(lib_intrman, "intrman", 1, 2,
	M, M, M, M,
	F(RegisterIntrHandler), F(ReleaseIntrHandler), F(EnableIntr), F(DisableIntr), // 4-7
	F(CpuDisableIntr), F(CpuEnableIntr), M, M,                                    // 8-11
	M, M, M, M,                                                                   // 12-15
	M, F(CpuSuspendIntr), F(CpuResumeIntr), F(CpuSuspendIntr),                    // 16-19
	F(CpuResumeIntr), M, M, F(QueryIntrContext),                                  // 20-23
	M, M, M, M, M, M, M, M);                                                      // 24-31

LIBRARY(lib_thbase, "thbase", 1, 2,
	M, M, M, M,
	F(CreateThread), F(DeleteThread), F(StartThread), F(StartThreadArgs),              // 4-7
	F(ExitThread), F(ExitDeleteThread), F(TerminateThread), F(iTerminateThread),       // 8-11
	F(DisableDispatchThread), F(EnableDispatchThread),                                 // 12-13
	F(ChangeThreadPriority), F(iChangeThreadPriority),                                 // 14-15
	F(RotateThreadReadyQueue), F(iRotateThreadReadyQueue),                             // 16-17
	F(ReleaseWaitThread), F(iReleaseWaitThread), F(GetThreadId), M,                    // 18-21
	F(ReferThreadStatus), F(iReferThreadStatus), F(SleepThread), F(WakeupThread),      // 22-25
	F(iWakeupThread), F(CancelWakeupThread), F(iCancelWakeupThread), F(SuspendThread), // 26-29
	F(iSuspendThread), F(ResumeThread), F(iResumeThread), F(DelayThread),              // 30-33
	F(GetSystemTime), F(SetAlarm), F(iSetAlarm), F(CancelAlarm),                       // 34-37
	F(iCancelAlarm), F(USec2SysClock), F(SysClock2USec), F(GetSystemStatusFlag),       // 38-41
	F(GetThreadCurrentPriority), F(GetSystemTimeLow), M, M, M, M, M, M, M, M);         // 42-51

LIBRARY(lib_thevent, "thevent", 1, 1,
	M, M, M, M,
	F(CreateEventFlag), F(DeleteEventFlag), F(SetEventFlag), F(iSetEventFlag),      // 4-7
	F(ClearEventFlag), F(iClearEventFlag), F(WaitEventFlag), F(PollEventFlag),      // 8-11
	M, F(ReferEventFlagStatus), F(iReferEventFlagStatus));                          // 12-14

LIBRARY(lib_thsemap, "thsemap", 1, 1,
	M, M, M, M,
	F(CreateSema), F(DeleteSema), F(SignalSema), F(iSignalSema), // 4-7
	F(WaitSema), F(PollSema), M, F(ReferSemaStatus),             // 8-11
	F(iReferSemaStatus));                                        // 12

LIBRARY(lib_sysmem, "sysmem", 1, 1,
	M, M, M, M,
	F(AllocSysMemory), F(FreeSysMemory), F(QueryMemSize), F(QueryMaxFreeMemSize),  // 4-7
	F(QueryTotalFreeMemSize), F(QueryBlockTopAddress), F(QueryBlockSize), M,       // 8-11
	M, M, F(Kprintf), M);                                                          // 12-15

LIBRARY(lib_sysclib, "sysclib", 1, 3,
	M, M, M, M,
	M, M, F(_toupper), F(_tolower),                         // 4-7 (setjmp, longjmp not yet)
	F(look_ctype_table), F(get_ctype_table), F(memchr), F(memcmp), // 8-11
	F(memcpy), F(memmove), F(memset), F(bcmp),              // 12-15
	F(bcopy), F(bzero), M, F(sprintf),                      // 16-19
	F(strcat), F(strchr), F(strcmp), F(strcpy),             // 20-23
	F(strcspn), F(strchr), F(strrchr), F(strlen),           // 24-27 (index, rindex)
	F(strncat), F(strncmp), F(strncpy), F(strpbrk),         // 28-31
	F(strrchr), F(strspn), F(strstr), M,                    // 32-35 (strtok not yet)
	F(strtol), M, F(strtoul), M,                            // 36-39
	M, M, F(vsprintf), M, M);                               // 40-44

LIBRARY(lib_stdio, "stdio", 1, 3,
	M, M, M, M,
	F(printf), M, F(putchar), F(puts)); // 4-7

LIBRARY(lib_dmacman, "dmacman", 1, 2,
	M, M, M, M,
	F(dmac_ch_set_madr), F(dmac_ch_get_madr), F(dmac_ch_set_bcr), F(dmac_ch_get_bcr),   // 4-7
	F(dmac_ch_set_chcr), F(dmac_ch_get_chcr), F(dmac_ch_set_tadr), F(dmac_ch_get_tadr), // 8-11
	M, M, F(dmac_set_dpcr), F(dmac_get_dpcr),                                           // 12-15
	F(dmac_set_dpcr2), F(dmac_get_dpcr2), M, M,                                         // 16-19
	F(dmac_set_dicr), F(dmac_get_dicr), F(dmac_set_dicr2), F(dmac_get_dicr2),           // 20-23
	M, M, M, M,                                                                         // 24-27
	F(sceSetSliceDMA), M, M, M,                                                         // 28-31
	F(sceStartDMA), F(sceSetDMAPriority), F(sceEnableDMAChannel), F(sceDisableDMAChannel)); // 32-35

void hb_register_kernel_libraries(void)
{
	static irx_export_t *const all[] = {
		&lib_loadcore, &lib_intrman, &lib_thbase, &lib_thevent,
		&lib_thsemap, &lib_sysmem, &lib_sysclib, &lib_stdio, &lib_dmacman,
	};
	for (u32 i = 0; i < ARRAY_SIZE(all); i++)
		RegisterLibraryEntries(all[i]);
}
