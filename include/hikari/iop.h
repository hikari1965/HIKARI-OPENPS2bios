// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef HIKARI_IOP_H
#define HIKARI_IOP_H

#include <hikari/types.h>

void iop_putc(char c);
void iop_puts(const char *s);
void iop_puthex(u32 v);

// SIF (src/iop/sif.c)
void sif_init(void);
void sif_cmd_init(void);
void sif_poll(void);
int sif_send_cmd(u32 cid, void *packet, u32 psize, const void *src, u32 ee_dest, u32 size);

#endif
