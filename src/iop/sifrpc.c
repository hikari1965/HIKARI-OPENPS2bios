// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - sifcmd, RPC layer: servers (the EE binds and calls them),
// the IOP as an RPC client of the EE, and "get other data" transfers.
//
// Sources (behaviour only, no code copied): ps2sdk common/include/
// sifrpc-common.h (packet and structure layouts, which are the binary
// interface of game modules), iop/system/sifcmd/src/sifrpc.c (an open
// reimplementation: binds answered from the SIF1 interrupt, calls queued
// on the server's queue and its thread woken, sceSifRpcLoop sleeping
// when the queue is empty, rmode 0 replies written straight into the
// EE's packet) and ee/kernel/src/sifrpc.c (what the EE expects back).
// Our own code.
//
// Protocol:
//  - BIND (rec_id, pkt_addr, rpc_id, client, server id): reply RPC_END with
//    the server and its receive buffer, or server 0 if no such server is
//    registered yet (the EE retries).
//  - CALL (rec_id, pkt_addr, rpc_id, client, function, send size, EE
//    receive buffer, receive size, rmode, server): the send data has
//    already been DMA'd into the server's buffer. The server's thread runs
//    the function. rmode 1: reply RPC_END (with the result data first);
//    rmode 0 (the EE does not wait and has no end function): the result
//    and a finished packet go straight into the EE's packet at pkt_addr.
//  - RDATA (rec_id, pkt_addr, rpc_id, receive record, src, dest, size): the
//    EE asks for IOP memory; reply RPC_END with that data.

#include <hikari/iop.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_sif.h>
#include <hikari/libc.h>

#define NREPLY 32  // reply packets in flight
#define NCLIENT 32 // IOP client requests in flight (one event flag bit each)
#define PKT_SIZE 64

typedef struct {
	u32 w[PKT_SIZE / 4];
} ALIGNED(16) pkt_t;

static pkt_t replies[NREPLY];
static u32 next_reply;
static pkt_t client_pkts[NCLIENT];
static u32 client_busy; // bit per client packet
static u32 client_gp[NCLIENT];
static int client_ef;
static u32 next_rpc_id = 1;
static sif_rpc_queue_t *queues; // all queues, in registration order

static sif_rpc_end_pkt_t *get_reply(void)
{
	u32 s = intr_save();
	pkt_t *p = &replies[next_reply++ % NREPLY];
	intr_restore(s);
	memset(p, 0, sizeof(*p));
	return (sif_rpc_end_pkt_t *)p;
}

static void copy_ids(sif_rpc_end_pkt_t *r, const u32 *req)
{
	r->rec_id = (int)req[4];
	r->pkt_addr = (void *)req[5];
	r->rpc_id = (int)req[6];
}

// --- Serving the EE ----------------------------------------------------------------

static sif_rpc_server_t *find_server(int sid)
{
	for (sif_rpc_queue_t *q = queues; q; q = q->next)
		for (sif_rpc_server_t *s = q->link; s; s = s->link)
			if (s->sid == sid)
				return s;
	return 0;
}

// Extra data of a reply that waits for room in the SIF queue.
static struct {
	void *src, *dest;
	int size;
} retry_data[NREPLY];

static unsigned int retry_send(void *arg)
{
	sif_rpc_end_pkt_t *r = arg;
	int i = (int)((pkt_t *)r - replies);
	return isceSifSendCmd((int)SIF_CMD_RPC_END, r, PKT_SIZE, retry_data[i].src, retry_data[i].dest,
	                      retry_data[i].size)
	           ? 0
	           : 0xF000;
}

// Interrupt context: send, or try again from an alarm if the queue is full.
static void send_end_from_intr(sif_rpc_end_pkt_t *r, void *src, void *dest, int size)
{
	if (isceSifSendCmd((int)SIF_CMD_RPC_END, r, PKT_SIZE, src, dest, size))
		return;
	int i = (int)((pkt_t *)r - replies);
	retry_data[i].src = src;
	retry_data[i].dest = dest;
	retry_data[i].size = size;
	iop_sys_clock_t c = { 0xF000, 0 };
	iSetAlarm(&c, retry_send, r);
}

