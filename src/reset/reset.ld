/* SPDX-License-Identifier: GPL-3.0-or-later */
/* HIKARI BIOS - RESET file: linked to run in place at the start of rom0. */
OUTPUT_ARCH(mips)
ENTRY(_reset)

SECTIONS
{
	. = 0xBFC00000;
	.text : {
		KEEP(*(.text.reset))
		*(.text .text.*)
		*(.rodata .rodata.*)
	}
	.data : { *(.data .data.* .sdata .sdata.*) }
	.bss : { *(.bss .bss.* .sbss .sbss.* COMMON) }
	ASSERT(SIZEOF(.data) == 0, "RESET code runs from ROM and cannot have .data")
	ASSERT(SIZEOF(.bss) == 0, "RESET code runs from ROM and cannot have .bss")
	/DISCARD/ : { *(.MIPS.abiflags) *(.reginfo) *(.comment) *(.pdr) *(.gnu.attributes) }
}
