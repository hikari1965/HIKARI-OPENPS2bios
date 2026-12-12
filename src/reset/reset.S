# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - reset vector.
#
# Both the EE (R5900) and the IOP (R3000A) start executing at 0xBFC00000,
# the first byte of rom0. The COP0 PRId register tells them apart: the EE
# reports an implementation number of 0x2E (PRId >= 0x59), the IOP a much
# smaller value (source: ps2tek, BIOS boot process).
#
# This file is assembled for MIPS-I, because the IOP runs it too.

	.set	noreorder
	.set	noat

	.section .text.reset, "ax"
	.globl	_reset
_reset:
	mfc0	$k0, $15		# PRId
	nop
	sltiu	$k1, $k0, 0x59
	bnez	$k1, iop_reset
	nop

ee_reset:
	# Kernel-mode stack at the top of the EE kernel area (0x80000000-0x8007FFFF).
	lui	$sp, 0x8008
	addiu	$sp, $sp, -16
	move	$gp, $zero
	jal	reset_ee
	nop
1:	b	1b
	nop

iop_reset:
	# Stack at the top of the IOP's 2 MiB RAM (kseg0), until the IOP kernel
	# sets up its own.
	lui	$sp, 0x8020
	addiu	$sp, $sp, -16
	move	$gp, $zero
	jal	reset_iop
	nop
2:	b	2b
	nop
