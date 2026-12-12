# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - EE exception vectors and the common register save/restore.
#
# Each vector is a 4-instruction stub copied to its kseg0 address by
# ee_exceptions_install(). It jumps to exc_common with the vector number in
# $k1. exc_common saves all 128-bit GPRs (SQ), HI/LO and COP0 state into
# ee_exc_frame, calls ee_exception() in C on its own stack, then restores
# everything (LQ) and returns with ERET.
#
# The R5900's LQ/SQ and SYNC.P are not in LLVM's MIPS assembler, so they are
# emitted as words (encodings: ps2tek, EE instruction set).

	.set	noreorder
	.set	noat
	.set	mips3

	.macro	SQ rt, off, base
	.word	0x7C000000 | (\base << 21) | (\rt << 16) | ((\off) & 0xFFFF)
	.endm
	.macro	LQ rt, off, base
	.word	0x78000000 | (\base << 21) | (\rt << 16) | ((\off) & 0xFFFF)
	.endm
	.macro	SYNC_P
	.word	0x0000040F
	.endm

	.macro	VECTOR name, num
	.globl	\name
\name:
	lui	$k0, %hi(exc_common)
	addiu	$k0, $k0, %lo(exc_common)
	jr	$k0
	addiu	$k1, $zero, \num
	.endm

	.section .text.vectors, "ax"
	.globl	ee_vector_stubs
ee_vector_stubs:
	VECTOR	vec_tlb_refill, 0
	VECTOR	vec_counter, 1
	VECTOR	vec_debug, 2
	VECTOR	vec_common, 3
	VECTOR	vec_interrupt, 4

	.text
	.globl	exc_common
exc_common:
	lui	$k0, %hi(ee_exc_frame)
	addiu	$k0, $k0, %lo(ee_exc_frame)
	.irp	r, 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,28,29,30,31
	SQ	\r, (\r * 16), 26
	.endr
	mfhi	$t0
	sd	$t0, 0x200($k0)
	mflo	$t0
	sd	$t0, 0x208($k0)
	mfc0	$t0, $14		# EPC
	sw	$t0, 0x210($k0)
	mfc0	$t0, $13		# Cause
	sw	$t0, 0x214($k0)
	mfc0	$t0, $12		# Status
	sw	$t0, 0x218($k0)
	mfc0	$t0, $8			# BadVAddr
	sw	$t0, 0x21C($k0)
	sw	$k1, 0x220($k0)

	lui	$sp, %hi(ee_exc_stack_top)
	addiu	$sp, $sp, %lo(ee_exc_stack_top)
	jal	ee_exception
	move	$a0, $k0

	lui	$k0, %hi(ee_exc_frame)
	addiu	$k0, $k0, %lo(ee_exc_frame)
	lw	$t0, 0x210($k0)
	mtc0	$t0, $14		# EPC (C may have moved it past the syscall)
	SYNC_P
	ld	$t0, 0x200($k0)
	mthi	$t0
	ld	$t0, 0x208($k0)
	mtlo	$t0
	.irp	r, 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,28,29,30,31
	LQ	\r, (\r * 16), 26
	.endr
	eret
	nop

	.bss
	.balign	64
	.globl	ee_exc_frame
ee_exc_frame:
	.space	0x230
	.balign	16
ee_exc_stack:
	.space	0x2000
ee_exc_stack_top:
