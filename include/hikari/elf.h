// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef HIKARI_ELF_H
#define HIKARI_ELF_H

#include <hikari/types.h>

// Load an ELF32 little-endian MIPS executable into main RAM (PT_LOAD
// segments, BSS zeroed). Returns 0 and the entry point, or a negative error.
int elf_load(const void *image, u32 size, u32 *entry);

#endif
