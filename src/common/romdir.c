// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - ROMDIR lookup, shared by the reset code and the kernels.

#include <hikari/romdir.h>

typedef struct {
	char name[10];
	u16 ext_size;
	u32 size;
} romdir_entry_t;

static int name_eq(const char *entry, const char *name)
{
	for (int i = 0; i < 10; i++) {
		if (entry[i] != name[i])
			return 0;
		if (name[i] == '\0')
			return 1;
	}
	return 0; // names are at most 9 characters
}

int romdir_find(u32 rom_base, const char *name, romfile_t *out)
{
	const romdir_entry_t *e = NULL;

	// The directory starts with the RESET entry, right after the RESET
	// data. Checking that position rejects stray "RESET" strings in code.
	for (u32 off = 16; off < ROM0_SCAN_LIMIT; off += 16) {
		const romdir_entry_t *c = (const romdir_entry_t *)(rom_base + off);
		if (name_eq(c->name, "RESET") && ((c->size + 15) & ~15u) == off) {
			e = c;
			break;
		}
	}
	if (e == NULL)
		return -1;

	u32 data = rom_base;
	for (; e->name[0] != '\0'; e++) {
		if (name_eq(e->name, name)) {
			out->data = (const void *)data;
			out->size = e->size;
			return 0;
		}
		data += (e->size + 15) & ~15u;
	}
	return -1;
}
