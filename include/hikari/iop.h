// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef HIKARI_IOP_H
#define HIKARI_IOP_H

#include <hikari/types.h>

void iop_putc(char c);
void iop_puts(const char *s);
void iop_puthex(u32 v);

// SIF link (src/iop/sifcmd.c); libraries in <hikari/iop_sif.h>
void sif_init(void);     // wait for the EE, link up
void sif_cmd_init(void); // publish our command buffer, boot done
void iop_selftest(void);

// CD/DVD servers (src/iop/cdvd.c)
void cdvd_init(void);

// LOADFILE server (src/iop/loadfile.c)
void loadfile_init(void);

#endif
