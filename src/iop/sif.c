// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP side of the SIF: start-up hand-shake, receiving commands
// from the EE (SIF1, IOP DMA channel 10) and sending commands to the EE
// (SIF0, channel 9).
//
// Sources (behaviour only, no code copied): ps2tek SIF/DMA pages; ps2sdk's
// sifman/sifcmd (open reimplementations) for the hand-shake order, register
// values and command packet layout; PCSX2's Sif0/Sif1 emulation for the
// tag formats on the wire.
//
// Wire formats:
//  - EE -> IOP: each block starts with a 4-word IOP tag: destination address
//    (bits 0-23, bit 31 = last block / interrupt), word count, 2 unused words.
//  - IOP -> EE: channel 9 walks a list of 4-word entries: source address
//    (bit 31 = last), word count, then a 64-bit EE DMA tag (QWC, ID=CNT,
//    bit 31 = IRQ; EE address) that the EE's channel 5 uses as is.
//
// Since 0.8 reception is interrupt driven: the SIF1 DMA interrupt copies
// each command, restarts reception and handles the system commands at
// once; RPC and reset commands go through a queue to the SIF RPC thread,
// which runs the (possibly slow or blocking) servers.

#include <hikari/iop.h>
#include <hikari/iop_hw.h>
#include <hikari/iop_kernel.h>
#include <hikari/libc.h>

#define CMD_PACKET_MAX 128
#define SYS_CMD 0x80000000u
#define CMD_CHANGE_SADDR (SYS_CMD | 0)
#define CMD_SET_SREG (SYS_CMD | 1)
#define CMD_INIT_CMD (SYS_CMD | 2)
#define CMD_RESET_CMD (SYS_CMD | 3)
#define CMD_RPC_END (SYS_CMD | 8)
#define CMD_RPC_BIND (SYS_CMD | 9)
#define CMD_RPC_CALL (SYS_CMD | 10)
#define CMD_RPC_RDATA (SYS_CMD | 12)

typedef struct {
	u32 size;   // bits 0-7: packet size, bits 8-31: extra data size
	u32 dest;   // where the extra data was sent
	u32 cid;    // command id
	u32 opt;
} cmd_header_t;

typedef struct {
	u32 data;   // IOP source address; bit 31: last entry
	u32 words;
	u32 ee_tag; // QWC | ID << 28 | IRQ << 31
	u32 ee_addr;
} sif0_entry_t;

static u8 rx_buf[CMD_PACKET_MAX] ALIGNED(16);
static u8 tx_buf[CMD_PACKET_MAX] ALIGNED(16);
static sif0_entry_t sif0_list[3] ALIGNED(16); // 2 entries + 1 read ahead
static u32 ee_cmd_buf; // EE address that receives our command packets
static u32 sregs[32];

static void sif1_start_rx(void)
{
	if (!(REG32(IOP_SIF_CTRL) & 0x40))
		REG32(IOP_SIF_CTRL) = 0x40; // the control register toggles bits
	REG32(IOP_DMA_CHCR(IOP_DMA10)) = 0;
	REG32(IOP_DMA_BCR(IOP_DMA10)) = (REG32(IOP_DMA_BCR(IOP_DMA10)) & 0xFFFF0000u) | 0x20;
	REG32(IOP_DMA_CHCR(IOP_DMA10)) = 0x41000300u; // chain from the SIF, start
}

void sif_init(void)
{
	REG32(IOP_DPCR2) |= 0x8800u; // enable channels 9 and 10
	REG32(IOP_DMA_CHCR(IOP_DMA9)) = 0;
	REG32(IOP_DMA_CHCR(IOP_DMA10)) = 0;
	REG32(IOP_SBUS_CTRL) |= 1;

	iop_puts("SIF: waiting for the EE (MSFLAG.SIFINIT)\n");
	while (!(REG32(IOP_SIF_MSFLAG) & SIF_STAT_SIFINIT)) {
	}
	sif1_start_rx();
	REG32(IOP_SIF_SMCOM) = 0;
	REG32(IOP_SIF_SMFLAG) = SIF_STAT_SIFINIT;
	iop_puts("SIF: link up\n");
}

