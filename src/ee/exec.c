// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - ExecPS2 / LoadExecPS2.
//
// ExecPS2(entry, gp, argc, argv): start code already in memory.
// LoadExecPS2(filename, argc, argv): load an ELF, then ExecPS2 it.
// Only rom0: files can be loaded so far; cdrom0: and host: need the IOP
// (roadmap phase 2-3) and are logged as unsupported.

#include <hikari/ee_exception.h>
#include <hikari/elf.h>
#include <hikari/romdir.h>
#include <hikari/sio.h>

#define A(i) syscall_arg(f, (i))
#define MAX_ARGS 15

static int starts_with(const char *s, const char *prefix)
{
	while (*prefix)
		if (*s++ != *prefix++)
			return 0;
	return 1;
}

static s32 load_exec(ee_frame_t *f, const char *path, s32 argc, const char *const *argv)
{
	const char *args[MAX_ARGS + 1];
	romfile_t file;
	u32 entry;

	sio_puts("LoadExecPS2: ");
	sio_puts(path);
	sio_putc('\n');
	if (!starts_with(path, "rom0:")) {
		sio_puts("  only rom0: is supported so far\n");
		return -1;
	}
	if (romdir_find(ROM0_BASE, path + 5, &file) != 0) {
		sio_puts("  file not found in ROMDIR\n");
		return -1;
	}
	int err = elf_load(file.data, file.size, &entry);
	if (err != 0) {
		sio_puts("  not a loadable ELF, error ");
		sio_puthex((u32)err);
		sio_putc('\n');
		return -1;
	}

	// argv[0] is the path, as with the retail kernel's ELF loader.
	args[0] = path;
#ifdef HB_BOOT_ARGV0
	// Experiments (make BOOTARGV0=...): a disc's program packed as
	// rom0:BOOTELF sees the path a real disc boot gives it, because games
	// choose CD or development-host file access from argv[0].
	if (starts_with(path, "rom0:BOOTELF"))
		args[0] = HB_BOOT_ARGV0;
#endif
	s32 n = 1;
	for (s32 i = 0; i < argc && n <= MAX_ARGS; i++)
		args[n++] = argv[i];

	sio_puts("  entry ");
	sio_puthex(entry);
	sio_putc('\n');
	intc_reset();
	syscalls_reset_user();
	threads_exec(f, entry, 0, n, args);
	return 0; // not seen by the caller: the frame now belongs to the new program
}

s32 sys_exec_call(u32 n, ee_frame_t *f, int *handled)
{
	*handled = 1;
	switch (n) {
	case 6: // LoadExecPS2(filename, argc, argv)
		return load_exec(f, (const char *)A(0), (s32)A(1), (const char *const *)A(2));
	case 7: // ExecPS2(entry, gp, argc, argv)
		intc_reset();
		syscalls_reset_user();
		threads_exec(f, A(0), A(1), (s32)A(2), (const char *const *)A(3));
		return 0;
	}
	*handled = 0;
	return 0;
}
