// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - sifcmd, command layer: start-up hand-shake, receiving
// command packets from the EE (SIF1, IOP DMA channel 10), handler tables,
// software registers and sending command packets to the EE (through
// sifman's queue).
//
// Sources (behaviour only, no code copied): ps2tek SIF/DMA pages; ps2sdk's
// sifcmd header, exports.tab and open reimplementation (hand-shake order,
// register values, packet layout, system command numbers, handlers called
// from the SIF1 interrupt, the status flag bits 0x100 / 0x800); PCSX2's
// Sif1 emulation (tag format on the wire).
//
// Wire format EE -> IOP: each block starts with a 4-word IOP tag:
// destination address (bits 0-23, bit 31 = last block / interrupt), word
// count, 2 unused words. The EE sends command packets to rx_buf, whose
// address the IOP publishes in SMCOM.
//
// Handlers run in the SIF1 interrupt (with the registering module's gp).
// RESET_CMD goes to a kernel thread, because rebooting takes time.

#include <hikari/iop.h>
#include <hikari/iop_hw.h>
#include <hikari/iop_kernel.h>
#include <hikari/iop_sif.h>
#include <hikari/libc.h>
#include <hikari/iop_printf.h>

#define CMD_PACKET_MAX 128
#define NUM_SYS 32
#define MAX_USR_GP 64

typedef struct {
	sif_cmd_handler_t handler;
	void *harg;
	u32 gp;
} sys_handler_t;

static u8 rx_buf[CMD_PACKET_MAX] ALIGNED(16);
static u32 ee_cmd_buf; // EE address that receives our command packets
static u32 sregs[32];
static sys_handler_t sys_handlers[NUM_SYS];
static sif_cmd_handler_data_t *usr_handlers; // module-owned (sceSifSetCmdBuffer)
static int nusr;
static u32 usr_gp[MAX_USR_GP]; // gp of each user handler's module
static sys_handler_t sif1_cb;

// --- Start-up -----------------------------------------------------------------

void sceSifSetDChain(void)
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
	sceSifSetDChain();
	REG32(IOP_SIF_SMCOM) = 0;
	REG32(IOP_SIF_SMFLAG) = SIF_STAT_SIFINIT;
	sifman_set_inited();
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

// --- Library functions -----------------------------------------------------------

// The EE has sent its INIT_CMD (the kernel does the IOP's part at boot).
void sceSifInitCmd(void)
{
	sceSifSetSMFlag(SIF_STAT_CMDINIT);
	WaitEventFlag(GetSystemStatusFlag(), SSF_CMD_INIT, WEF_AND, 0);
}

void sceSifExitCmd(void)
{
	int r;
	DisableIntr(IOP_IRQ_DMA_SIF1, &r);
}

u32 sceSifGetSreg(int reg)
{
	return reg >= 0 && reg < 32 ? sregs[reg] : 0;
}

void sceSifSetSreg(int reg, u32 value)
{
	if (reg >= 0 && reg < 32)
		sregs[reg] = value;
}

void sceSifSetCmdBuffer(sif_cmd_handler_data_t *db, int size)
{
	u32 s = intr_save();
	usr_handlers = db;
	nusr = db ? size : 0;
	intr_restore(s);
}

// A module replacing the system handler table: only sifcmd itself does
// this on real hardware; our table stays.
void sceSifSetSysCmdBuffer(void *db, int size)
{
	(void)db;
	(void)size;
	iop_puts("SIFCMD: sceSifSetSysCmdBuffer ignored (kernel keeps its table)\n");
}

void sceSifAddCmdHandler(int cid, sif_cmd_handler_t handler, void *harg)
{
	u32 c = (u32)cid & 0x7FFFFFFFu;
	u32 s = intr_save();
	if ((u32)cid & SIF_CMD_SYS) {
		if (c < NUM_SYS) {
			sys_handlers[c].handler = handler;
			sys_handlers[c].harg = harg;
			sys_handlers[c].gp = iop_get_gp();
		}
	} else if ((int)c < nusr) {
		usr_handlers[c].handler = handler;
		usr_handlers[c].harg = harg;
		if (c < MAX_USR_GP)
			usr_gp[c] = iop_get_gp();
	}
	intr_restore(s);
}

void sceSifRemoveCmdHandler(int cid)
{
	sceSifAddCmdHandler(cid, 0, 0);
}

