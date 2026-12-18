// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP module loader and library linker (the loadcore and
// modload libraries' core).
//
// Sources (behaviour only, no code copied): ps2sdk's irx.h and loadcore.h
// (export table magic 0x41C00000, import table magic 0x41E00000, stub
// layout "jr ra" + "addiu zero, zero, n", ModuleInfo layout) and its open
// loadcore/modload reimplementations (IRX = ELF type 0xFF80 with two
// program headers, the first of type 0x70000080 pointing at the iopmod
// record; libraries link when name and major version match; a stub is
// patched to "j function"; module info sits 0x30 bytes before the text;
// the low 2 bits of a module's start result say whether it stays).
// Checked against the linking metadata of Silent Hill 2's modules: only
// relocation types 2, 4, 5, 6 occur and every HI16 is followed by its LO16.

#include <hikari/iop.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_loadcore.h>
#include <hikari/iop_cdrom.h>
#include <hikari/iop_printf.h>
#include <hikari/libc.h>
#include <hikari/romdir.h>

#define MAX_LIBS 64
#define MAX_PENDING 64
#define MAX_MODULES 64

static irx_export_t *libs[MAX_LIBS];
static irx_import_t *pending[MAX_PENDING]; // imports waiting for their library
static module_t modules[MAX_MODULES];
static int next_module_id = 1;

// Placeholder for exports we do not have yet: returns 0. Linking logs each
// stub that ends up here.
int export_missing(void)
{
	return 0;
}

static int same_name(const char *a, const char *b)
{
	for (int i = 0; i < 8; i++) {
		if (a[i] != b[i])
			return 0;
		if (!a[i])
			return 1;
	}
	return 1;
}

static void put_name(const char *n)
{
	for (int i = 0; i < 8 && n[i]; i++)
		iop_putc(n[i]);
}

static int count_fptrs(const irx_export_t *e)
{
	int n = 0;
	while (e->fptrs[n])
		n++;
	return n;
}

// A well-formed import table: stubs of "anything" + "addiu zero,zero,n",
// ending with two zero words.
static int import_valid(const irx_import_t *imp)
{
	const u32 *s = imp->stubs;
	if (imp->magic != IMPORT_MAGIC)
		return 0;
	while (s[0] && (s[1] >> 26) == 9 && (s[0] == 0x03E00008u || (s[0] >> 26) == 2))
		s += 2;
	return !s[0] && !s[1] && s > imp->stubs;
}

static irx_export_t *find_lib(const char *name, u16 version)
{
	for (int i = 0; i < MAX_LIBS; i++)
		if (libs[i] && same_name(libs[i]->name, name) && (libs[i]->version >> 8) == (version >> 8))
			return libs[i];
	return 0;
}

static void link_import(irx_import_t *imp, const irx_export_t *e)
{
	int n = count_fptrs(e);
	for (u32 *s = imp->stubs; s[0] && (s[1] >> 26) == 9; s += 2) {
		u32 fno = s[1] & 0xFFFF;
		u32 target = (u32)export_missing;
		if (fno < (u32)n && e->fptrs[fno] != (void *)export_missing)
			target = (u32)e->fptrs[fno];
		else {
			iop_puts("LOADCORE: ");
			put_name(e->name);
			iop_puts(" function ");
			iop_puthex(fno);
			iop_puts(" not available (returns 0)\n");
		}
		s[0] = 0x08000000u | ((target >> 2) & 0x03FFFFFFu); // j target
	}
	imp->mode = (u16)((imp->mode & ~6u) | 2u);
}

// Link every import table in [start, start + size). Libraries that are not
// registered yet are remembered and linked when they register.
static int link_region(u32 start, u32 size, int allow_pending)
{
	int missing = 0;
	for (u32 a = start; a + sizeof(irx_import_t) + 8 <= start + size; a += 4) {
		irx_import_t *imp = (irx_import_t *)a;
		if (imp->magic != IMPORT_MAGIC || !import_valid(imp))
			continue;
		irx_export_t *e = find_lib(imp->name, imp->version);
		if (e) {
			link_import(imp, e);
			continue;
		}
		iop_puts("LOADCORE: library ");
		put_name(imp->name);
		iop_puts(" version ");
		iop_puthex(imp->version);
		iop_puts(" not found\n");
		missing++;
		if (allow_pending) {
			for (int i = 0; i < MAX_PENDING; i++) {
				if (!pending[i]) {
					pending[i] = imp;
					break;
				}
			}
		}
	}
	return missing;
}

// --- loadcore API ------------------------------------------------------------

void FlushIcache(void)
{
}

void FlushDcache(void)
{
}

