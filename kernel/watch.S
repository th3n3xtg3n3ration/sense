// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// What stays of this kernel while another one is on trial. It is copied into the last pages of
// the memory, which the new kernel leaves alone, and runs there without the MMU. Each processor comes
// with the address of struct hand (next.c) in x0, where it shall go in x1, and its number in x2.
// None is turned off and on again: some virtual machines let such a processor go on where it was.
.text
.balign 64
.global next_code, next_here, next_load, next_watch, next_park, next_code_end
next_code:

next_here:                      // From a running kernel: turns the MMU and the caches off.
	msr daifset, #15
	mrs x3, sctlr_el1
	mov x4, #0x1005
	bic x3, x3, x4
	msr sctlr_el1, x3
	isb
	mov x19, x0
	mov x23, x2
	mrs x20, cntfrq_el0
	br x1

.macro HERE                     // Says that this processor has left the old kernel.
	add x3, x19, #32
	mov x4, #1
	str x4, [x3, x23, lsl #3]
	dsb sy
.endm
.macro NAP parts                // Sleeps for a part of a second.
	mov x3, #\parts
	udiv x3, x20, x3
	msr cntv_tval_el0, x3
	mov x3, #1
	msr cntv_ctl_el0, x3
	isb
	wfi
.endm

next_park:                      // Waits until the new kernel gives it an address.
	HERE
1:	NAP 500
	add x3, x19, #96
	ldr x1, [x3, x23, lsl #3]
	cbz x1, 1b
	msr cntv_ctl_el0, xzr
	dsb sy
	ic iallu
	dsb sy
	isb
	mov x0, x23
	br x1

next_load:                      // Puts the new kernel in the place of the old one and starts it.
	ldr x5, [x19, #16]
	mov x6, #1
1:	cmp x6, x5
	b.hs 2f
	add x3, x19, #32
	ldr x4, [x3, x6, lsl #3]
	cbz x4, 1b
	add x6, x6, #1
	b 1b
2:	ldp x1, x2, [x19, #168]
3:	dc civac, x1
	add x1, x1, #64
	cmp x1, x2
	b.lo 3b
	dsb sy
	add x3, x19, #184
4:	ldp x4, x5, [x3], #16
	ldr x6, [x3], #8
	cbz x6, 6f
5:	ldp x7, x8, [x4], #16
	stp x7, x8, [x5], #16
	subs x6, x6, #16
	b.hi 5b
	b 4b
6:	dsb sy
	ic iallu
	dsb sy
	isb
	ldr x1, [x19, #160]
	ldr x0, [x19]
	br x1

next_watch:                     // Looks twice a second whether the new kernel still counts.
	HERE
	mov x21, #0
	isb
	mrs x22, cntvct_el0
1:	NAP 2
	ldr x1, [x19, #8]
	cmn x1, #1
	b.eq next_park              // It was kept, and this processor goes to it.
	isb
	mrs x2, cntvct_el0
	cmp x1, x21
	b.eq 2f
	mov x21, x1
	mov x22, x2
	b 1b
2:	sub x3, x2, x22
	mov x4, #30                 // Seconds until the first count, and between two.
	mov x5, #6
	cmp x21, #0
	csel x4, x4, x5, eq
	mul x4, x4, x20
	cmp x3, x4
	b.lo 1b
	movz x0, #0x0009            // It hangs. The machine starts again, with the old kernel.
	movk x0, #0x8400, lsl #16
	hvc #0
	b .
next_code_end:
