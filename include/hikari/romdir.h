// SPDX-License-Identifier: GPL-3.0-or-later
// ROMDIR lookup: see tools/mkrom.py for the format.
#ifndef HIKARI_ROMDIR_H
#define HIKARI_ROMDIR_H

#include <hikari/types.h>

#define ROM0_BASE 0xBFC00000u /* rom0, uncached */
#define ROM0_SCAN_LIMIT 0x10000u /* RESET must end within the first 64 KiB */

typedef struct {
	const void *data;
	u32 size;
} romfile_t;

// Returns 0 and fills *out when 'name' exists in the ROM at 'rom_base'.
int romdir_find(u32 rom_base, const char *name, romfile_t *out);

#endif
