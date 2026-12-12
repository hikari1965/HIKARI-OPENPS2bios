// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - EE TLB set-up: the address map games expect.
//
// The EE's user segment (0x00000000-0x7FFFFFFF) always goes through the
// TLB. The publicly documented PS2 memory map (ps2tek "EE memory map",
// ps2sdk headers) is:
//   0x00000000  main RAM, cached
//   0x10000000  I/O registers, 0x11000000 VU memory, 0x12000000 GS registers
//   0x20000000  main RAM, uncached
//   0x30000000  main RAM, uncached accelerated
//   0x70000000  scratchpad (16 KiB)
// Each entry here maps a pair of 16 MiB pages (scratchpad: 16 KiB).
// EntryLo: PFN bits 6-25, cache mode bits 3-5 (2 uncached, 3 cached,
// 7 uncached accelerated), D=4, V=2, G=1; bit 31 = scratchpad (S).

#include <hikari/types.h>

#define TLB_ENTRIES 48

#define PAGE_16K 0x00006000u
#define PAGE_16M 0x01FFE000u

#define C_UNCACHED 2u
#define C_CACHED 3u
#define C_UNCACHED_ACCEL 7u
#define DVG 7u
#define G_ONLY 1u // invalid half of a pair (G must match in both halves)
#define SCRATCHPAD (1u << 31)

static u32 lo(u32 phys, u32 cache)
{
	return ((phys >> 12) << 6) | (cache << 3) | DVG;
}

static void tlb_write(u32 index, u32 pagemask, u32 hi, u32 lo0, u32 lo1)
{
	__asm__ volatile("mtc0 %0, $0\n"  // Index
			 "mtc0 %1, $5\n"  // PageMask
			 "mtc0 %2, $10\n" // EntryHi
			 "mtc0 %3, $2\n"  // EntryLo0
			 "mtc0 %4, $3\n"  // EntryLo1
			 ".word 0x0000040F\n" // SYNC.P
			 "tlbwi\n"
			 ".word 0x0000040F\n"
			 :
			 : "r"(index), "r"(pagemask), "r"(hi), "r"(lo0), "r"(lo1)
			 : "memory");
}

u32 tlb_init(void)
{
	const struct {
		u32 pagemask, hi, lo0, lo1;
	} map[] = {
		{ PAGE_16K, 0x70000000u, SCRATCHPAD | DVG, G_ONLY },
		{ PAGE_16M, 0x00000000u, lo(0x00000000, C_CACHED), lo(0x01000000, C_CACHED) },
		{ PAGE_16M, 0x20000000u, lo(0x00000000, C_UNCACHED), lo(0x01000000, C_UNCACHED) },
		{ PAGE_16M, 0x30000000u, lo(0x00000000, C_UNCACHED_ACCEL),
		  lo(0x01000000, C_UNCACHED_ACCEL) },
		{ PAGE_16M, 0x10000000u, lo(0x10000000, C_UNCACHED), lo(0x11000000, C_UNCACHED) },
		{ PAGE_16M, 0x12000000u, lo(0x12000000, C_UNCACHED), G_ONLY },
	};
	u32 i;

	for (i = 0; i < ARRAY_SIZE(map); i++)
		tlb_write(i, map[i].pagemask, map[i].hi, map[i].lo0, map[i].lo1);
	// Park the rest on kseg0 addresses, which never use the TLB, invalid.
	for (; i < TLB_ENTRIES; i++)
		tlb_write(i, 0, 0x80000000u + (i << 13), 0, 0);
	__asm__ volatile("mtc0 %0, $6" : : "r"(ARRAY_SIZE(map))); // Wired
	return ARRAY_SIZE(map);
}
