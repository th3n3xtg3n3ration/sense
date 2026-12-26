// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The ciphers of the disk, compared with openssl by secret_test.py. Lines on the input say what to do.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../kernel/secret.h"

static u32 from(const char *h, u8 *b)
{
	u32 n = 0;
	for (unsigned x; h[0] > ' ' && h[0] != '-' && sscanf(h, "%2x", &x) == 1; h += 2)
		b[n++] = (u8)x;
	return n;
}
static void out(const u8 *b, u32 n)
{
	for (u32 i = 0; i < n; i++)
		printf("%02x", b[i]);
	puts("");
}

int main(int c, char **v)
{
	static char line[20000], a[9000], b[9000];
	static u8 x[4500], y[4500], r[4500];
	unsigned p, q;
	if (c > 1) {  // How long does one word take?
		u32 kb = (u32)atoi(v[1]);
		struct argon *m = malloc(kb * 1024ul);
		clock_t t = clock();
		argon2id((const u8 *)"word", 4, x, 3, m, kb, r);
		printf("%.2f s\n", (double)(clock() - t) / CLOCKS_PER_SEC);
		return 0;
	}
	while (fgets(line, sizeof line, stdin)) {
		if (sscanf(line, "blake %u %8999s", &p, a) == 2) {
			u32 n = from(a, x);
			blake2b(r, p, x, n / 3, x + n / 3, n - n / 3);
			out(r, p);
		} else if (sscanf(line, "argon %u %u %8999s %8999s", &p, &q, a, b) == 4) {
			struct argon *m = malloc(q * 1024ul);  // No more than that, so that a wrong place is seen.
			u32 n = from(a, x);
			from(b, y);
			argon2id(x, n, y, p, m, q, r);
			free(m);
			out(r, 32);
		} else if (sscanf(line, "chacha %8999s %8999s", a, b) == 2) {  // A key and a nonce, and then the data.
			from(a, x);
			u32 n = from(b, y);
			chacha(x, x + 32, 0, y, n);
			memcpy(r, y, n);
			for (u32 i = n / 64 / 2 * 64, k = i; k == i; k++)  // The second half alone gives the same.
				chacha(x, x + 32, i / 64, r + i, n - i), chacha(x, x + 32, i / 64, r + i, n - i);
			out(memcmp(r, y, n) ? (const u8 *)"no" : y, memcmp(r, y, n) ? 2 : n);
		} else if (sscanf(line, "tag %8999s %8999s", a, b) == 2) {
			from(a, x);
			u32 n = from(b, y);
			seal_tag(x, x + 32, y, n, r);
			out(r, 16);
		}
		fflush(stdout);
	}
	return 0;
}
