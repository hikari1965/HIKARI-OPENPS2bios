// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef HIKARI_SIO_H
#define HIKARI_SIO_H

#include <hikari/types.h>

void sio_putc(char c);
void sio_puts(const char *s);
void sio_puthex(u32 v);

#endif