int RegisterLibraryEntries(irx_export_t *exp)
{
	if (!exp || exp->magic != EXPORT_MAGIC)
		return KE_ILLEGAL_LIBRARY;
	u32 s = intr_save();
	irx_export_t *old = find_lib(exp->name, exp->version);
	if (old && (old->version & 0xFF) >= (exp->version & 0xFF)) {
		intr_restore(s);
		return KE_LIBRARY_FOUND;
	}
	int slot = -1;
	for (int i = 0; i < MAX_LIBS; i++) {
		if (libs[i] == old && old) {
			slot = i; // a newer minor version replaces the old one
			break;
		}
		if (!libs[i] && slot < 0)
			slot = i;
	}
	if (slot < 0) {
		intr_restore(s);
		return KE_NO_MEMORY;
	}
	libs[slot] = exp;
	for (int i = 0; i < MAX_PENDING; i++) {
		irx_import_t *imp = pending[i];
		if (imp && same_name(imp->name, exp->name) && (imp->version >> 8) == (exp->version >> 8)) {
			link_import(imp, exp);
			pending[i] = 0;
		}
	}
	intr_restore(s);
	return KE_OK;
}

int ReleaseLibraryEntries(irx_export_t *exp)
{
	u32 s = intr_save();
	for (int i = 0; i < MAX_LIBS; i++) {
		if (libs[i] == exp) {
			libs[i] = 0;
			intr_restore(s);
			return KE_OK;
		}
	}
	intr_restore(s);
	return KE_LIBRARY_NOTFOUND;
}

int LinkLibraryEntries(void *addr, int size)
{
	return link_region((u32)addr, (u32)size, 0) ? KE_LINKERR : KE_OK;
}

int UnLinkLibraryEntries(void *addr, int size)
{
	(void)addr;
	(void)size;
	return KE_OK;
}

void *QueryLibraryEntryTable(irx_export_t *lib)
{
	irx_export_t *e = find_lib(lib->name, lib->version);
	return e ? e->fptrs : 0;
}

// For kernel code and tests: a library function by name and number.
void *hb_library_function(const char *name, int fno)
{
	for (int i = 0; i < MAX_LIBS; i++) {
		if (libs[i] && same_name(libs[i]->name, name))
			return fno < count_fptrs(libs[i]) ? libs[i]->fptrs[fno] : 0;
	}
	return 0;
}

// --- IRX loading -------------------------------------------------------------

typedef struct {
	u8 ident[16];
	u16 type, machine;
	u32 version, entry, phoff, shoff, flags;
	u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} elf_header_t;

typedef struct {
	u32 type, offset, vaddr, paddr, filesz, memsz, flags, align;
} elf_phdr_t;

typedef struct {
	u32 name, type, flags, addr, offset, size, link, info, addralign, entsize;
} elf_shdr_t;

typedef struct {
	u32 mod_id, entry, gp, text_size, data_size, bss_size;
	u16 version;
	char name[];
} iopmod_t;

#define ET_IRX 0xFF80
#define ET_IRX2 0xFF81
#define PT_IOPMOD 0x70000080u
#define SHT_REL 9
#define R_MIPS_32 2
#define R_MIPS_26 4
#define R_MIPS_HI16 5
#define R_MIPS_LO16 6

static u32 rd32(const void *p)
{
	const u8 *b = p;
	return b[0] | b[1] << 8 | b[2] << 16 | (u32)b[3] << 24;
}

static void relocate(u8 *text, const u32 *rel, u32 count)
{
	u32 base = (u32)text;
	for (u32 i = 0; i < count; i++) {
		u32 off = rel[i * 2], type = rel[i * 2 + 1] & 0xFF;
		u32 *w = (u32 *)(text + off);
		switch (type) {
		case R_MIPS_32:
			*w += base;
			break;
		case R_MIPS_26: {
			u32 target = (off & 0xF0000000u) | ((*w & 0x03FFFFFFu) << 2);
			target += base;
			*w = (*w & 0xFC000000u) | ((target >> 2) & 0x03FFFFFFu);
			break;
		}
		case R_MIPS_HI16: {
			// The next entry is the matching LO16 (not yet relocated).
			u32 lo = i + 1 < count ? *(u32 *)(text + rel[(i + 1) * 2]) : 0;
			u32 v = (*w << 16) + (u32)(s32)(s16)(lo & 0xFFFF) + base;
			*w = (*w & 0xFFFF0000u) | (((v >> 15) + 1) >> 1 & 0xFFFF);
			break;
		}
		case R_MIPS_LO16:
			*w = (*w & 0xFFFF0000u) | ((base + *w) & 0xFFFF);
			break;
		default: // none, or types that do not depend on the load address
			break;
		}
	}
}

static module_t *new_module(void)
{
	for (int i = 0; i < MAX_MODULES; i++)
		if (!modules[i].id)
			return &modules[i];
	return 0;
}

