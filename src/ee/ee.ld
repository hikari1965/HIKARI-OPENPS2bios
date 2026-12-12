/* SPDX-License-Identifier: GPL-3.0-or-later */
/* HIKARI BIOS - EE kernel, loaded at 0x80001000 (kernel area ends 0x80080000). */
OUTPUT_ARCH(mips)
ENTRY(_start)

SECTIONS
{
	. = 0x80001000;
	.text : {
		KEEP(*(.text.start))
		*(.text .text.*)
	}
	.rodata : { *(.rodata .rodata.*) }
	.data : { *(.data .data.* .sdata .sdata.*) }
	. = ALIGN(16);
	.bss (NOLOAD) : {
		__bss_start = .;
		*(.bss .bss.* .sbss .sbss.* COMMON)
		. = ALIGN(16);
		__bss_end = .;
	}
	__stack_top = 0x80080000 - 16;
	ASSERT(__bss_end <= 0x80070000, "EE kernel too large: keep 64 KiB for the stack")
	/DISCARD/ : { *(.MIPS.abiflags) *(.reginfo) *(.comment) *(.pdr) *(.gnu.attributes) }
}