void sif_cmd_init(void)
{
	memset(rx_buf, 0, sizeof(rx_buf));
	REG32(IOP_SIF_SMCOM) = iop_phys(rx_buf); // the EE sends commands here
	REG32(IOP_SIF_SMFLAG) = SIF_STAT_CMDINIT;
	REG32(IOP_SIF_SMFLAG) = SIF_STAT_BOOTEND; // boot finished
	iop_puts("SIF: command buffer at ");
	iop_puthex(iop_phys(rx_buf));
	iop_putc('\n');
}

static u32 qwords(u32 bytes)
{
	return (bytes + 15) / 16;
}

static void set_entry(sif0_entry_t *e, u32 src, u32 bytes, u32 ee_dest, int irq)
{
	u32 qwc = qwords(bytes);
	e->data = src;
	e->words = qwc * 4;
	e->ee_tag = qwc | (1u << 28) | (irq ? 0x80000000u : 0); // ID = CNT
	e->ee_addr = ee_dest & 0x1FFFFFFFu;
}

// Send a command packet to the EE, optionally preceded by extra data
// (src -> ee_dest). Waits for the previous send to finish first.
// Safe from threads and interrupt handlers (runs with interrupts off).
int sif_send_cmd(u32 cid, void *packet, u32 psize, const void *src, u32 ee_dest, u32 size)
{
	cmd_header_t *h = packet;
	int n = 0;

	if (!ee_cmd_buf || psize < sizeof(*h) || psize > CMD_PACKET_MAX)
		return -1;
	u32 s = intr_save();
	while (REG32(IOP_DMA_CHCR(IOP_DMA9)) & IOP_DMA_BUSY) {
	}

	h->size = (psize & 0xFF) | (size << 8);
	h->dest = size ? ee_dest : 0;
	h->cid = cid;
	memcpy(tx_buf, packet, psize);

	if (size)
		set_entry(&sif0_list[n++], iop_phys(src), size, ee_dest, 0);
	set_entry(&sif0_list[n++], iop_phys(tx_buf), psize, ee_cmd_buf, 1);
	sif0_list[n - 1].data |= 0x80000000u; // last entry
	memset(&sif0_list[n], 0, sizeof(sif0_list[n]));

	if (!(REG32(IOP_SIF_CTRL) & 0x20))
		REG32(IOP_SIF_CTRL) = 0x20;
	REG32(IOP_DMA_CHCR(IOP_DMA9)) = 0;
	REG32(IOP_DMA_TADR(IOP_DMA9)) = iop_phys(sif0_list);
	REG32(IOP_DMA_BCR(IOP_DMA9)) = (REG32(IOP_DMA_BCR(IOP_DMA9)) & 0xFFFF0000u) | 0x20;
	REG32(IOP_DMA_CHCR(IOP_DMA9)) = 0x01000701u; // chain to the SIF, start
	intr_restore(s);
	return 0;
}

static void set_ee_sreg(u32 index, u32 value)
{
	u32 pkt[6] ALIGNED(16) = { 0, 0, 0, 0, index, value };
	sif_send_cmd(CMD_SET_SREG, pkt, sizeof(pkt), 0, 0, 0);
}

// RESET_CMD: the EE asks for an IOP reboot, usually "rom0:UDNL <image>" with
// an IOPRP image from the disc that replaces kernel modules. Loading Sony
// modules needs the module loader (roadmap phase 4), so for now this is a
// soft reboot: forget the EE's command buffer and announce a fresh boot.
// Packet: header, argument length, mode, argument text.
static void iop_reset(const u32 *pkt)
{
	char arg[81];
	u32 len = pkt[4] < 80 ? pkt[4] : 80;
	memcpy(arg, &pkt[6], len);
	arg[len] = 0;
	iop_puts("SIF: IOP reset requested, mode ");
	iop_puthex(pkt[5]);
	iop_puts(", image \"");
	iop_puts(arg);
	iop_puts("\" (soft reboot: image not loaded yet)\n");

	while (REG32(IOP_DMA_CHCR(IOP_DMA9)) & IOP_DMA_BUSY) {
	}
	ee_cmd_buf = 0;
	memset(sregs, 0, sizeof(sregs));
	// The EE cleared SIFINIT, CMDINIT and BOOTEND; a new IOP sets them again.
	REG32(IOP_SIF_SMFLAG) = SIF_STAT_SIFINIT;
	sif_cmd_init();
}

