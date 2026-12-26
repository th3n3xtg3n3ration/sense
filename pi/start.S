// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The start of the file kernel8.img. A Raspberry Pi 4 loads it at 0x80000. Sense wants to be at
// 0x40200000, as on the virtual machine, so it is copied there: the board has memory at that place
// too, when it has 2 GB or more.
.section .text
.global _start
_start:
	adr x1, image
	ldr x2, =image_end - image
	add x2, x1, x2
	movz x3, #0x4020, lsl #16
	mov x9, x3
1:	ldp x4, x5, [x1], #16
	stp x4, x5, [x3], #16
	cmp x1, x2
	b.lo 1b
	dsb sy
	ic iallu
	dsb sy
	isb
	ldr x0, =0x34495053454E5345   // "ESNESPI4": who starts it (kernel/kernel.h).
	br x9
.ltorg
.balign 16
image:
	.incbin "build/sense.bin"
.balign 16
image_end:
