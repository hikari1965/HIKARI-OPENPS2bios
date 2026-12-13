// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP memory allocator (the sysmem library's functions).
//
// Sources (behaviour only): ps2sdk's sysmem header (function names, the
// ALLOC_FIRST / ALLOC_LAST / ALLOC_ADDRESS modes, 256-byte granularity).
//
// IOP RAM is 2 MiB. Everything above the kernel image is handed out in
// 256-byte units; a sorted table holds the used blocks. Addresses are
// physical (kuseg), as IOP modules use them.

#include <hikari/iop.h>
#include <hikari/iop_kernel.h>

#define RAM_SIZE 0x200000u
#define UNIT 256u
#define MAX_BLOCKS 160

typedef struct {
	u32 start, size;
} block_t;

extern u8 __bss_end[];

static block_t blocks[MAX_BLOCKS]; // sorted by start
static int nblocks;
static u32 heap_start;

static u32 round_up(u32 v)
{
	return (v + UNIT - 1) & ~(UNIT - 1);
}

void sysmem_init(void)
{
	heap_start = round_up((u32)__bss_end & 0x1FFFFFu);
	nblocks = 0;
}

// The free gap before blocks[i] (i == nblocks: the gap at the end).
static void gap(int i, u32 *start, u32 *end)
{
	*start = i ? blocks[i - 1].start + blocks[i - 1].size : heap_start;
	*end = i < nblocks ? blocks[i].start : RAM_SIZE;
}

static void insert(int i, u32 start, u32 size)
{
	for (int j = nblocks; j > i; j--)
		blocks[j] = blocks[j - 1];
	blocks[i].start = start;
	blocks[i].size = size;
	nblocks++;
}

void *AllocSysMemory(int mode, int size, void *ptr)
{
	if (size <= 0)
		return 0;
	u32 need = round_up((u32)size);
	u32 s = intr_save();
	void *result = 0;
	if (nblocks < MAX_BLOCKS) {
		u32 gs, ge;
		if (mode == ALLOC_FIRST) {
			for (int i = 0; i <= nblocks; i++) {
				gap(i, &gs, &ge);
				if (ge - gs >= need) {
					insert(i, gs, need);
					result = (void *)gs;
					break;
				}
			}
		} else if (mode == ALLOC_LAST) {
			for (int i = nblocks; i >= 0; i--) {
				gap(i, &gs, &ge);
				if (ge - gs >= need) {
					insert(i, ge - need, need);
					result = (void *)(ge - need);
					break;
				}
			}
		} else if (mode == ALLOC_ADDRESS) {
			u32 want = (u32)ptr & 0x1FFFFFu & ~(UNIT - 1);
			for (int i = 0; i <= nblocks; i++) {
				gap(i, &gs, &ge);
				if (want >= gs && want + need <= ge) {
					insert(i, want, need);
					result = (void *)want;
					break;
				}
			}
		}
	}
	intr_restore(s);
	return result;
}

static int find(u32 addr)
{
	addr &= 0x1FFFFFu;
	for (int i = 0; i < nblocks; i++)
		if (addr >= blocks[i].start && addr < blocks[i].start + blocks[i].size)
			return i;
	return -1;
}

int FreeSysMemory(void *ptr)
{
	u32 s = intr_save();
	int i = find((u32)ptr);
	if (i < 0 || blocks[i].start != ((u32)ptr & 0x1FFFFFu)) {
		intr_restore(s);
		return KE_ERROR;
	}
	for (int j = i; j < nblocks - 1; j++)
		blocks[j] = blocks[j + 1];
	nblocks--;
	intr_restore(s);
	return KE_OK;
}

u32 QueryMemSize(void)
{
	return RAM_SIZE;
}

u32 QueryMaxFreeMemSize(void)
{
	u32 best = 0, gs, ge;
	u32 s = intr_save();
	for (int i = 0; i <= nblocks; i++) {
		gap(i, &gs, &ge);
		if (ge - gs > best)
			best = ge - gs;
	}
	intr_restore(s);
	return best;
}

u32 QueryTotalFreeMemSize(void)
{
	u32 total = 0, gs, ge;
	u32 s = intr_save();
	for (int i = 0; i <= nblocks; i++) {
		gap(i, &gs, &ge);
		total += ge - gs;
	}
	intr_restore(s);
	return total;
}

void *QueryBlockTopAddress(void *addr)
{
	int i = find((u32)addr);
	return i < 0 ? (void *)-1 : (void *)blocks[i].start;
}

int QueryBlockSize(void *addr)
{
	int i = find((u32)addr);
	return i < 0 ? KE_ERROR : (int)blocks[i].size;
}
