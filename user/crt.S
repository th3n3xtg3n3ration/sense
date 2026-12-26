// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

.section .text.start, "ax"
.global _start
_start:
	mov x29, #0
	mov x30, #0
	bl main
	mov x8, #0
	svc #0
