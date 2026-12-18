// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - the IOP's SIF libraries as modules see them: sifman (SIF
// DMA to the EE, flag registers), sifcmd (command packets, software
// registers, RPC) and vblank.
//
// Function names, arguments and the structure layouts below are the
// binary interface game modules are compiled against; they follow
// ps2sdk's open headers (iop/system/{sifman,sifcmd,vblank}/include,
// common/include/sif{cmd,rpc}-common.h). The code is our own
// (src/iop/sifman.c, sifcmd.c, sifrpc.c, vblank.c).
#ifndef HIKARI_IOP_SIF_H
#define HIKARI_IOP_SIF_H

#include <hikari/types.h>

// --- sifman -------------------------------------------------------------------

typedef struct {
	void *src;
	void *dest;
	int size;
	int attr;
} sif_dma_transfer_t;

#define SIF_DMA_INT_I 0x02 // interrupt the IOP when this block is sent
#define SIF_DMA_INT_O 0x04 // interrupt the EE when this block arrives

void sceSifDma2Init(void);
void sceSifInit(void);
void sceSifSetDChain(void);
int sceSifSetDma(sif_dma_transfer_t *dmat, int count);
int sceSifDmaStat(int trid);
void sceSifSetOneDma(sif_dma_transfer_t dmat);
void sceSifSendSync(void);
int sceSifIsSending(void);
void sceSifDma0Transfer(void *addr, int size, int mode);
void sceSifDma0Sync(void);
int sceSifDma0Sending(void);
void sceSifDma1Transfer(void *addr, int size, int mode);
void sceSifDma1Sync(void);
int sceSifDma1Sending(void);
u32 sceSifGetMSFlag(void);
u32 sceSifSetMSFlag(u32 val);
u32 sceSifGetSMFlag(void);
u32 sceSifSetSMFlag(u32 val);
u32 sceSifGetMainAddr(void);
u32 sceSifGetSubAddr(void);
u32 sceSifSetSubAddr(u32 addr);
void sceSifIntrMain(void);
int sceSifCheckInit(void);
void sceSifSetDmaIntrHandler(void (*handler)(void *arg), void *arg);
void sceSifResetDmaIntrHandler(void);
u32 sceSifSetDmaIntr(sif_dma_transfer_t *dmat, int count, void (*cb)(void *arg), void *arg);

// --- sifcmd: command packets ---------------------------------------------------

typedef struct {
	u32 size; // bits 0-7: packet size, bits 8-31: extra data size
	void *dest;
	int cid;
	u32 opt;
} sif_cmd_header_t;

typedef void (*sif_cmd_handler_t)(void *data, void *harg);

typedef struct {
	sif_cmd_handler_t handler;
	void *harg;
} sif_cmd_handler_data_t;

#define SIF_CMD_SYS 0x80000000u
#define SIF_CMD_CHANGE_SADDR (SIF_CMD_SYS | 0)
#define SIF_CMD_SET_SREG (SIF_CMD_SYS | 1)
#define SIF_CMD_INIT_CMD (SIF_CMD_SYS | 2)
#define SIF_CMD_RESET_CMD (SIF_CMD_SYS | 3)
#define SIF_CMD_RPC_END (SIF_CMD_SYS | 8)
#define SIF_CMD_RPC_BIND (SIF_CMD_SYS | 9)
#define SIF_CMD_RPC_CALL (SIF_CMD_SYS | 10)
#define SIF_CMD_RPC_RDATA (SIF_CMD_SYS | 12)

// System status event flag bits (GetSystemStatusFlag)
#define SSF_CMD_INIT 0x100 // the EE sent INIT_CMD (its command buffer)
#define SSF_VBLANK 0x200   // the first VBlank interrupt happened
#define SSF_RPC_INIT 0x800 // the EE started RPC

void sceSifInitCmd(void);
void sceSifExitCmd(void);
u32 sceSifGetSreg(int reg);
void sceSifSetSreg(int reg, u32 value);
void sceSifSetCmdBuffer(sif_cmd_handler_data_t *db, int size);
void sceSifSetSysCmdBuffer(void *db, int size);
void sceSifAddCmdHandler(int cid, sif_cmd_handler_t handler, void *harg);
void sceSifRemoveCmdHandler(int cid);
u32 sceSifSendCmd(int cid, void *packet, int psize, void *src, void *dest, int size);
u32 isceSifSendCmd(int cid, void *packet, int psize, void *src, void *dest, int size);
void sceSifSetSif1CB(void (*func)(void *arg), void *arg);
void sceSifClearSif1CB(void);
u32 sceSifSendCmdIntr(int cid, void *packet, int psize, void *src, void *dest, int size,
                      void (*cb)(void *arg), void *arg);
u32 isceSifSendCmdIntr(int cid, void *packet, int psize, void *src, void *dest, int size,
                       void (*cb)(void *arg), void *arg);

// --- sifcmd: RPC ---------------------------------------------------------------

#define SIF_RPC_M_NOWAIT 0x01
#define SIF_RPC_M_NOWBDC 0x02