void sceSifSetSif1CB(void (*func)(void *arg), void *arg)
{
	u32 s = intr_save();
	sif1_cb.handler = (sif_cmd_handler_t)(void *)func;
	sif1_cb.harg = arg;
	sif1_cb.gp = iop_get_gp();
	intr_restore(s);
}

void sceSifClearSif1CB(void)
{
	sceSifSetSif1CB(0, 0);
}

// Packet: header (filled in here), then the command's words. The packet
// and extra data are read by DMA later: they must stay put until sent.
// Returns a sifman transfer id, 0 if the queue is full or the EE has not
// told us its buffer yet.
static u32 send(int cid, void *packet, int psize, void *src, void *dest, int size, void (*cb)(void *), void *arg)
{
	sif_cmd_header_t *h = packet;
	if (psize < 16 || psize > 112 || !ee_cmd_buf)
		return 0;
	if (size < 0)
		size = 0;
	h->size = ((u32)psize & 0xFF) | (u32)size << 8;
	h->dest = size ? dest : 0;
	h->cid = cid;
	sif_dma_transfer_t t[2];
	int n = 0;
	if (size) {
		t[n].src = src;
		t[n].dest = dest;
		t[n].size = size;
		t[n].attr = 0;
		n++;
	}
	t[n].src = packet;
	t[n].dest = (void *)ee_cmd_buf;
	t[n].size = psize;
	t[n].attr = SIF_DMA_INT_O; // the EE's SIF0 interrupt
	n++;
	return cb ? sceSifSetDmaIntr(t, n, cb, arg) : (u32)sceSifSetDma(t, n);
}

u32 sceSifSendCmd(int cid, void *packet, int psize, void *src, void *dest, int size)
{
	return send(cid, packet, psize, src, dest, size, 0, 0);
}

u32 isceSifSendCmd(int cid, void *packet, int psize, void *src, void *dest, int size)
{
	return send(cid, packet, psize, src, dest, size, 0, 0);
}

u32 sceSifSendCmdIntr(int cid, void *packet, int psize, void *src, void *dest, int size,
                      void (*cb)(void *arg), void *arg)
{
	return send(cid, packet, psize, src, dest, size, cb, arg);
}

u32 isceSifSendCmdIntr(int cid, void *packet, int psize, void *src, void *dest, int size,
                       void (*cb)(void *arg), void *arg)
{
	return send(cid, packet, psize, src, dest, size, cb, arg);
}

// --- System commands -------------------------------------------------------------

static void cmd_change_saddr(void *data, void *harg)
{
	(void)harg;
	ee_cmd_buf = ((u32 *)data)[4];
}

static void cmd_set_sreg(void *data, void *harg)
{
	(void)harg;
	const u32 *p = data;
	if (p[4] < 32)
		sregs[p[4]] = p[5];
}

static u32 sreg_pkt[8] ALIGNED(16);

static void cmd_init(void *data, void *harg)
{
	(void)harg;
	const u32 *p = data;
	if (p[3] == 0) {
		ee_cmd_buf = p[4];
		iSetEventFlag(GetSystemStatusFlag(), SSF_CMD_INIT);
		iop_puts("SIF: EE command buffer at ");
		iop_puthex(ee_cmd_buf);
		iop_putc('\n');
	} else {
		// RPC start-up: tell the EE through its software register 0.
		iSetEventFlag(GetSystemStatusFlag(), SSF_RPC_INIT);
		iop_puts("SIF: RPC ready\n");
		sreg_pkt[4] = 0;
		sreg_pkt[5] = 1;
		isceSifSendCmd((int)SIF_CMD_SET_SREG, sreg_pkt, 24, 0, 0, 0);
	}
}

// RESET_CMD: the EE asks for an IOP reboot, usually "rom0:UDNL <image>" with
// an IOPRP image from the disc that replaces kernel modules. Loading those
// modules is roadmap phase 4, so for now this is a soft reboot: forget the
// EE's command buffer and announce a fresh boot. Modules stay loaded.
// Packet: header, argument length, mode, argument text.
static u32 reset_pkt[CMD_PACKET_MAX / 4];
static int reset_sema;

// Set when the EE rebooted the IOP with an update image (IOPRP) from its
// disc: the program was then built against the newer IOP modules in that
// image (for example FILEIO's 64-byte unaligned-read blocks, see fileio.c).
int hb_iop_updated;

static void cmd_reset(void *data, void *harg)
{
	(void)harg;
	memcpy(reset_pkt, data, sizeof(reset_pkt));
	iSignalSema(reset_sema);
}

