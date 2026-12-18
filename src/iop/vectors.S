# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - IOP exception entry and exit (R3000A, MIPS-I).
#
# Every exception (interrupt, syscall, error) comes through 0x80000080 to
# iop_exc_entry. It saves all registers in an iop_frame_t on the current
# stack, moves to the interrupt stack (unless already on it), and calls
# iop_exception(frame) in C, which returns the frame to resume: the same
# one, or another thread's after a thread switch. That frame is then
# restored and RFE returns to it.
#
# Frame layout (include/hikari/iop_kernel.h): register r at (r-1)*4,
# then HI 0x7C, LO 0x80, EPC 0x84, SR 0x88, Cause 0x8C; 0xA0 bytes.
#
# R3000A notes: loads and MFC0 have a one-instruction delay, and RFE in
# the delay slot of the return jump pops the KU/IE stack (sources: MIPS
# R3000 architecture documentation as summarised on psx-spx / ps2tek).

	.set	noreorder
	.set	noat

#define FRAME 0xA0
	.macro	SAVE r
	sw	$\r, (\r - 1) * 4($sp)
	.endm
	.macro	LOAD r
	lw	$\r, (\r - 1) * 4($k1)
	.endm

	.text

# The 4-instruction stub copied to the exception vector.
	.globl	iop_exc_stub
	.globl	iop_exc_stub_end
iop_exc_stub:
	lui	$k0, %hi(iop_exc_entry)
	addiu	$k0, $k0, %lo(iop_exc_entry)
	jr	$k0
	nop
iop_exc_stub_end:

	.globl	iop_exc_entry
iop_exc_entry:
	addiu	$sp, $sp, -FRAME
	SAVE 1
	SAVE 2
	SAVE 3
	SAVE 4
	SAVE 5
	SAVE 6
	SAVE 7
	SAVE 8
	SAVE 9
	SAVE 10
	SAVE 11
	SAVE 12
	SAVE 13
	SAVE 14
	SAVE 15
	SAVE 16
	SAVE 17
	SAVE 18
	SAVE 19
	SAVE 20
	SAVE 21
	SAVE 22
	SAVE 23
	SAVE 24
	SAVE 25
	SAVE 28
	addiu	$k0, $sp, FRAME		# the interrupted code's sp
	sw	$k0, (29 - 1) * 4($sp)
	SAVE 30
	SAVE 31
	mfhi	$k0
	mflo	$k1
	sw	$k0, 0x7C($sp)
	sw	$k1, 0x80($sp)
	mfc0	$k0, $14		# EPC
	mfc0	$k1, $12		# SR
	sw	$k0, 0x84($sp)
	mfc0	$k0, $13		# Cause
	sw	$k1, 0x88($sp)
	sw	$k0, 0x8C($sp)

	move	$a0, $sp
	la	$k0, iop_intr_depth
	lw	$k1, 0($k0)
	nop
	bnez	$k1, 1f			# nested: stay on the interrupt stack
	addiu	$k1, $k1, 1
	la	$sp, iop_intr_stack_top
1:	sw	$k1, 0($k0)
	addiu	$sp, $sp, -16		# o32 argument area
	jal	iop_exception
	nop

	la	$k0, iop_intr_depth
	lw	$k1, 0($k0)
	nop
	addiu	$k1, $k1, -1
	sw	$k1, 0($k0)

	move	$k1, $v0		# frame to resume
	lw	$k0, 0x7C($k1)
	nop
	mthi	$k0
	lw	$k0, 0x80($k1)
	nop
	mtlo	$k0
	LOAD 1
	LOAD 2
	LOAD 3
	LOAD 4
	LOAD 5
	LOAD 6
	LOAD 7
	LOAD 8
	LOAD 9
	LOAD 10
	LOAD 11
	LOAD 12
	LOAD 13
	LOAD 14
	LOAD 15
	LOAD 16
	LOAD 17
	LOAD 18
	LOAD 19
	LOAD 20
	LOAD 21
	LOAD 22
	LOAD 23
	LOAD 24
	LOAD 25
	LOAD 28
	LOAD 29
	LOAD 30
	LOAD 31
	lw	$k0, 0x88($k1)		# SR as saved: IEc = 0, IEp = old IEc
	nop
	mtc0	$k0, $12
	lw	$k0, 0x84($k1)		# EPC
	nop
	jr	$k0
	.word	0x42000010		# rfe (LLVM has no mnemonic for it)

# void iop_kswitch(void): let the scheduler run (syscall exception; the
# handler steps EPC over the syscall instruction).
	.globl	iop_kswitch
iop_kswitch:
	syscall
	jr	$ra
	nop

# Read the caller's gp (threads inherit their creator's gp).
	.globl	iop_get_gp
iop_get_gp:
	jr	$ra
	move	$v0, $gp

	.bss
	.align	4
	.globl	iop_intr_stack_top
iop_intr_stack:
	.space	0x1000
iop_intr_stack_top:

	.text
# int iop_call_gp(int (*fn)(void *, ...), u32 a0, u32 a1, u32 gp):
# call a module function with the module's gp (modules address their
# small data relative to gp; the kernel does not use gp).
	.globl	iop_call_gp
iop_call_gp:
	addiu	$sp, $sp, -24
	sw	$ra, 20($sp)
	sw	$gp, 16($sp)
	move	$t9, $a0
	move	$a0, $a1
	move	$a1, $a2
	jalr	$t9
	move	$gp, $a3
	lw	$gp, 16($sp)
	lw	$ra, 20($sp)
	jr	$ra
	addiu	$sp, $sp, 24

# int iop_call_gp4(void *fn, u32 gp, u32 a0, u32 a1, u32 a2, u32 a3):
# the same with four arguments (device driver operations).
	.globl	iop_call_gp4
iop_call_gp4:
	addiu	$sp, $sp, -32
	sw	$ra, 28($sp)
	sw	$gp, 24($sp)
	lw	$t0, 48($sp)
	lw	$t1, 52($sp)
	move	$t9, $a0
	move	$gp, $a1
	move	$a0, $a2
	move	$a1, $a3
	move	$a2, $t0
	jalr	$t9
	move	$a3, $t1
	lw	$gp, 24($sp)
	lw	$ra, 28($sp)
	jr	$ra
	addiu	$sp, $sp, 32
