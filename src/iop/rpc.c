// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP side of SIF RPC: a table of servers built into the IOP
// kernel, answering the EE's RPC_BIND and RPC_CALL commands.
//
// Sources (behaviour only, no code copied): ps2sdk common/include/
// sifrpc-common.h for the packet layouts and ee/kernel/src/sifrpc.c for
// what the EE does with our RPC_END reply.
//
// Protocol, as the EE library expects it:
//  - BIND (words 4-8: rec_id, pkt_addr, rpc_id, client, server id).
//    Reply RPC_END with the server pointer and its receive buffer. The EE
//    keeps binding until the server pointer is non-zero, so an unknown id
//    gets server 0 (the game retries, as on a real IOP before the module
//    that owns the server has started).
//  - CALL (words 4-13: rec_id, pkt_addr, rpc_id, client, function number,
//    send size, EE receive buffer, receive size, mode, server). The send
//    data was DMA'd into the server's buffer before the packet arrived. Run
//    the server, then reply RPC_END with the result DMA'd to the EE first.
//
// RPC_END packet: header, rec_id, pkt_addr, rpc_id, client, command id
// (BIND or CALL), server, buffer, cbuffer.

#include <hikari/iop.h>
#include <hikari/iop_hw.h>
#include <hikari/libc.h>

#define CMD_RPC_END 0x80000008u
#define CMD_RPC_BIND 0x80000009u
#define CMD_RPC_CALL 0x8000000Au
#define MAX_SERVERS 16

typedef struct {
	u32 sid;
	rpc_func_t func;
	void *buf;      // receives the EE's send data
	void *cbuf;
} rpc_server_t;

static rpc_server_t servers[MAX_SERVERS];
static int nservers;

int rpc_register(u32 sid, rpc_func_t func, void *buf, void *cbuf)
{
	if (nservers >= MAX_SERVERS)
		return -1;
	servers[nservers].sid = sid;
	servers[nservers].func = func;
	servers[nservers].buf = buf;
	servers[nservers].cbuf = cbuf;
	nservers++;
	return 0;
}

static rpc_server_t *find(u32 sid)
{
	for (int i = 0; i < nservers; i++)
		if (servers[i].sid == sid)
			return &servers[i];
	return 0;
}

static void reply_end(const u32 *req, u32 cid, rpc_server_t *s, const void *data, u32 ee_dest, u32 size)
{
	u32 pkt[12] ALIGNED(16);
	memset(pkt, 0, sizeof(pkt));
	pkt[4] = req[4]; // rec_id
	pkt[5] = req[5]; // pkt_addr
	pkt[6] = req[6]; // rpc_id
	pkt[7] = req[7]; // client
	pkt[8] = cid;
	pkt[9] = s ? iop_phys(s) : 0;
	pkt[10] = s ? iop_phys(s->buf) : 0;
	pkt[11] = s ? iop_phys(s->cbuf) : 0;
	sif_send_cmd(CMD_RPC_END, pkt, sizeof(pkt), data, ee_dest, data ? size : 0);
}

static int quiet_unknown(u32 sid)
{
	// Log an unknown id once, not on every retry.
	static u32 last;
	if (sid == last)
		return 1;
	last = sid;
	return 0;
}

void rpc_bind(const u32 *pkt)
{
	u32 sid = pkt[8];
	rpc_server_t *s = find(sid);
	if (!s && !quiet_unknown(sid)) {
		iop_puts("RPC: bind to unknown server ");
		iop_puthex(sid);
		iop_puts(" (the EE will retry)\n");
	} else if (s) {
		iop_puts("RPC: bind ");
		iop_puthex(sid);
		iop_putc('\n');
	}
	reply_end(pkt, CMD_RPC_BIND, s, 0, 0, 0);
}

void rpc_call(const u32 *pkt)
{
	u32 fno = pkt[8], send_size = pkt[9], recvbuf = pkt[10], recv_size = pkt[11];
	rpc_server_t *s = 0;
	for (int i = 0; i < nservers; i++)
		if (iop_phys(&servers[i]) == pkt[13])
			s = &servers[i];
	if (!s) {
		iop_puts("RPC: call to unknown server ");
		iop_puthex(pkt[13]);
		iop_putc('\n');
		reply_end(pkt, CMD_RPC_CALL, 0, 0, 0, 0);
		return;
	}
#ifdef HB_TRACE_RPC
	{ // make TRACE=1: log calls (the first 300)
		static u32 logged;
		if (logged++ < 300) {
			iop_puts("RPC: call ");
			iop_puthex(s->sid);
			iop_puts(" function ");
			iop_puthex(fno);
			iop_puts(" send ");
			iop_puthex(send_size);
			iop_puts(" recv ");
			iop_puthex(recv_size);
			iop_puts(" mode ");
			iop_puthex(pkt[12]);
			iop_putc('\n');
		}
	}
#endif
	void *result = s->func(fno, s->buf, (int)send_size);
	if (!recvbuf || !recv_size)
		result = 0;
	reply_end(pkt, CMD_RPC_CALL, s, result, recvbuf, recv_size);
}

// --- Test server "HIKA": function 1 returns each word of the data + 1 -------

static u32 hika_buf[64] ALIGNED(16);

static void *hika_server(int fno, void *buf, int size)
{
	u32 *w = buf;
	if (fno == 1)
		for (int i = 0; i < size / 4 && i < 64; i++)
			w[i] += 1;
	return buf;
}

void rpc_init(void)
{
	rpc_register(0x48494B41u, hika_server, hika_buf, 0); // "HIKA"
}
