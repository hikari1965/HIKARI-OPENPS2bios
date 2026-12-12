// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef HIKARI_GS_H
#define HIKARI_GS_H

#include <hikari/types.h>

#define GS_WIDTH 640
#define GS_HEIGHT 448

typedef struct {
	u8 r, g, b;
} rgb_t;

// Reset the GS and set up a 640x448 interlaced NTSC display.
void gs_init_ntsc(void);

// Drawing. Calls queue GIF packets; gs_flush() sends them and waits.
void gs_gradient(int x0, int y0, int x1, int y1, rgb_t top, rgb_t bottom);
void gs_rect(int x0, int y0, int x1, int y1, rgb_t color);
void gs_flush(void);

// Text in the built-in 5x7 font, each font pixel 'scale' screen pixels wide.
int gs_text_width(const char *s, int scale);
void gs_text(int x, int y, int scale, rgb_t color, const char *s);
void gs_text_centered(int y, int scale, rgb_t color, const char *s);

#endif