static void req_bind(void *data, void *harg)
{
	(void)harg;
	const sif_rpc_bind_pkt_t *b = data;
	sif_rpc_server_t *s = find_server(b->sid);
	sif_rpc_end_pkt_t *r = get_reply();
	copy_ids(r, data);
	r->client = b->client;
	r->cid = SIF_CMD_RPC_BIND;
	r->server = s;
	r->buf = s ? s->buf : 0;
	r->cbuf = s ? s->cbuf : 0;
#ifdef HB_TRACE_RPC
	iop_puts(s ? "RPC: bind " : "RPC: bind to unknown server ");
	iop_puthex((u32)b->sid);
	iop_putc('\n');
#else
	if (!s) { // log an unknown id once, not on every retry
		static int last;
		if (b->sid != last) {
			last = b->sid;
			iop_puts("RPC: bind to unknown server ");
			iop_puthex((u32)b->sid);
			iop_puts(" (the EE will retry)\n");
		}
	} else {
		iop_puts("RPC: bind ");
		iop_puthex((u32)b->sid);
		iop_putc('\n');
	}
#endif
	send_end_from_intr(r, 0, 0, 0);
}

static int valid_server(const sif_rpc_server_t *s)
{
	for (sif_rpc_queue_t *q = queues; q; q = q->next)
		for (sif_rpc_server_t *t = q->link; t; t = t->link)
			if (t == s)
				return 1;
	return 0;
}

static void req_call(void *data, void *harg)
{
	(void)harg;
	const sif_rpc_call_pkt_t *c = data;
	sif_rpc_server_t *s = c->server;
	if (!valid_server(s)) {
		iop_puts("RPC: call to unknown server ");
		iop_puthex((u32)s);
		iop_putc('\n');
		sif_rpc_end_pkt_t *r = get_reply(); // answer, so the EE does not hang
		copy_ids(r, data);
		r->client = c->client;
		r->cid = SIF_CMD_RPC_CALL;
		send_end_from_intr(r, 0, 0, 0);
		return;
	}
	sif_rpc_queue_t *q = s->base;
	s->pkt_addr = c->pkt_addr;
	s->client = c->client;
	s->fno = c->fno;
	s->size = c->send_size;
	s->recvbuf = c->recvbuf;
	s->rsize = c->recv_size;
	s->rmode = c->rmode;
	s->rid = c->rec_id;
	s->next = 0;
	if (q->start)
		q->end->next = s;
	else
		q->start = s;
	q->end = s;
	if (q->thread_id > 0 && !q->active)
		iWakeupThread(q->thread_id);
}

static void req_rdata(void *data, void *harg)
{
	(void)harg;
	const sif_rpc_rdata_pkt_t *d = data;
	sif_rpc_end_pkt_t *r = get_reply();
	copy_ids(r, data);
	r->client = d->recv;
	r->cid = SIF_CMD_RPC_RDATA;
	r->server = d->src;
	r->buf = d->dest;
	r->cbuf = (void *)d->size;
	send_end_from_intr(r, d->src, d->dest, d->size);
}

void sceSifSetRpcQueue(sif_rpc_queue_t *qd, int thread_id)
{
	u32 s = intr_save();
	qd->thread_id = thread_id;
	qd->active = 0;
	qd->link = qd->start = qd->end = 0;
	qd->next = 0;
	sif_rpc_queue_t **p = &queues;
	while (*p)
		p = &(*p)->next;
	*p = qd;
	intr_restore(s);
}

void sceSifRegisterRpc(sif_rpc_server_t *sd, int sid, sif_rpc_func_t func, void *buf, sif_rpc_func_t cfunc,
                       void *cbuf, sif_rpc_queue_t *qd)
{
	u32 s = intr_save();
	sd->sid = sid;
	sd->func = func;
	sd->buf = buf;
	sd->cfunc = cfunc;
	sd->cbuf = cbuf;
	sd->link = sd->next = 0;
	sd->base = qd;
	sif_rpc_server_t **p = &qd->link;
	while (*p)
		p = &(*p)->link;
	*p = sd;
	intr_restore(s);
}