// --- Reception -----------------------------------------------------------

#define QUEUE_LEN 16
static u32 queue[QUEUE_LEN][CMD_PACKET_MAX / 4];
static volatile u32 q_head, q_tail; // written by the handler / the thread
static int queue_sema;

// Interrupt context: system commands now, the rest to the RPC thread.
static void handle(const u32 *pkt)
{
	const cmd_header_t *h = (const cmd_header_t *)pkt;

	switch (h->cid) {
	case CMD_CHANGE_SADDR:
		ee_cmd_buf = pkt[4];
		return;
	case CMD_SET_SREG:
		if (pkt[4] < 32)
			sregs[pkt[4]] = pkt[5];
		return;
	case CMD_INIT_CMD:
		if (h->opt == 0) {
			ee_cmd_buf = pkt[4];
			iop_puts("SIF: EE command buffer at ");
			iop_puthex(ee_cmd_buf);
			iop_putc('\n');
		} else {
			// RPC start-up: tell the EE through its software register 0.
			iop_puts("SIF: RPC ready\n");
			set_ee_sreg(0, 1);
		}
		return;
	case CMD_RESET_CMD:
	case CMD_RPC_BIND:
	case CMD_RPC_CALL:
		if (q_head - q_tail >= QUEUE_LEN) {
			iop_puts("SIF: command queue full, dropped a command\n");
			return;
		}
		memcpy(queue[q_head % QUEUE_LEN], pkt, CMD_PACKET_MAX);
		q_head++;
		iSignalSema(queue_sema);
		return;
	}
	iop_puts("SIF: unhandled command ");
	iop_puthex(h->cid);
	iop_putc('\n');
}

static int sif1_interrupt(void *arg)
{
	(void)arg;
	if (REG32(IOP_DMA_CHCR(IOP_DMA10)) & IOP_DMA_BUSY)
		return 1;
	cmd_header_t *h = (cmd_header_t *)rx_buf;
	u32 psize = h->size & 0xFF;
	u32 pkt[CMD_PACKET_MAX / 4] ALIGNED(16);
	if (psize) {
		memset(pkt, 0, sizeof(pkt));
		memcpy(pkt, rx_buf, psize < sizeof(pkt) ? psize : sizeof(pkt));
		h->size = 0;
	}
	sif1_start_rx();
	if (psize)
		handle(pkt);
	return 1;
}

static int sif0_interrupt(void *arg)
{
	(void)arg; // a send finished; sif_send_cmd checks the channel itself
	return 1;
}

static void rpc_thread(void *arg)
{
	(void)arg;
	for (;;) {
		WaitSema(queue_sema);
		u32 pkt[CMD_PACKET_MAX / 4];
		memcpy(pkt, queue[q_tail % QUEUE_LEN], sizeof(pkt));
		q_tail++;
		switch (pkt[2]) {
		case CMD_RESET_CMD:
			iop_reset(pkt);
			break;
		case CMD_RPC_BIND:
			rpc_bind(pkt);
			break;
		case CMD_RPC_CALL:
			rpc_call(pkt);
			break;
		}
	}
}

// Before the scheduler starts: interrupt handlers and the RPC thread.
void sif_start(void)
{
	iop_sema_t sp = { 0, 0, 0, QUEUE_LEN };
	queue_sema = CreateSema(&sp);
	iop_thread_t tp = { 0x02000000, 0, rpc_thread, 0x1000, 10 };
	StartThread(CreateThread(&tp), 0);
	RegisterIntrHandler(IOP_IRQ_DMA_SIF1, 1, sif1_interrupt, 0);
	RegisterIntrHandler(IOP_IRQ_DMA_SIF0, 1, sif0_interrupt, 0);
	EnableIntr(IOP_IRQ_DMA_SIF1);
	EnableIntr(IOP_IRQ_DMA_SIF0);
}
