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
void sif_start(void); // interrupt handlers + RPC thread
void iop_selftest(void);
int sif_send_cmd(u32 cid, void *packet, u32 psize, const void *src, u32 ee_dest, u32 size);

// SIF RPC servers (src/iop/rpc.c). A server function gets the function
// number and the data the EE sent; it returns the data to send back.
typedef void *(*rpc_func_t)(int fno, void *buf, int size);
void rpc_init(void);
int rpc_register(u32 sid, rpc_func_t func, void *buf, void *cbuf);
void rpc_bind(const u32 *pkt);
void rpc_call(const u32 *pkt);

// CD/DVD servers (src/iop/cdvd.c)
void cdvd_init(void);

// LOADFILE server (src/iop/loadfile.c)
void loadfile_init(void);

#endif
