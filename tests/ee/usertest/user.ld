/* SPDX-License-Identifier: GPL-3.0-or-later */
OUTPUT_ARCH(mips)
ENTRY(_start)
PHDRS { text PT_LOAD; }
SECTIONS
{
	. = 0x00100000;
	.text : { KEEP(*(.text.start)) *(.text .text.*) } :text
	.rodata : { *(.rodata .rodata.*) } :text
	.data : { *(.data .data.* .sdata .sdata.*) } :text
	. = ALIGN(16);
	__bss_start = .;
	.bss : { *(.bss .bss.* .sbss .sbss.* COMMON) } :text
	. = ALIGN(16);
	_end = .;
	/DISCARD/ : { *(.MIPS.abiflags) *(.reginfo) *(.comment) *(.pdr) *(.gnu.attributes) }
}
