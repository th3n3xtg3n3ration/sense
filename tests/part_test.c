// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Builds parts of the kernel from the small C, runs them, and then runs thousands of
// broken sources and thousands of lists of steps that mean nothing. None may do more than fail.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../kernel/part.h"
#include "../user/cpart.h"

static const i64 IN[PI_COUNT] = {1, 0, 40, 12, 7000, 1, 123456, 900, 30};
static const struct { const char *src; i64 want; } T[] = {
	{"int order() { return 1 + 2 * 3 - 8 / 4 % 3; }", 5},
	{"int order(void) { if (front) return 30; return 0; }", 30},
	{"int order() { if (!front || waited > 50) { return 9; } else if (memory >= 12 && ran != 1) return -memory; return 1; }", -12},
	{"int order() { int s = 0; for (int i = 0; i < 10; i++) s += i; return s; }", 45},
	{"int order() { int a = 1, b = 1; while (a < 50) { int c = a + b; a = b; b = c; } return a; }", 55},
	{"int order() { return is(\"model\") ? -20 : is(\"paint\") ? 7 : 1; }", 7},
	{"static int n = 5; int order() { n++; n *= 2; --n; return n; }", 11},
	{"int n; /* kept */ int order() { n -= 3; return n / -1; } // the end", 3},
	{"int order() { int x = 5; { int x = 6; x = 7; } return x; }", 5},
	{"int order() { return (1 || 1 / 0) + (0 && 1 / 0) + (2 && 3); }", 2},
	{"int slice() { return 20; } int order() { }", 0},
	{"int pace() { if (busy > 20 && moved < 1000) return 50; return 0; }", 50},
	{"int order() { return 5 > 4 == 1 <= 2; }", 1},
	{"int order() { return (int)(7 - 2 - 1); }", 4},
	{"int order() { return 1 / (front - 1); }", -PF_ZERO},
	{"int order() { while (1) ; return 1; }", -PF_STEPS},
	{"int order() { for (;;) { } }", -PF_STEPS},
	{"int order() { return x; }", -100}, {"int order() { front = 1; }", -100}, {"int main() { return 1; }", -100}, {"", -100}, {"int order() { return 1 }", -100},
	{"int order() { return is(paint); }", -100}, {"int order() { return 99999999; }", -100}, {"int order() {", -100}, {"int order() { int *p = 0; return *p; }", -100},
	{"int order() { return 1; } int order() { return 2; }", -100}, {"static int ran = 0; int order() { return ran; }", -100}, {"int order() { int a[3]; return 1; }", -100}, {"int order() { return waited(1); }", -100}, {"/* open", -100}, {"int order() { return kill(1); }", -100},
};

static i64 go(const char *src)
{
	struct sz_part p;
	int line;
	if (part_build(src, &p, &line))
		return line < 1 ? -999 : -100;
	i64 out = 0;
	int f = part_run(&p, p.order != PART_NONE ? p.order : p.slice != PART_NONE ? p.slice : p.pace, IN, "paint", p.keep, &out);
	return f ? -f : out;
}

int main(void)
{
	int bad = 0, ran = 0;
	for (unsigned i = 0; i < sizeof T / sizeof *T; i++)
		if (go(T[i].src) != T[i].want)
			printf("%s\n  gives %lld, not %lld\n", T[i].src, go(T[i].src), T[i].want), bad = 1;
	char deep[4000] = "int order() { return ";
	memset(deep + strlen(deep), '(', 3000);
	bad |= go(deep) != -100;
	srand(7);
	for (int k = 0; k < 60000; k++) {  // A good source with a few characters changed.
		char s[300];
		strcpy(s, T[rand() % (int)(sizeof T / sizeof *T)].src);
		for (int n = rand() % 4 + 1, l = (int)strlen(s); n-- && l;)
			s[rand() % l] = "(){};=+-*/<>!&|?:\"1i "[rand() % 21];
		bad |= go(s) == -999;
	}
	for (int k = 0; k < 300000; k++) {  // Steps that no compiler made.
		static struct sz_part p;
		p.n = (u32)rand() % (PART_CODE + 1);
		for (u32 i = 0; i < p.n; i++)
			p.code[i] = (u32)rand() % 22 | (rand() % 9 ? (u32)rand() % 20 : (u32)rand()) << 8;
		i64 out, keep[PART_KEEP] = {0};
		ran += !part_run(&p, (u32)rand() % 8, IN, "paint", keep, &out);
	}
	printf("part: %s, %d sources, 60000 broken ones, 300000 lists of steps (%d came to an end)\n", bad ? "FAILED" : "ok", (int)(sizeof T / sizeof *T), ran);
	return bad;
}