typedef void *(*sif_rpc_func_t)(int fno, void *buf, int size);
typedef void (*sif_rpc_end_func_t)(void *param);

struct sif_rpc_client;
struct sif_rpc_queue;

// Packets on the wire (words 0-3 are the command header).
typedef struct {
	sif_cmd_header_t hdr;
	int rec_id;
	void *pkt_addr;
	int rpc_id;
	struct sif_rpc_client *client;
	u32 cid;
	struct sif_rpc_server *server;
	void *buf, *cbuf;
} sif_rpc_end_pkt_t;

typedef struct {
	sif_cmd_header_t hdr;
	int rec_id;
	void *pkt_addr;
	int rpc_id;
	struct sif_rpc_client *client;
	int sid;
} sif_rpc_bind_pkt_t;

typedef struct {
	sif_cmd_header_t hdr;
	int rec_id;
	void *pkt_addr;
	int rpc_id;
	struct sif_rpc_client *client;
	int fno;
	int send_size;
	void *recvbuf;
	int recv_size;
	int rmode;
	struct sif_rpc_server *server;
} sif_rpc_call_pkt_t;

typedef struct {
	sif_cmd_header_t hdr;
	int rec_id;
	void *pkt_addr;
	int rpc_id;
	void *recv; // the asker's receive record
	void *src, *dest;
	int size;
} sif_rpc_rdata_pkt_t;

// Owned by the module that registers the server (17 words).
typedef struct sif_rpc_server {
	int sid;
	sif_rpc_func_t func;
	void *buf;
	int size;
	sif_rpc_func_t cfunc;
	void *cbuf;
	int size2;
	struct sif_rpc_client *client;
	void *pkt_addr;
	int fno;
	void *recvbuf;
	int rsize;
	int rmode;
	int rid;
	struct sif_rpc_server *link; // next server of the same queue
	struct sif_rpc_server *next; // next pending request of the queue
	struct sif_rpc_queue *base;
} sif_rpc_server_t;

typedef struct {
	void *pkt_addr;
	u32 rpc_id;
	int sema_id;
	u32 mode;
} sif_rpc_header_t;

typedef struct sif_rpc_client {
	sif_rpc_header_t hdr;
	u32 command;
	void *buf, *cbuf;
	sif_rpc_end_func_t end_function;
	void *end_param;
	sif_rpc_server_t *server;
} sif_rpc_client_t;

typedef struct {
	sif_rpc_header_t hdr;
	void *src, *dest;
	int size;
} sif_rpc_receive_t;

typedef struct sif_rpc_queue {
	int thread_id;
	int active;
	sif_rpc_server_t *link;  // registered servers
	sif_rpc_server_t *start; // pending requests
	sif_rpc_server_t *end;
	struct sif_rpc_queue *next;
} sif_rpc_queue_t;

void sceSifInitRpc(int mode);
int sceSifBindRpc(sif_rpc_client_t *cd, int sid, int mode);
int sceSifCallRpc(sif_rpc_client_t *cd, int fno, int mode, void *send, int ssize, void *recv, int rsize,
                  sif_rpc_end_func_t end, void *end_param);
void sceSifRegisterRpc(sif_rpc_server_t *sd, int sid, sif_rpc_func_t func, void *buf, sif_rpc_func_t cfunc,
                       void *cbuf, sif_rpc_queue_t *qd);
int sceSifCheckStatRpc(sif_rpc_client_t *cd);
void sceSifSetRpcQueue(sif_rpc_queue_t *qd, int thread_id);
sif_rpc_server_t *sceSifGetNextRequest(sif_rpc_queue_t *qd);
void sceSifExecRequest(sif_rpc_server_t *sd);
void sceSifRpcLoop(sif_rpc_queue_t *qd);
int sceSifGetOtherData(sif_rpc_receive_t *rd, void *src, void *dest, int size, int mode);
sif_rpc_server_t *sceSifRemoveRpc(sif_rpc_server_t *sd, sif_rpc_queue_t *qd);
sif_rpc_queue_t *sceSifRemoveRpcQueue(sif_rpc_queue_t *qd);

// --- vblank --------------------------------------------------------------------

void *GetVblankInternalData(void);
void WaitVblankStart(void);
void WaitVblankEnd(void);
void WaitVblank(void);
void WaitNonVblank(void);
int RegisterVblankHandler(int edge, int priority, int (*handler)(void *arg), void *arg);
int ReleaseVblankHandler(int edge, int (*handler)(void *arg));

// --- Kernel internals ------------------------------------------------------------

void sifman_init(void); // SIF0 queue + interrupt (after intr_init)
void sifman_set_inited(void);
void sifcmd_init(void); // command handlers + SIF1 interrupt
void sifrpc_init(void);
void vblank_init(void);
// Our own RPC servers: hb_rpc_queue makes a queue served by a new kernel
// thread (sceSifRpcLoop); hb_rpc_register adds a server to it.
sif_rpc_queue_t *hb_rpc_queue(int priority);
int hb_rpc_register(sif_rpc_queue_t *q, u32 sid, sif_rpc_func_t func, void *buf);
void hb_rpc_dump(void);

#endif