sif_rpc_server_t *sceSifRemoveRpc(sif_rpc_server_t *sd, sif_rpc_queue_t *qd)
{
	u32 s = intr_save();
	for (sif_rpc_server_t **p = &qd->link; *p; p = &(*p)->link) {
		if (*p == sd) {
			*p = sd->link;
			intr_restore(s);
			return sd;
		}
	}
	intr_restore(s);
	return 0;
}

sif_rpc_queue_t *sceSifRemoveRpcQueue(sif_rpc_queue_t *qd)
{
	u32 s = intr_save();
	for (sif_rpc_queue_t **p = &queues; *p; p = &(*p)->next) {
		if (*p == qd) {
			*p = qd->next;
			intr_restore(s);
			return qd;
		}
	}
	intr_restore(s);
	return 0;
}

sif_rpc_server_t *sceSifGetNextRequest(sif_rpc_queue_t *qd)
{
	u32 s = intr_save();
	sif_rpc_server_t *sd = qd->start;
	qd->active = sd != 0;
	if (sd)
		qd->start = sd->next;
	intr_restore(s);
	return sd;
}

void sceSifExecRequest(sif_rpc_server_t *sd)
{
#ifdef HB_TRACE_RPC
	{ // make TRACE=1: log calls (the first 300)
		static u32 logged;
		if (logged++ < 300) {
			iop_puts("RPC: call ");
			iop_puthex((u32)sd->sid);
			iop_puts(" function ");
			iop_puthex((u32)sd->fno);
			iop_puts(" send ");
			iop_puthex((u32)sd->size);
			iop_puts(" recv ");
			iop_puthex((u32)sd->rsize);
			iop_puts(" mode ");
			iop_puthex((u32)sd->rmode);
			iop_putc('\n');
		}
	}
#endif
	// Called by the queue's own thread: the module's gp is already set.
	void *result = sd->func(sd->fno, sd->buf, sd->size);
	int rsize = result && sd->recvbuf ? sd->rsize : 0;
	sif_rpc_end_pkt_t *r = get_reply();
	r->client = sd->client;
	r->cid = SIF_CMD_RPC_CALL;
	if (sd->rmode || !sd->pkt_addr) {
		r->rec_id = sd->rid;
		r->pkt_addr = sd->pkt_addr;
		r->server = sd;
		r->buf = sd->buf;
		r->cbuf = sd->cbuf;
		while (!sceSifSendCmd((int)SIF_CMD_RPC_END, r, PKT_SIZE, result, sd->recvbuf, rsize))
			DelayThread(100);
		return;
	}
	// rmode 0: the result, then a finished packet over the EE's own packet
	// (rec_id and rpc_id 0 = "free"), without interrupting the EE.
	r->hdr.size = PKT_SIZE;
	r->hdr.cid = (int)SIF_CMD_RPC_END;
	sif_dma_transfer_t t[2];
	int n = 0;
	if (rsize > 0) {
		t[n].src = result;
		t[n].dest = sd->recvbuf;
		t[n].size = rsize;
		t[n].attr = 0;
		n++;
	}
	t[n].src = r;
	t[n].dest = sd->pkt_addr;
	t[n].size = PKT_SIZE;
	t[n].attr = 0;
	n++;
	while (!sceSifSetDma(t, n))
		DelayThread(100);
}

void sceSifRpcLoop(sif_rpc_queue_t *qd)
{
	for (;;) {
		sif_rpc_server_t *sd = sceSifGetNextRequest(qd);
		if (sd)
			sceSifExecRequest(sd);
		else
			SleepThread();
	}
}

// --- The IOP as a client of the EE -------------------------------------------------

