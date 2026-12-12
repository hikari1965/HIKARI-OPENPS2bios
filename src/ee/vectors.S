# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - EE exception vectors and the common context save/restore.
#
# Each vector is a 4-instruction stub copied to its kseg0 address by
# ee_exceptions_install(). It jumps to exc_common with the vector number in
# $k1.
#
# exc_common saves the full CPU context (all 128-bit GPRs, HI/LO, HI1/LO1,
# SA, the FPU and COP0 state) into a frame, calls ee_exception() in C, then
# restores the frame that C returns and ERETs. The outermost exception uses
# a fixed frame at the top of the exception stack. Exceptions can nest:
# interrupt handlers run with EXL cleared so they can make syscalls
# (iSignalSema etc.); a nested frame is placed below the interrupted stack.
# ee_exc_state.depth counts the nesting level.
#
# Thread switches happen in C by copying frames, so the restore path does
# not care which thread a frame belongs to.
#
# The R5900's LQ/SQ, MFHI1/MFLO1/MTHI1/MTLO1, MFSA/MTSA and SYNC.P are not
# in LLVM's MIPS assembler; they are emitted as words (encodings: ps2tek).

	.set	noreorder
	.set	noat
	.set	mips3

	FRAME_SIZE = 0x2C0

	.macro	SQ rt, off, base
	.word	0x7C000000 | (\base << 21) | (\rt << 16) | ((\off) & 0xFFFF)
	.endm
	.macro	LQ rt, off, base
	.word	0x78000000 | (\base << 21) | (\rt << 16) | ((\off) & 0xFFFF)
	.endm
	.macro	MFHI1 rd
	.word	0x70000010 | (\rd << 11)
	.endm
	.macro	MTHI1 rs
	.word	0x70000011 | (\rs << 21)
	.endm
	.macro	MFLO1 rd
	.word	0x70000012 | (\rd << 11)
	.endm
	.macro	MTLO1 rs
	.word	0x70000013 | (\rs << 21)
	.endm
	.macro	MFSA rd
	.word	0x00000028 | (\rd << 11)
	.endm
	.macro	MTSA rs
	.word	0x00000029 | (\rs << 21)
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
	lui	$k0, %hi(ee_exc_state)
	addiu	$k0, $k0, %lo(ee_exc_state)
	sw	$k1, 0($k0)		# state.vector
	lw	$k1, 4($k0)		# state.depth
	addiu	$k1, $k1, 1
	sw	$k1, 4($k0)
	addiu	$k1, $k1, -1
	bnez	$k1, 1f
	nop
	lui	$k0, %hi(ee_exc_frame0)	# outermost: fixed frame
	b	2f
	addiu	$k0, $k0, %lo(ee_exc_frame0)
1:	addiu	$k0, $sp, -(FRAME_SIZE + 64)	# nested: below the live stack
	srl	$k0, $k0, 6
	sll	$k0, $k0, 6
