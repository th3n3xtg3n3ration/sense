/* Copyright 2026 The Sense Authors */
/* SPDX-License-Identifier: MIT */

ENTRY(_start)
KBASE = 0xFFFFFF8000000000;
PHDRS { boot PT_LOAD FLAGS(7); text PT_LOAD FLAGS(5); rodata PT_LOAD FLAGS(4); data PT_LOAD FLAGS(6); }
SECTIONS {
	. = 0x40200000;
	.boot : { *(.boot) } :boot
	. = 0x40400000 + KBASE;
	.text : AT(ADDR(.text) - KBASE) { *(.text .text.*) } :text
	. = ALIGN(0x200000);
	_rodata = .;
	.rodata : AT(ADDR(.rodata) - KBASE) { *(.rodata .rodata.*) } :rodata
	. = ALIGN(0x200000);
	_data = .;
	.data : AT(ADDR(.data) - KBASE) { *(.data .data.*) } :data
	.bss : AT(ADDR(.bss) - KBASE) { _bss = .; *(.bss .bss.* COMMON) ; . = ALIGN(16); _ebss = .; } :data
	. = ALIGN(4096);
	_end = .;
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