static sif_rpc_end_pkt_t *client_packet(int *slot)
{
	u32 s = intr_save();
	for (int i = 0; i < NCLIENT; i++) {
		if (!(client_busy & (1u << i))) {
			client_busy |= 1u << i;
			client_gp[i] = iop_get_gp();
			sif_rpc_end_pkt_t *p = (sif_rpc_end_pkt_t *)&client_pkts[i];
			memset(p, 0, PKT_SIZE);
			p->rec_id = i << 16 | 6; // slot, "allocated" bit 2 (as the SDK marks it)
			p->pkt_addr = p;
			p->rpc_id = (int)next_rpc_id++;
			intr_restore(s);
			*slot = i;
			return p;
		}
	}
	intr_restore(s);
	return 0;
}

static void client_free(int slot)
{
	u32 s = intr_save();
	sif_rpc_end_pkt_t *p = (sif_rpc_end_pkt_t *)&client_pkts[slot];
	p->rpc_id = 0;
	p->rec_id &= ~2;
	client_busy &= ~(1u << slot);
	intr_restore(s);
}

static int slot_of(const void *pkt)
{
	u32 off = (u32)pkt - (u32)client_pkts;
	return off < sizeof(client_pkts) ? (int)(off / PKT_SIZE) : -1;
}

// The EE answered one of our requests.
static void req_end(void *data, void *harg)
{
	(void)harg;
	const sif_rpc_end_pkt_t *e = data;
	sif_rpc_client_t *cd = e->client;
	if (!cd)
		return;
	int slot = slot_of(cd->hdr.pkt_addr);
	if (e->cid == SIF_CMD_RPC_CALL) {
		if (cd->end_function)
			iop_call_gp((void *)cd->end_function, (u32)cd->end_param, 0, slot >= 0 ? client_gp[slot] : 0);
	} else if (e->cid == SIF_CMD_RPC_BIND) {
		cd->server = e->server;
		cd->buf = e->buf;
	}
	if (slot >= 0) {
		int wait = cd->hdr.sema_id >= 0;
		client_free(slot);
		if (wait)
			iSetEventFlag(client_ef, 1u << slot);
	}
	cd->hdr.pkt_addr = 0;
}

// Send a request; wait for its RPC_END unless NOWAIT.
static int client_send(sif_rpc_header_t *h, sif_rpc_end_pkt_t *p, int slot, u32 cid, int mode, void *src,
                       void *dest, int size)
{
	h->pkt_addr = p;
	h->rpc_id = (u32)p->rpc_id;
	h->sema_id = mode & SIF_RPC_M_NOWAIT ? -1 : slot;
	ClearEventFlag(client_ef, ~(1u << slot));
	if (!sceSifSendCmd((int)cid, p, PKT_SIZE, src, dest, size)) {
		client_free(slot);
		return -2;
	}
	if (!(mode & SIF_RPC_M_NOWAIT))
		WaitEventFlag(client_ef, 1u << slot, WEF_AND, 0);
	return 0;
}

int sceSifBindRpc(sif_rpc_client_t *cd, int sid, int mode)
{
	int slot;
	cd->command = 0;
	cd->server = 0;
	sif_rpc_bind_pkt_t *p = (sif_rpc_bind_pkt_t *)client_packet(&slot);
	if (!p)
		return -1;
	p->client = cd;
	p->sid = sid;
	return client_send(&cd->hdr, (sif_rpc_end_pkt_t *)p, slot, SIF_CMD_RPC_BIND, mode, 0, 0, 0);
}

int sceSifCallRpc(sif_rpc_client_t *cd, int fno, int mode, void *send, int ssize, void *recv, int rsize,
                  sif_rpc_end_func_t end, void *end_param)
{
	int slot;
	sif_rpc_call_pkt_t *p = (sif_rpc_call_pkt_t *)client_packet(&slot);
	if (!p)
		return -1;
	cd->end_function = end;
	cd->end_param = end_param;
	p->client = cd;
	p->fno = fno;
	p->send_size = ssize;
	p->recvbuf = recv;
	p->recv_size = rsize;
	p->rmode = mode & SIF_RPC_M_NOWAIT ? end != 0 : 1;
	p->server = cd->server;
	return client_send(&cd->hdr, (sif_rpc_end_pkt_t *)p, slot, SIF_CMD_RPC_CALL, mode, send, cd->buf, ssize);
}

int sceSifGetOtherData(sif_rpc_receive_t *rd, void *src, void *dest, int size, int mode)
{
	int slot;
	sif_rpc_rdata_pkt_t *p = (sif_rpc_rdata_pkt_t *)client_packet(&slot);
	if (!p)
		return -1;
	p->recv = rd;
	p->src = src;
	p->dest = dest;
	p->size = size;
	return client_send(&rd->hdr, (sif_rpc_end_pkt_t *)p, slot, SIF_CMD_RPC_RDATA, mode, 0, 0, 0);
}

// 1 while a request is still waiting for its answer.
int sceSifCheckStatRpc(sif_rpc_client_t *cd)
{
	const sif_rpc_end_pkt_t *p = cd->hdr.pkt_addr;
	return p && (u32)p->rpc_id == cd->hdr.rpc_id && (p->rec_id & 2);
}

// The kernel answers INIT_CMD itself (src/iop/sifcmd.c); a module waits
// until the EE has started RPC.
void sceSifInitRpc(int mode)
{
	(void)mode;
	sceSifInitCmd();
	WaitEventFlag(GetSystemStatusFlag(), SSF_RPC_INIT, WEF_AND, 0);
}

// Debugging: list every registered server and its queue's thread.
void hb_rpc_dump(void)
{
	for (sif_rpc_queue_t *q = queues; q; q = q->next) {
		for (sif_rpc_server_t *s = q->link; s; s = s->link) {
			iop_puts("RPC: server ");
			iop_puthex((u32)s->sid);
			iop_puts(" thread ");
			iop_puthex((u32)q->thread_id);
			iop_putc('\n');
		}
	}
}

// --- Kernel servers ------------------------------------------------------------------

#define MAX_KQUEUES 8
#define MAX_KSERVERS 16
static sif_rpc_queue_t kqueues[MAX_KQUEUES];
static int nkqueues;
static sif_rpc_server_t kservers[MAX_KSERVERS];
static int nkservers;

static void kqueue_thread(void *arg)
{
	sceSifRpcLoop(arg);
}

sif_rpc_queue_t *hb_rpc_queue(int priority)
{
	if (nkqueues >= MAX_KQUEUES)
		return 0;
	sif_rpc_queue_t *q = &kqueues[nkqueues++];
	iop_thread_t tp = { 0x02000000, 0, kqueue_thread, 0x1000, (u32)priority };
	int tid = CreateThread(&tp);
	sceSifSetRpcQueue(q, tid);
	StartThread(tid, q);
	return q;
}

int hb_rpc_register(sif_rpc_queue_t *q, u32 sid, sif_rpc_func_t func, void *buf)
{
	if (!q || nkservers >= MAX_KSERVERS)
		return -1;
	sceSifRegisterRpc(&kservers[nkservers++], (int)sid, func, buf, 0, 0, q);
	return 0;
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

sif_rpc_queue_t *hb_kernel_queue;

void sifrpc_init(void)
{
	iop_event_t ep = { EA_MULTI, 0, 0 };
	client_ef = CreateEventFlag(&ep);
	sceSifAddCmdHandler((int)SIF_CMD_RPC_END, req_end, 0);
	sceSifAddCmdHandler((int)SIF_CMD_RPC_BIND, req_bind, 0);
	sceSifAddCmdHandler((int)SIF_CMD_RPC_CALL, req_call, 0);
	sceSifAddCmdHandler((int)SIF_CMD_RPC_RDATA, req_rdata, 0);
	hb_kernel_queue = hb_rpc_queue(10);
	hb_rpc_register(hb_kernel_queue, 0x48494B41u, hika_server, hika_buf); // "HIKA"
}
