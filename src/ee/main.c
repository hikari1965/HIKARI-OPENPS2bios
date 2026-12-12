// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - EE kernel main.

#include <hikari/ee_exception.h>
#include <hikari/gs.h>
#include <hikari/romdir.h>
#include <hikari/sio.h>

void kmain(void);

static void log_romver(void)
{
	romfile_t romver;

	if (romdir_find(ROM0_BASE, "ROMVER", &romver) != 0) {
		sio_puts("ROMVER: missing\n");
		return;
	}
	sio_puts("ROMVER: ");
	const char *s = romver.data;
	for (u32 i = 0; i < romver.size && s[i] != '\n'; i++)
		sio_putc(s[i]);
	sio_putc('\n');
}

static void draw_boot_screen(void)
{
	const rgb_t sky_top = { 0x10, 0x16, 0x3A };
	const rgb_t sky_bottom = { 0x02, 0x02, 0x08 };
	const rgb_t light = { 0xFF, 0xF4, 0xD8 };
	const rgb_t gold = { 0xFF, 0xC4, 0x5A };
	const rgb_t dim = { 0x8A, 0x92, 0xB8 };

	gs_gradient(0, 0, GS_WIDTH, GS_HEIGHT, sky_top, sky_bottom);

	gs_text_centered(150, 7, light, "HIKARI");
	gs_rect(200, 212, 440, 215, gold);
	gs_text_centered(232, 3, gold, "BIOS");

	gs_text_centered(330, 2, dim, "VERSION " HB_VERSION " - FREE SOFTWARE (GPL-3.0)");
	gs_text_centered(360, 2, dim, "EE KERNEL + SYSCALLS ONLINE. NO GAME LOADER YET.");
	gs_flush();
}

// Calls the kernel the way a game does (SYSCALL instruction) and checks
// the results, so every boot exercises the exception path.
static int self_test(void)
{
	int failures = 0;

	sio_puts("Self-test: syscalls\n");
	if (ee_syscall(127, 0, 0, 0, 0) != 32 * 1024 * 1024) {
		sio_puts("  FAIL GetMemorySize\n");
		failures++;
	}
	s32 old = ee_syscall(113, 0xFF00, 0, 0, 0); // GsPutIMR
	if (ee_syscall(112, 0, 0, 0, 0) != 0xFF00 || old != 0x7F00) {
		sio_puts("  FAIL GsPutIMR/GsGetIMR\n");
		failures++;
	}
	ee_syscall(113, 0x7F00, 0, 0, 0);
	ee_syscall(117, (u32) "  _print works: %s %d 0x%x\n", (u32) "ok", (u32)-42, 0xBEEF);
	ee_syscall(32, 0x1234, 0, 0, 0);  // CreateThread: not written yet, logs once
	ee_syscall(-32, 0x5678, 0, 0, 0); // same number again: stays quiet
	sio_puts(failures ? "Self-test: FAILED\n" : "Self-test: passed\n");
	return failures;
}

void kmain(void)
{
	sio_puts("\nHIKARI BIOS " HB_VERSION ": EE kernel started\n");
	log_romver();

	ee_exceptions_install();
	sio_puts("Exception vectors installed\n");

	// Set the video mode through the syscall, as games do; PCSX2 watches
	// SetGsCrt to pick its output timing.
	ee_syscall(2, 1 /* interlaced */, 2 /* NTSC */, 1 /* FRAME mode */, 0);
	gs_init_draw();
	sio_puts("GS: NTSC 640x448 interlaced\n");

	self_test();
	draw_boot_screen();
	sio_puts("Boot screen drawn. EE idle.\n");

	for (;;) {
	}
}