2:
	.irp	r, 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,28,29,30,31
	SQ	\r, (\r * 16), 26
	.endr
	mfhi	$t0
	sd	$t0, 0x200($k0)
	mflo	$t0
	sd	$t0, 0x208($k0)
	MFHI1	8
	sd	$t0, 0x210($k0)
	MFLO1	8
	sd	$t0, 0x218($k0)
	mfc0	$t0, $14		# EPC
	sw	$t0, 0x220($k0)
	mfc0	$t0, $13		# Cause
	sw	$t0, 0x224($k0)
	mfc0	$t0, $12		# Status
	sw	$t0, 0x228($k0)
	mfc0	$t0, $8			# BadVAddr
	sw	$t0, 0x22C($k0)
	lui	$t0, %hi(ee_exc_state)
	lw	$t0, %lo(ee_exc_state)($t0)
	sw	$t0, 0x230($k0)		# vector
	MFSA	8
	sw	$t0, 0x234($k0)

	.set	push
	.set	hardfloat
	cfc1	$t0, $31
	sw	$t0, 0x238($k0)
	.irp	f, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
	swc1	$f\f, (0x240 + \f * 4)($k0)
	.endr
	.set	pop

	addiu	$sp, $k0, -16		# C runs below the frame
	jal	ee_exception
	move	$a0, $k0
	move	$k0, $v0		# frame to resume (may be another thread's)

	lui	$t0, %hi(ee_exc_state)
	addiu	$t0, $t0, %lo(ee_exc_state)
	lw	$t1, 4($t0)
	addiu	$t1, $t1, -1
	sw	$t1, 4($t0)

	.set	push
	.set	hardfloat
	.irp	f, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
	lwc1	$f\f, (0x240 + \f * 4)($k0)
	.endr
	lw	$t0, 0x238($k0)
	ctc1	$t0, $31
	.set	pop

	ld	$t0, 0x200($k0)
	mthi	$t0
	ld	$t0, 0x208($k0)
	mtlo	$t0
	ld	$t0, 0x210($k0)
	MTHI1	8
	ld	$t0, 0x218($k0)
	MTLO1	8
	lw	$t0, 0x234($k0)
	MTSA	8
	lw	$t0, 0x228($k0)		# Status, with EXL so ERET returns to EPC
	ori	$t0, $t0, 2
	mtc0	$t0, $12
	SYNC_P
	lw	$t0, 0x220($k0)
	mtc0	$t0, $14
	SYNC_P
	.irp	r, 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,28,29,30,31
	LQ	\r, (\r * 16), 26
	.endr
	eret
	nop

# s32 ee_call_with_gp(u32 fn, u32 gp, u32 a0, u32 a1, u32 a2)
# Calls game code (interrupt handlers) with the game's $gp.
	.globl	ee_call_with_gp
ee_call_with_gp:
	# Program code may use 128-bit LQ/SQ on its stack, which ignore the low
	# 4 address bits: give it a 16-byte aligned stack (the EE ABI), even
	# though our o32 C code only keeps 8-byte alignment.
	move	$t0, $sp
	addiu	$sp, $sp, -48
	li	$at, -16
	and	$sp, $sp, $at
	sw	$t0, 32($sp)
	sw	$ra, 28($sp)
	sw	$gp, 24($sp)
	move	$t9, $a0
	move	$gp, $a1
	move	$a0, $a2
	move	$a1, $a3
	jalr	$t9
	lw	$a2, 16($t0)		# 5th argument (caller's stack)
	lw	$gp, 24($sp)
	lw	$ra, 28($sp)
	jr	$ra
	lw	$sp, 32($sp)

# s32 ee_call_user_syscall(u32 fn, u32 gp, const ee_frame_t *f)
# Calls a handler a program installed with SetSyscall, in kernel mode, with
# the caller's arguments (a0-a3, t0-t3) and $gp. Returns its v0.
	.globl	ee_call_user_syscall
ee_call_user_syscall:
	move	$t0, $sp		# 16-byte aligned stack: see ee_call_with_gp
	addiu	$sp, $sp, -48
	li	$at, -16
	and	$sp, $sp, $at
	sw	$t0, 32($sp)
	sw	$ra, 28($sp)
	sw	$gp, 24($sp)
	move	$t9, $a0
	move	$gp, $a1
	move	$v0, $a2
	lw	$a0, 4*16($v0)
	lw	$a1, 5*16($v0)
	lw	$a2, 6*16($v0)
	lw	$a3, 7*16($v0)
	lw	$t0, 8*16($v0)
	lw	$t1, 9*16($v0)
	lw	$t2, 10*16($v0)
	jalr	$t9
	lw	$t3, 11*16($v0)
	lw	$gp, 24($sp)
	lw	$ra, 28($sp)
	jr	$ra
	lw	$sp, 32($sp)

# A thread function that returns lands here: ExitThread.
	.globl	ee_thread_exit_stub
ee_thread_exit_stub:
	addiu	$v1, $zero, 35
	syscall
1:	b	1b
	nop

# The idle thread runs when every other thread waits.
	.globl	ee_idle_loop
ee_idle_loop:
	b	ee_idle_loop
	nop

	.bss
	.balign	64
	.globl	ee_exc_state
ee_exc_state:
	.space	64			# vector, depth
ee_exc_stack:
	.space	0x8000
	.balign	64
	.globl	ee_exc_frame0
ee_exc_frame0:
	.space	FRAME_SIZE
