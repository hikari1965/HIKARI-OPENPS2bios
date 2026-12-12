# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - IOP kernel entry. The reset code copies this image to
# 0x80001000 (IOP RAM) and jumps here. MIPS-I (R3000A).

	.set	noreorder

	.section .text.start, "ax"
	.globl	_start
_start:
	la	$t0, __bss_start
	la	$t1, __bss_end
1:	beq	$t0, $t1, 2f
	nop
	sw	$zero, 0($t0)
	b	1b
	addiu	$t0, $t0, 4
2:
	la	$sp, __stack_top
	move	$gp, $zero
	jal	iop_main
	nop
3:	b	3b
	nop
