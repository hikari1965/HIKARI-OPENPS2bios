// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - EE kernel main.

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
	gs_text_centered(360, 2, dim, "EE KERNEL ONLINE. GAME LOADER NOT WRITTEN YET.");
	gs_flush();
}

void kmain(void)
{
	sio_puts("\nHIKARI BIOS " HB_VERSION ": EE kernel started\n");
	log_romver();

	gs_init_ntsc();
	sio_puts("GS: NTSC 640x448 interlaced\n");

	draw_boot_screen();
	sio_puts("Boot screen drawn. EE idle.\n");

	for (;;) {
	}
}
