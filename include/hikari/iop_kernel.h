// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP kernel services: interrupts (intrman), threads,
// semaphores, event flags, alarms (thbase/thsemap/thevent) and memory
// (sysmem).
//
// The public functions use the names, arguments, structures and error codes
// of the IOP kernel libraries as documented by ps2sdk's open headers
// (iop/system/{intrman,threadman,sysmem}/include, iop/kernel/include/kerr.h),
// so that game modules can call them once the module loader exists. The
// implementation is our own.
#ifndef HIKARI_IOP_KERNEL_H
#define HIKARI_IOP_KERNEL_H

#include <hikari/types.h>

// --- Error codes (kerr.h values) ------------------------------------------
#define KE_OK 0
#define KE_ERROR -1
#define KE_ILLEGAL_CONTEXT -100
#define KE_ILLEGAL_INTRCODE -101
#define KE_CPUDI -102
#define KE_INTRDISABLE -103
#define KE_FOUND_HANDLER -104
#define KE_NOTFOUND_HANDLER -105
#define KE_NO_MEMORY -400
#define KE_ILLEGAL_ATTR -401
#define KE_ILLEGAL_ENTRY -402
#define KE_ILLEGAL_PRIORITY -403
#define KE_ILLEGAL_STACK_SIZE -404
#define KE_ILLEGAL_MODE -405
#define KE_ILLEGAL_THID -406
#define KE_UNKNOWN_THID -407
#define KE_UNKNOWN_SEMID -408
#define KE_UNKNOWN_EVFID -409
#define KE_DORMANT -413
#define KE_NOT_DORMANT -414
#define KE_NOT_SUSPEND -415
#define KE_NOT_WAIT -416
#define KE_CAN_NOT_WAIT -417
#define KE_RELEASE_WAIT -418
#define KE_SEMA_ZERO -419
#define KE_SEMA_OVF -420
#define KE_EVF_COND -421
#define KE_EVF_MULTI -422
#define KE_EVF_ILPAT -423
#define KE_WAIT_DELETE -425

// --- Interrupts (intrman) ---------------------------------------------------
// IRQ numbers: 0-31 are the interrupt controller lines (0 VBlank start,
// 3 DMA, 11 VBlank end, 14-16 timers 3-5 ...); 0x20 + n is DMA channel n
// (0-6), 0x27 the DMA bus error, 0x28 + (n - 7) DMA channel n (7-12).
#define IOP_IRQ_VBLANK 0
#define IOP_IRQ_DMA 3
#define IOP_IRQ_EVBLANK 11
#define IOP_IRQ_RTC4 15
#define IOP_IRQ_RTC5 16
#define IOP_IRQ_DMA_SIF0 0x2A
#define IOP_IRQ_DMA_SIF1 0x2B

int RegisterIntrHandler(int irq, int mode, int (*handler)(void *arg), void *arg);
int ReleaseIntrHandler(int irq);
int EnableIntr(int irq);
int DisableIntr(int irq, int *res);
int CpuDisableIntr(void);
int CpuEnableIntr(void);
int CpuSuspendIntr(int *state);
int CpuResumeIntr(int state);
int QueryIntrContext(void);

// --- Threads (thbase) -------------------------------------------------------
#define TH_SELF 0
#define TH_NO_FILLSTACK 0x00100000
#define TH_CLEAR_STACK 0x00200000
#define HIGHEST_PRIORITY 1
#define LOWEST_PRIORITY 126

#define THS_RUN 0x01
#define THS_READY 0x02
#define THS_WAIT 0x04
#define THS_SUSPEND 0x08
#define THS_WAITSUSPEND 0x0C
#define THS_DORMANT 0x10

#define TSW_SLEEP 1
#define TSW_DELAY 2
#define TSW_SEMA 3
#define TSW_EVENTFLAG 4

typedef struct {
	u32 attr;
	u32 option;
	void (*thread)(void *arg);
	u32 stacksize;
	u32 priority;
} iop_thread_t;

typedef struct {
	u32 attr;
	u32 option;
	int status;
	void *entry;
	void *stack;
	int stackSize;
	void *gpReg;
	int initPriority;
	int currentPriority;
	int waitType;
	int waitId;
	int wakeupCount;
	s32 *regContext;
	u32 reserved[4];
} iop_thread_info_t;

typedef struct {
	u32 lo, hi;
} iop_sys_clock_t;

