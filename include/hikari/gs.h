// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef HIKARI_GS_H
#define HIKARI_GS_H

#include <hikari/types.h>

#define GS_WIDTH 640
#define GS_HEIGHT 448

typedef struct {
	u8 r, g, b;
} rgb_t;

// SetGsCrt: reset the GS and set the video mode. mode 2 = NTSC, 3 = PAL;
// interlace 1 = interlaced; field 0 = FIELD mode, 1 = FRAME mode (the
// syscall's convention, which is the inverse of the SMODE2.FFMD bit).
void gs_set_crt(u32 interlace, u32 mode, u32 field);
void gs_put_imr(u64 imr);
void gs_reset(void); // once at boot, before SetGsCrt

// Set up a 640x448 framebuffer, display circuit 1 and the drawing
// environment, after the video mode has been set.
void gs_init_draw(void);

// Drawing. Calls queue GIF packets; gs_flush() sends them and waits.
void gs_gradient(int x0, int y0, int x1, int y1, rgb_t top, rgb_t bottom);
void gs_rect(int x0, int y0, int x1, int y1, rgb_t color);
void gs_flush(void);

// Text in the built-in 5x7 font, each font pixel 'scale' screen pixels wide.
int gs_text_width(const char *s, int scale);
void gs_text(int x, int y, int scale, rgb_t color, const char *s);
void gs_text_centered(int y, int scale, rgb_t color, const char *s);

#endif
