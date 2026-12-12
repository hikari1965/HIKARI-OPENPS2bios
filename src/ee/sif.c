// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - SIF (EE <-> IOP link) kernel calls and system configuration.
//
// Sources: the public ps2tek "SIF" and "DMAC" pages and ps2sdk's sifdma.h /
// osd_config.h headers. SIF registers seen from the EE:
//   0x1000F200 MSCOM   EE -> IOP mailbox (written by the EE)
//   0x1000F210 SMCOM   IOP -> EE mailbox (written by the IOP)
//   0x1000F220 MSFLAG  EE -> IOP flags (EE writes set bits)
//   0x1000F230 SMFLAG  IOP -> EE flags (EE writes clear bits)
// Register numbers in SifSetReg/SifGetReg with bit 31 set are software
// registers kept by the kernel. SIF0 (IOP -> EE) is DMA channel 5.

#include <hikari/ee_exception.h>
#include <hikari/ee_hw.h>

#define A(i) syscall_arg(f, (i))

#define SIF_MSCOM 0x1000F200u
#define SIF_SMCOM 0x1000F210u
#define SIF_MSFLAG 0x1000F220u
#define SIF_SMFLAG 0x1000F230u

#define D5_CHCR 0x1000C000u // SIF0 channel
#define D5_QWC 0x1000C020u
#define CHCR_CHAIN_TIE_STR 0x184u // MOD=chain, TIE, STR; DIR=0 (to memory)

#define SOFT_REGS 32
static u32 soft_regs[SOFT_REGS];

// OSD configuration word (ps2sdk ConfigParam bitfield). Default: English,
// 4:3, RGB/SCART off, time zone offset 0, version 2.
static u32 osd_config = (2u << 13) | (1u << 16);

static u32 hw_reg(u32 reg)
{
	switch (reg) {
	case 1: return SIF_MSCOM;
	case 2: return SIF_SMCOM;
	case 3: return SIF_MSFLAG;
	case 4: return SIF_SMFLAG;
	}
	return 0;
}

static s32 sif_set_reg(u32 reg, u32 value)
{
	if (reg & 0x80000000u) {
		u32 i = reg & 0x7FFFFFFFu;
		if (i < SOFT_REGS)
			soft_regs[i] = value;
		return 0;
	}
	u32 addr = hw_reg(reg);
	if (addr)
		REG32(addr) = value;
	return 0;
}

static s32 sif_get_reg(u32 reg)
{
	if (reg & 0x80000000u) {
		u32 i = reg & 0x7FFFFFFFu;
		return i < SOFT_REGS ? (s32)soft_regs[i] : 0;
	}
	u32 addr = hw_reg(reg);
	return addr ? (s32)REG32(addr) : 0;
}

s32 sys_sif_call(u32 n, ee_frame_t *f, int *handled)
{
	*handled = 1;
	switch (n) {
	case 74: // SetOsdConfigParam(const ConfigParam *)
		if (A(0))
			osd_config = *(const volatile u32 *)A(0);
		return 0;
	case 75: // GetOsdConfigParam(ConfigParam *)
		if (A(0))
			*(volatile u32 *)A(0) = osd_config;
		return 0;
	case 120: // SifSetDChain: (re)start SIF0 reception in chain mode
		REG32(D5_QWC) = 0;
		REG32(D5_CHCR) = CHCR_CHAIN_TIE_STR;
		return 0;
	case 121: // SifSetReg(reg, value)
		return sif_set_reg(A(0), A(1));
	case 122: // SifGetReg(reg)
		return sif_get_reg(A(0));
	}
	*handled = 0;
	return 0;
}