int CreateThread(iop_thread_t *thread);
int DeleteThread(int thid);
int StartThread(int thid, void *arg);
int StartThreadArgs(int thid, int args, void *argp);
int ExitThread(void);
int ExitDeleteThread(void);
int TerminateThread(int thid);
int iTerminateThread(int thid);
int DisableDispatchThread(void);
int EnableDispatchThread(void);
int ChangeThreadPriority(int thid, int priority);
int iChangeThreadPriority(int thid, int priority);
int RotateThreadReadyQueue(int priority);
int iRotateThreadReadyQueue(int priority);
int ReleaseWaitThread(int thid);
int iReleaseWaitThread(int thid);
int GetThreadId(void);
int ReferThreadStatus(int thid, iop_thread_info_t *info);
int iReferThreadStatus(int thid, iop_thread_info_t *info);
int SleepThread(void);
int WakeupThread(int thid);
int iWakeupThread(int thid);
int CancelWakeupThread(int thid);
int iCancelWakeupThread(int thid);
int SuspendThread(int thid);
int iSuspendThread(int thid);
int ResumeThread(int thid);
int iResumeThread(int thid);
int DelayThread(int usec);
int GetSystemTime(iop_sys_clock_t *clock);
int SetAlarm(iop_sys_clock_t *clock, unsigned int (*cb)(void *arg), void *arg);
int iSetAlarm(iop_sys_clock_t *clock, unsigned int (*cb)(void *arg), void *arg);
int CancelAlarm(unsigned int (*cb)(void *arg), void *arg);
int iCancelAlarm(unsigned int (*cb)(void *arg), void *arg);
void USec2SysClock(u32 usec, iop_sys_clock_t *clock);
void SysClock2USec(iop_sys_clock_t *clock, u32 *sec, u32 *usec);
int GetSystemStatusFlag(void);
u32 GetSystemTimeLow(void);

// --- Semaphores (thsemap) ---------------------------------------------------
#define SA_THFIFO 0x000
#define SA_THPRI 0x001

typedef struct {
	u32 attr;
	u32 option;
	int initial;
	int max;
} iop_sema_t;

typedef struct {
	u32 attr;
	u32 option;
	int initial;
	int max;
	int current;
	int numWaitThreads;
	int reserved[2];
} iop_sema_info_t;

int CreateSema(iop_sema_t *sema);
int DeleteSema(int semid);
int SignalSema(int semid);
int iSignalSema(int semid);
int WaitSema(int semid);
int PollSema(int semid);
int ReferSemaStatus(int semid, iop_sema_info_t *info);
int iReferSemaStatus(int semid, iop_sema_info_t *info);

// --- Event flags (thevent) --------------------------------------------------
#define WEF_AND 0
#define WEF_OR 1
#define WEF_CLEAR 0x10
#define EA_SINGLE 0
#define EA_MULTI 2

typedef struct {
	u32 attr;
	u32 option;
	u32 bits;
} iop_event_t;

typedef struct {
	u32 attr;
	u32 option;
	u32 initBits;
	u32 currBits;
	int numThreads;
	int reserved1;
	int reserved2;
} iop_event_info_t;

int CreateEventFlag(iop_event_t *event);
int DeleteEventFlag(int ef);
int SetEventFlag(int ef, u32 bits);
int iSetEventFlag(int ef, u32 bits);
int ClearEventFlag(int ef, u32 bits);
int iClearEventFlag(int ef, u32 bits);
int WaitEventFlag(int ef, u32 bits, int mode, u32 *resbits);
int PollEventFlag(int ef, u32 bits, int mode, u32 *resbits);
int ReferEventFlagStatus(int ef, iop_event_info_t *info);
int iReferEventFlagStatus(int ef, iop_event_info_t *info);

// --- Memory (sysmem) --------------------------------------------------------
#define ALLOC_FIRST 0
#define ALLOC_LAST 1
#define ALLOC_ADDRESS 2

void *AllocSysMemory(int mode, int size, void *ptr);
int FreeSysMemory(void *ptr);
u32 QueryMemSize(void);
u32 QueryMaxFreeMemSize(void);
u32 QueryTotalFreeMemSize(void);
void *QueryBlockTopAddress(void *addr);
int QueryBlockSize(void *addr);

// --- Kernel internals -------------------------------------------------------
// Saved CPU state of an interrupted or switched-out thread (src/iop/vectors.S).
// Register r (1-31) is at regs[r - 1].
typedef struct {
	u32 regs[31];
	u32 hi, lo, epc, sr, cause;
	u32 pad[4];
} iop_frame_t;

#define IOP_FRAME_SIZE 0xA0

extern u32 iop_intr_depth; // > 0 while an exception or interrupt is handled

void iop_vectors_install(void);
iop_frame_t *iop_exception(iop_frame_t *f);
void iop_kswitch(void); // ask the scheduler to run (syscall exception)
u32 iop_get_gp(void);
// Call fn(a0, a1) with $gp = gp (module callbacks, src/iop/vectors.S).
int iop_call_gp(void *fn, u32 a0, u32 a1, u32 gp);
int iop_call_gp4(void *fn, u32 gp, u32 a0, u32 a1, u32 a2, u32 a3);

void intr_init(void);
void intr_dispatch(void);
u32 intr_save(void);    // disable interrupts, return the old state
void intr_restore(u32 state);

void sysmem_init(void);
void thread_init(void);
iop_frame_t *thread_schedule(iop_frame_t *f);
void thread_start_scheduler(void) __attribute__((noreturn));

#endif