// Load (but do not start) an IRX image. Returns a module id or an error.
int hb_load_irx(const void *image, u32 size, module_t **out)
{
	const elf_header_t *eh = image;
	if (size < sizeof(*eh) || rd32(eh->ident) != 0x464C457Fu || eh->ident[4] != 1 || eh->ident[5] != 1 ||
	    eh->machine != 8 || eh->phnum != 2 || eh->phentsize != sizeof(elf_phdr_t) ||
	    (eh->type != ET_IRX && eh->type != ET_IRX2))
		return KE_ILLEGAL_OBJECT;
	const elf_phdr_t *ph = (const elf_phdr_t *)((const u8 *)image + eh->phoff);
	if (ph[0].type != PT_IOPMOD)
		return KE_ILLEGAL_OBJECT;
	const iopmod_t *im = (const iopmod_t *)((const u8 *)image + ph[0].offset);

	module_t *m = new_module();
	if (!m)
		return KE_NO_MEMORY;
	u32 memsz = ph[1].memsz;
	u8 *block = AllocSysMemory(ALLOC_FIRST, (int)(memsz + 0x30), 0);
	if (!block)
		return KE_NO_MEMORY;
	u8 *text = block + 0x30;
	memcpy(text, (const u8 *)image + ph[1].offset, ph[1].filesz);
	memset(text + ph[1].filesz, 0, memsz - ph[1].filesz);

	const elf_shdr_t *sh = (const elf_shdr_t *)((const u8 *)image + eh->shoff);
	for (u32 i = 0; i < eh->shnum; i++) {
		if (sh[i].type == SHT_REL && sh[i].entsize == 8)
			relocate(text, (const u32 *)((const u8 *)image + sh[i].offset), sh[i].size / 8);
	}

	memset(m, 0, sizeof(*m));
	m->block = block;
	m->text = (u32)text;
	m->text_size = im->text_size;
	m->data_size = im->data_size;
	m->bss_size = im->bss_size;
	m->entry = (u32)text + im->entry;
	m->gp = (u32)text + im->gp;
	m->version = im->version;
	const char *n = im->name;
	for (int i = 0; i < (int)sizeof(m->name) - 1 && n[i]; i++)
		m->name[i] = n[i];

	if (link_region(m->text, m->text_size, 0)) {
		FreeSysMemory(block);
		return KE_LINKERR;
	}
	m->id = next_module_id++;
	*out = m;
	return m->id;
}

// Start a loaded module: entry(argc, argv) with the module's gp. Returns
// the module id (or an error); *result gets the start result.
int hb_start_module(module_t *m, const char *path, const char *args, int arglen, int *result)
{
	char *argv[17];
	char argbuf[256];
	int argc = 0;
	u32 len = strlen(path);
	if (len > 200)
		len = 200;
	memcpy(argbuf, path, len);
	argbuf[len] = 0;
	argv[argc++] = argbuf;
	char *p = argbuf + len + 1;
	for (int i = 0; i < arglen && argc < 16 && p < argbuf + sizeof(argbuf) - 1;) {
		argv[argc++] = p;
		while (i < arglen && args[i] && p < argbuf + sizeof(argbuf) - 1)
			*p++ = args[i++];
		*p++ = 0;
		i++;
	}
	argv[argc] = 0;

	int id = m->id;
	int r = iop_call_gp((void *)m->entry, (u32)argc, (u32)argv, m->gp);
	if (result)
		*result = r;
	if ((r & 3) == MODULE_NO_RESIDENT_END) { // unload
		FreeSysMemory(m->block);
		m->id = 0;
	}
	return id;
}

int hb_load_start_irx(const void *image, u32 size, const char *path, const char *args, int arglen, int *result)
{
	module_t *m;
	int id = hb_load_irx(image, size, &m);
	if (id < 0) {
		iop_puts("LOADCORE: cannot load ");
		iop_puts(path);
		iop_puts(", error ");
		iop_puthex((u32)id);
		iop_putc('\n');
		return id;
	}
	printf("LOADCORE: %s loaded at %p (%s %x.%02x), starting\n", path, (void *)m->text, m->name, m->version >> 8,
	       m->version & 0xFF);
	int r = 0;
	hb_start_module(m, path, args, arglen, &r);
	printf("LOADCORE: %s start result %d%s\n", path, r, (r & 3) == 1 ? " (not resident, unloaded)" : "");
	if (result)
		*result = r;
	return id;
}

// "rom0:NAME" paths: files in our own ROM; "cdrom0:\DIR\FILE;1": the disc.
int hb_load_start_module(const char *path, const char *args, int arglen, int *result)
{
	if (!strncmp(path, "cdrom0:", 7) || !strncmp(path, "cdrom:", 6)) {
		u32 size = 0;
		void *image = cd_load_file(path, &size);
		if (!image)
			return KE_NOFILE;
		int id = hb_load_start_irx(image, size, path, args, arglen, result);
		FreeSysMemory(image);
		return id;
	}
	if (strncmp(path, "rom0:", 5))
		return KE_NOFILE;
	romfile_t f;
	if (romdir_find(ROM0_BASE, path + 5, &f))
		return KE_NOFILE;
	return hb_load_start_irx(f.data, f.size, path, args, arglen, result);
}

module_t *hb_find_module(const char *name)
{
	for (int i = 0; i < MAX_MODULES; i++)
		if (modules[i].id && !strcmp(modules[i].name, name))
			return &modules[i];
	return 0;
}

void loadcore_init(void)
{
	hb_register_kernel_libraries();
}