static void reset_thread(void *arg)
{
	(void)arg;
	for (;;) {
		WaitSema(reset_sema);
		char text[81];
		u32 len = reset_pkt[4] < 80 ? reset_pkt[4] : 80;
		memcpy(text, &reset_pkt[6], len);
		text[len] = 0;
		iop_puts("SIF: IOP reset requested, mode ");
		iop_puthex(reset_pkt[5]);
		iop_puts(", image \"");
		iop_puts(text);
		iop_puts("\" (soft reboot: image not loaded yet)\n");
		const char *sp = strchr(text, ' ');
		if (sp && sp[1])
			hb_iop_updated = 1;

		while (sceSifIsSending()) {
		}
		u32 s = intr_save();
		ee_cmd_buf = 0;
		memset(sregs, 0, sizeof(sregs));
		intr_restore(s);
		ClearEventFlag(GetSystemStatusFlag(), ~(u32)(SSF_CMD_INIT | SSF_RPC_INIT));
		// The EE cleared SIFINIT, CMDINIT and BOOTEND; a new IOP sets them again.
		REG32(IOP_SIF_SMFLAG) = SIF_STAT_SIFINIT;
		sif_cmd_init();
	}
}

// --- Reception (SIF1 interrupt) ------------------------------------------------------

static void dispatch(u32 *pkt)
{
	u32 cid = pkt[2];
	u32 c = cid & 0x7FFFFFFFu;
	if (cid & SIF_CMD_SYS) {
		if (c < NUM_SYS && sys_handlers[c].handler) {
			iop_call_gp((void *)sys_handlers[c].handler, (u32)pkt, (u32)sys_handlers[c].harg, sys_handlers[c].gp);
			return;
		}
	} else if ((int)c < nusr && usr_handlers[c].handler) {
		iop_call_gp((void *)usr_handlers[c].handler, (u32)pkt, (u32)usr_handlers[c].harg,
		            c < MAX_USR_GP ? usr_gp[c] : iop_get_gp());
		return;
	}
	iop_puts("SIF: no handler for command ");
	iop_puthex(cid);
	iop_putc('\n');
}

static int sif1_interrupt(void *arg)
{
	(void)arg;
	if (REG32(IOP_DMA_CHCR(IOP_DMA10)) & IOP_DMA_BUSY)
		return 1;
	if (sif1_cb.handler)
		iop_call_gp((void *)sif1_cb.handler, (u32)sif1_cb.harg, 0, sif1_cb.gp);
	sif_cmd_header_t *h = (sif_cmd_header_t *)rx_buf;
	u32 psize = h->size & 0xFF;
	u32 pkt[CMD_PACKET_MAX / 4] ALIGNED(16);
	if (psize) {
		memset(pkt, 0, sizeof(pkt));
		memcpy(pkt, rx_buf, psize < sizeof(pkt) ? psize : sizeof(pkt));
		h->size = 0;
	}
	sceSifSetDChain(); // receive the next packet
#ifdef HB_TRACE_RPC
	if (psize && pkt[2] == 0x8000000Au) { // RPC call received
		iop_puts("SIF: rx call server ");
		iop_puthex(pkt[13]);
		iop_puts(" fn ");
		iop_puthex(pkt[8]);
		iop_putc('\n');
	}
#endif
	if (psize)
		dispatch(pkt);
	return 1;
}

// Before the scheduler starts: system handlers, reset thread, interrupt.
void sifcmd_init(void)
{
	sceSifAddCmdHandler((int)SIF_CMD_CHANGE_SADDR, cmd_change_saddr, 0);
	sceSifAddCmdHandler((int)SIF_CMD_SET_SREG, cmd_set_sreg, 0);
	sceSifAddCmdHandler((int)SIF_CMD_INIT_CMD, cmd_init, 0);
	sceSifAddCmdHandler((int)SIF_CMD_RESET_CMD, cmd_reset, 0);

	iop_sema_t sp = { 0, 0, 0, 1 };
	reset_sema = CreateSema(&sp);
	iop_thread_t tp = { 0x02000000, 0, reset_thread, 0x800, 8 };
	StartThread(CreateThread(&tp), 0);

	RegisterIntrHandler(IOP_IRQ_DMA_SIF1, 1, sif1_interrupt, 0);
	EnableIntr(IOP_IRQ_DMA_SIF1);
}
