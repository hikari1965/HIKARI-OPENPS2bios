// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - ELF loader (format: the public ELF32 specification).

#include <hikari/elf.h>
#include <hikari/libc.h>
#include <hikari/sio.h>

typedef struct {
	u8 ident[16];
	u16 type, machine;
	u32 version, entry, phoff, shoff, flags;
	u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} elf_header_t;

typedef struct {
	u32 type, offset, vaddr, paddr, filesz, memsz, flags, align;
} elf_phdr_t;

#define PT_LOAD 1
#define EM_MIPS 8
#define RAM_SIZE 0x02000000u

int elf_load(const void *image, u32 size, u32 *entry)
{
	const u8 *base = image;
	elf_header_t h;

	if (size < sizeof(h))
		return -1;
	memcpy(&h, base, sizeof(h));
	if (h.ident[0] != 0x7F || h.ident[1] != 'E' || h.ident[2] != 'L' || h.ident[3] != 'F' ||
	    h.ident[4] != 1 /* 32-bit */ || h.ident[5] != 1 /* little-endian */ ||
	    h.machine != EM_MIPS || h.phentsize != sizeof(elf_phdr_t))
		return -2;

	for (u32 i = 0; i < h.phnum; i++) {
		elf_phdr_t p;
		u32 off = h.phoff + i * sizeof(p);
		if (off + sizeof(p) > size)
			return -3;
		memcpy(&p, base + off, sizeof(p));
		if (p.type != PT_LOAD || p.memsz == 0)
			continue;
		u32 phys = p.vaddr & 0x1FFFFFFFu; // kuseg, kseg0 or mirrors
		if (phys + p.memsz > RAM_SIZE || p.offset + p.filesz > size || p.filesz > p.memsz)
			return -4;
		u8 *dst = (u8 *)(0x80000000u | phys); // write through kseg0
		memcpy(dst, base + p.offset, p.filesz);
		memset(dst + p.filesz, 0, p.memsz - p.filesz);
		sio_puts("  ELF segment ");
		sio_puthex(p.vaddr);
		sio_puts(" size ");
		sio_puthex(p.memsz);
		sio_putc('\n');
	}
	// TODO(real hardware): write back D-cache / invalidate I-cache here.
	*entry = h.entry;
	return 0;
}
