/* SPDX-License-Identifier: GPL-3.0-or-later */
/* HIKARI BIOS - IOP kernel, linked at 0x80001000 (IOP RAM, kseg0). */
OUTPUT_ARCH(mips)
ENTRY(_start)
SECTIONS
{
	. = 0x80001000;
	.text : { KEEP(*(.text.start)) *(.text .text.*) }
	.rodata : { *(.rodata .rodata.*) }
	.data : { *(.data .data.* .sdata .sdata.*) }
	. = ALIGN(16);
	__bss_start = .;
	.bss : { *(.bss .bss.* .sbss .sbss.* COMMON) }
	. = ALIGN(16);
	. += 0x2000;
	__stack_top = . - 16;
	__bss_end = .;
	ASSERT(__bss_end <= 0x80020000, "IOP kernel too large")
	/DISCARD/ : { *(.MIPS.abiflags) *(.reginfo) *(.comment) *(.pdr) *(.gnu.attributes) }
}
