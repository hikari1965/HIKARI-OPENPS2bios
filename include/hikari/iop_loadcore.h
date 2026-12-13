// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP module loader and library tables (src/iop/loadcore.c,
// src/iop/exports.c). Table layouts follow ps2sdk's irx.h.
#ifndef HIKARI_IOP_LOADCORE_H
#define HIKARI_IOP_LOADCORE_H

#include <hikari/types.h>

#define EXPORT_MAGIC 0x41C00000u
#define IMPORT_MAGIC 0x41E00000u

#define KE_LINKERR -200
#define KE_ILLEGAL_OBJECT -201
#define KE_UNKNOWN_MODULE -202
#define KE_NOFILE -203
#define KE_LIBRARY_FOUND -212
#define KE_LIBRARY_NOTFOUND -213
#define KE_ILLEGAL_LIBRARY -214

#define MODULE_RESIDENT_END 0
#define MODULE_NO_RESIDENT_END 1
#define MODULE_REMOVABLE_END 2

typedef struct irx_export {
	u32 magic;
	struct irx_export *next;
	u16 version; // major << 8 | minor
	u16 mode;
	char name[8] __attribute__((nonstring)); // not NUL-terminated when 8 long
	void *fptrs[]; // ends with 0
} irx_export_t;

typedef struct irx_import {
	u32 magic;
	struct irx_import *next;
	u16 version;
	u16 mode;
	char name[8] __attribute__((nonstring));
	u32 stubs[]; // pairs: jump, "addiu zero, zero, n"; ends with 0, 0
} irx_import_t;

typedef struct {
	int id; // 0: free slot
	char name[32];
	u16 version;
	u8 *block; // sysmem block (module info area + text + data + bss)
	u32 text, text_size, data_size, bss_size;
	u32 entry, gp;
} module_t;

int export_missing(void);
void loadcore_init(void);
void hb_register_kernel_libraries(void); // src/iop/exports.c
void *hb_library_function(const char *name, int fno);
int hb_load_irx(const void *image, u32 size, module_t **out);
int hb_start_module(module_t *m, const char *path, const char *args, int arglen, int *result);
int hb_load_start_irx(const void *image, u32 size, const char *path, const char *args, int arglen, int *result);
int hb_load_start_module(const char *path, const char *args, int arglen, int *result);
module_t *hb_find_module(const char *name);

// loadcore library functions
void FlushIcache(void);
void FlushDcache(void);
int RegisterLibraryEntries(irx_export_t *exp);
int ReleaseLibraryEntries(irx_export_t *exp);
int LinkLibraryEntries(void *addr, int size);
int UnLinkLibraryEntries(void *addr, int size);
void *QueryLibraryEntryTable(irx_export_t *lib);

#endif
