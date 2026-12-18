# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS test module: import tables, in the layout IOP modules use
# (ps2sdk irx.h): magic 0x41E00000, next, version, mode, name[8], then
# one stub per function, "jr ra" + "addiu zero, zero, n", ending 0, 0.
# The loader patches each "jr ra" into a jump to the library function.

	.set	noreorder
	.text


	.macro	IMPORT symbol, number
	.globl	\symbol
\symbol:
	.word	0x03E00008
	.word	0x24000000 | \number
	.endm

	.align	2
	.word	0x41E00000, 0
	.2byte	0x0101, 0
	.ascii	"stdio\0\0\0"
	IMPORT	printf, 4
	.word	0, 0

	.align	2
	.word	0x41E00000, 0
	.2byte	0x0101, 0
	.ascii	"loadcore"
	IMPORT	RegisterLibraryEntries, 6
	.word	0, 0

	.align	2
	.word	0x41E00000, 0
	.2byte	0x0101, 0
	.ascii	"thbase\0\0"
	IMPORT	CreateThread, 4
	IMPORT	StartThread, 6
	IMPORT	DelayThread, 33
	IMPORT	GetThreadId, 20
	.word	0, 0

	.align	2
	.word	0x41E00000, 0
	.2byte	0x0101, 0
	.ascii	"sifman\0\0"
	IMPORT	sceSifCheckInit, 29
	.word	0, 0

	.align	2
	.word	0x41E00000, 0
	.2byte	0x0101, 0
	.ascii	"sifcmd\0\0"
	IMPORT	sceSifSendCmd, 12
	IMPORT	sceSifInitRpc, 14
	IMPORT	sceSifRegisterRpc, 17
	IMPORT	sceSifSetRpcQueue, 19
	IMPORT	sceSifRpcLoop, 22
	.word	0, 0

	.align	2
	.word	0x41E00000, 0
	.2byte	0x0101, 0
	.ascii	"vblank\0\0"
	IMPORT	WaitVblankStart, 4
	IMPORT	RegisterVblankHandler, 8
	.word	0, 0

	.align	2
	.word	0x41E00000, 0
	.2byte	0x0101, 0
	.ascii	"sysclib\0"
	IMPORT	memcpy, 12
	IMPORT	memset, 14
	IMPORT	strcmp, 22
	IMPORT	sprintf, 19
	.word	0, 0
