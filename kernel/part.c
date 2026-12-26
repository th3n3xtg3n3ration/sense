// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Runs a part of the kernel that was written while the system runs.
//
// The code is a list of small steps for a machine that has a stack and a few numbers,
// and nothing else. No step can name an address, so a part cannot read or change
// memory. Each step is checked when it runs, whoever made the code: a jump that leads
// outside, a stack that is too full or empty, a division by zero, and too many steps
// all end the part with a fault. So the kernel need not trust the compiler either.
#include "part.h"

int part_run(const struct sz_part *p, u32 at, const i64 *in, const char *who, i64 *keep, i64 *out)
{
	i64 st[PART_STACK], v[PART_LOCALS] = {0};
	u32 n = 0;
	for (int left = PART_STEPS; left; left--) {
		if (at >= p->n || at >= PART_CODE)
			return PF_JUMP;
		u32 op = p->code[at] & 0xFF, x = p->code[at] >> 8;
		at++;
		if (op <= P_IS) {  // These add a number.
			i64 a = 0;
			if (n == PART_STACK)
				return PF_STACK;
			if ((op == P_IN && x >= PI_COUNT) || (op == P_GET && x >= PART_LOCALS) || (op == P_KGET && x >= PART_KEEP) || (op == P_IS && x >= PART_NAMES))
				return PF_CODE;
			switch (op) {
			case P_NUM: a = (i32)(x << 8) >> 8; break;
			case P_IN: a = in[x]; break;
			case P_GET: a = v[x]; break;
			case P_KGET: a = keep[x]; break;
			case P_IS:
				a = 1;
				for (int i = 0; i < 31 && a; i++) {
					if (p->name[x][i] != who[i])
						a = 0;
					else if (!who[i])
						break;
				}
				break;
			}
			st[n++] = a;
			continue;
		}
		if (op == P_GO) {
			at = x;
			continue;
		}
		if (!n)
			return PF_STACK;
		i64 b = st[--n];
		switch (op) {
		case P_SET:
			if (x >= PART_LOCALS)
				return PF_CODE;
			v[x] = b;
			continue;
		case P_KSET:
			if (x >= PART_KEEP)
				return PF_CODE;
			keep[x] = b;
			continue;
		case P_ZERO:
			if (!b)
				at = x;
			continue;
		case P_NOT: st[n++] = !b; continue;
		case P_RET: *out = b; return 0;
		}
		if (!n)
			return PF_STACK;
		i64 a = st[--n], r;
		switch (op) {
		case P_ADD: r = (i64)((u64)a + (u64)b); break;
		case P_SUB: r = (i64)((u64)a - (u64)b); break;
		case P_MUL: r = (i64)((u64)a * (u64)b); break;
		case P_DIV: case P_REM:
			if (!b)
				return PF_ZERO;
			if (b == -1)  // The smallest number has no opposite.
				r = op == P_DIV ? (i64)(0 - (u64)a) : 0;
			else
				r = op == P_DIV ? a / b : a % b;
			break;
		case P_LT: r = a < b; break;
		case P_LE: r = a <= b; break;
		case P_EQ: r = a == b; break;
		default: return PF_CODE;
		}
		st[n++] = r;
	}
	return PF_STEPS;
}
