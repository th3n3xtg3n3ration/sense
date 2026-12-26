// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The first instructions. They run at the physical address with the MMU off,
// turn it on, and jump to the kernel in the high half of the address space.
.section .boot, "ax"
.global _start
_start:                         // x0 says who starts it: a kernel before this one, or nobody (next.c).
	mov x21, x0
	mov x20, #0
	ldr x1, =0x34495053454E5345 // A Raspberry Pi: its devices are in the fourth gigabyte, and its first one is memory.
	cmp x0, x1
	b.ne mmu_on
	ldr x2, =0x0060000000000409
	ldr x3, =0x00600000C0000405
	adr x1, boot_low
	str x2, [x1]
	str x3, [x1, #24]
	str x2, [x1, #4096]
	str x3, [x1, #4120]
	b mmu_on
.global secondary_start, boot_low
secondary_start:                // The firmware gives the number of the processor.
	mov x20, x0
	mrs x1, CurrentEL           // A Pi starts one level higher, and gives no number.
	cmp x1, #8
	b.ne mmu_on
	mrs x20, mpidr_el1
	and x20, x20, #3
mmu_on:
	msr daifset, #15
	mrs x1, CurrentEL
	cmp x1, #8
	b.ne 1f
	mov x1, #3                  // The timer and the counter belong to the kernel.
	msr cnthctl_el2, x1
	msr cntvoff_el2, xzr
	mov x1, #0x33FF
	msr cptr_el2, x1
	msr hstr_el2, xzr
	mrs x1, midr_el1
	msr vpidr_el2, x1
	mrs x1, mpidr_el1
	msr vmpidr_el2, x1
	mov x1, #(1 << 31)
	msr hcr_el2, x1
	ldr x1, =0x30D00800
	msr sctlr_el1, x1
	mov x1, #0x3C5
	msr spsr_el2, x1
	adr x1, 1f
	msr elr_el2, x1
	eret
1:
	mov x0, #(3 << 20)          // Let the kernel and programs use vector registers.
	msr cpacr_el1, x0
	ldr x0, =0x4404FF           // Attribute 0 is normal memory, attribute 1 is device, attribute 2 has no cache.
	msr mair_el1, x0
	ldr x0, =0x1B5193519        // 39-bit addresses, 4 KB pages, 36-bit physical.
	msr tcr_el1, x0
	adr x0, boot_low
	msr ttbr0_el1, x0
	adr x0, boot_high
	msr ttbr1_el1, x0
	isb
	tlbi vmalle1
	dsb sy
	ic iallu
	dsb sy
	isb
	ldr x0, =0x34D5D81D         // MMU, caches, stack alignment checks, no privileged extras.
	msr sctlr_el1, x0
	isb
	ldr x0, =high
	br x0
.ltorg

// The same map twice. The low one stays as it is, for processors that start
// later. The kernel makes the high one stricter.
.macro BOOT_MAP
	.quad 0x0060000000000405    // Devices.
	.set pa, 0x40000000
	.rept 8
	.quad pa + 0x0040000000000701
	.set pa, pa + 0x40000000
	.endr
	.fill 503, 8, 0
.endm
.balign 4096
boot_low:
	BOOT_MAP
boot_high:
	BOOT_MAP

.text
high:
	ldr x0, =vectors
	msr vbar_el1, x0
	isb
	cbnz x20, 3f
	ldr x0, =_bss
	ldr x1, =_ebss
1:	cmp x0, x1
	b.hs 2f
	stp xzr, xzr, [x0], #16
	b 1b
2:	ldr x0, =boot_stack_top
	mov sp, x0
	mov x0, x21
	bl kmain
	b .
3:	ldr x0, =cpu_stacks
	add x1, x20, #1
	add x0, x0, x1, lsl #14     // 16 KB for each.
	mov sp, x0
	mov x0, x20
	bl secondary_main
	b .

.macro SAVE
	sub sp, sp, #288
	stp x0, x1, [sp]
	stp x2, x3, [sp, #16]
	stp x4, x5, [sp, #32]
	stp x6, x7, [sp, #48]
	stp x8, x9, [sp, #64]
	stp x10, x11, [sp, #80]
	stp x12, x13, [sp, #96]
	stp x14, x15, [sp, #112]
	stp x16, x17, [sp, #128]
	stp x18, x19, [sp, #144]
	stp x20, x21, [sp, #160]
	stp x22, x23, [sp, #176]
	stp x24, x25, [sp, #192]
	stp x26, x27, [sp, #208]
	stp x28, x29, [sp, #224]
	mrs x21, sp_el0
	mrs x22, elr_el1
	mrs x23, spsr_el1
	stp x30, x21, [sp, #240]
	stp x22, x23, [sp, #256]
.endm

.macro VEC kind
	.balign 128
	SAVE
	mov x0, sp
	mov x1, #\kind
	bl trap
	b ret_to_user
.endm

.balign 2048
vectors:
	VEC 0
	VEC 1
	VEC 2
	VEC 3
	VEC 4
	VEC 5
	VEC 6
	VEC 7
	VEC 8
	VEC 9
	VEC 10
	VEC 11
	VEC 12
	VEC 13
	VEC 14
	VEC 15

.global ret_to_user
ret_to_user:
	bl kernel_leave
	ldp x22, x23, [sp, #256]
	ldp x30, x21, [sp, #240]
	msr sp_el0, x21
	msr elr_el1, x22
	msr spsr_el1, x23
	ldp x0, x1, [sp]
	ldp x2, x3, [sp, #16]
	ldp x4, x5, [sp, #32]
	ldp x6, x7, [sp, #48]
	ldp x8, x9, [sp, #64]
	ldp x10, x11, [sp, #80]
	ldp x12, x13, [sp, #96]
	ldp x14, x15, [sp, #112]
	ldp x16, x17, [sp, #128]
	ldp x18, x19, [sp, #144]
	ldp x20, x21, [sp, #160]
	ldp x22, x23, [sp, #176]
	ldp x24, x25, [sp, #192]
	ldp x26, x27, [sp, #208]
	ldp x28, x29, [sp, #224]
	add sp, sp, #288
	eret

// switch_to(from, to): saves the callee-saved registers and takes the others.
.global switch_to
switch_to:
	stp x19, x20, [x0]
	stp x21, x22, [x0, #16]
	stp x23, x24, [x0, #32]
	stp x25, x26, [x0, #48]
	stp x27, x28, [x0, #64]
	stp x29, x30, [x0, #80]
	mov x9, sp
	str x9, [x0, #96]
	ldp x19, x20, [x1]
	ldp x21, x22, [x1, #16]
	ldp x23, x24, [x1, #32]
	ldp x25, x26, [x1, #48]
	ldp x27, x28, [x1, #64]
	ldp x29, x30, [x1, #80]
	ldr x9, [x1, #96]
	mov sp, x9
	ret

.macro FPREGS op
	\op q0, q1, [x0]
	\op q2, q3, [x0, #32]
	\op q4, q5, [x0, #64]
	\op q6, q7, [x0, #96]
	\op q8, q9, [x0, #128]
	\op q10, q11, [x0, #160]
	\op q12, q13, [x0, #192]
	\op q14, q15, [x0, #224]
	\op q16, q17, [x0, #256]
	\op q18, q19, [x0, #288]
	\op q20, q21, [x0, #320]
	\op q22, q23, [x0, #352]
	\op q24, q25, [x0, #384]
	\op q26, q27, [x0, #416]
	\op q28, q29, [x0, #448]
	\op q30, q31, [x0, #480]
.endm
.arch_extension fp
.arch_extension simd
.global fp_save, fp_load
fp_save:
	FPREGS stp
	mrs x1, fpcr
	mrs x2, fpsr
	str x1, [x0, #512]
	str x2, [x0, #520]
	ret
fp_load:
	FPREGS ldp
	ldr x1, [x0, #512]
	ldr x2, [x0, #520]
	msr fpcr, x1
	msr fpsr, x2
	ret

.bss
.balign 16
	.skip 32768
boot_stack_top:
