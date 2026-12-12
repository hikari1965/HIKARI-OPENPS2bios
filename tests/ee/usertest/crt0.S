# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS user test - program start-up, the way a PS2 SDK program begins:
# SetupThread for the stack and arguments, SetupHeap, clear BSS, main,
# then ExitThread.

	.set	noreorder
	.section .text.start, "ax"
	.globl	_start
_start:
	move	$gp, $zero
	move	$a0, $zero		# gp
	li	$a1, -1			# stack: top of RAM
	li	$a2, 0x10000		# stack size
	la	$a3, crt0_args
	move	$t0, $zero		# root (5th arg, EE ABI: t0)
	li	$v1, 60			# SetupThread
	syscall
	move	$sp, $v0

	la	$a0, _end
	li	$a1, -1
	li	$v1, 61			# SetupHeap
	syscall

	la	$t0, __bss_start
	la	$t1, _end
1:	beq	$t0, $t1, 2f
	nop
	sw	$zero, 0($t0)
	b	1b
	addiu	$t0, $t0, 4
2:
	la	$t0, crt0_args
	lw	$a0, 0($t0)		# argc
	jal	main
	addiu	$a1, $t0, 4		# argv

	li	$v1, 35			# ExitThread
	syscall
3:	b	3b
	nop

	.data
	.balign	16
	.globl	crt0_args
crt0_args:
	.space	4 + 16 * 4 + 256
