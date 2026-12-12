// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef HIKARI_FONT_H
#define HIKARI_FONT_H

#include <hikari/types.h>

#define FONT_W 5
#define FONT_H 7

// Seven rows for 'c'; bit 4 of each row is the leftmost pixel. Lowercase
// letters use the uppercase glyphs; unknown characters draw as blank.
const u8 *font_glyph(char c);

#endif
