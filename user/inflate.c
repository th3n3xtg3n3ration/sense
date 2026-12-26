// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Unpacks "deflate", in which PNG pictures and most web pages come.
#include "inflate.h"

#define QUICK 10
struct code { u16 quick[1 << QUICK]; u16 count[16], symbol[320]; };  // Quick: the symbol times 16, and its length.
struct bits { const u8 *p, *end; u64 v; int n, past; };

static void fill_up(struct bits *b)
{
	while (b->n <= 56) {
		if (b->p < b->end)
			b->v |= (u64)*b->p++ << b->n;
		else
			b->past++;
		b->n += 8;
	}
}

static u32 take(struct bits *b, int n)
{
	if (b->n < n)
		fill_up(b);
	u32 r = (u32)(b->v & ((1ull << n) - 1));
	b->v >>= n, b->n -= n;
	return r;
}

static int code_make(struct code *c, const u8 *length, int n)
{
	int left = 1, at[16] = {0}, value = 0, first[16];
	memset(c, 0, sizeof *c);
	for (int i = 0; i < n; i++)
		c->count[length[i]]++;
	c->count[0] = 0;
	for (int i = 1; i < 16; i++) {
		left = left * 2 - c->count[i];
		if (left < 0)
			return 0;
		at[i] = at[i - 1] + c->count[i - 1];
		value = (value + c->count[i - 1]) << 1, first[i] = value;
	}
	for (int i = 0; i < n; i++) {
		int l = length[i], v;
		if (!l)
			continue;
		c->symbol[at[l]++] = (u16)i, v = first[l]++;
		if (l > QUICK)
			continue;
		int turned = 0;
		for (int k = 0; k < l; k++)
			turned |= (v >> k & 1) << (l - 1 - k);
		for (int k = turned; k < 1 << QUICK; k += 1 << l)
			c->quick[k] = (u16)(i << 4 | l);
	}
	return 1;
}

static int symbol(struct bits *b, const struct code *c)
{
	if (b->n < 15)
		fill_up(b);
	int q = c->quick[b->v & ((1 << QUICK) - 1)];
	if (q) {
		b->v >>= q & 15, b->n -= q & 15;
		return q >> 4;
	}
	int v = 0, first = 0, at = 0;
	for (int l = 1; l < 16; l++) {
		v |= (int)(b->v >> (l - 1) & 1);
		if (v - first < c->count[l]) {
			b->v >>= l, b->n -= l;
			return c->symbol[at + v - first];
		}
		at += c->count[l], first = (first + c->count[l]) << 1, v <<= 1;
	}
	return -1;
}

i64 inflate(const u8 *in, u64 size, u8 *out, u64 max)
{
	static const u16 LEN_BASE[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
	static const u8 LEN_MORE[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
	static const u16 FAR_BASE[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
	static struct code lit, far;
	struct bits b = {in, in + size, 0, 0, 0};
	u64 n = 0;
	for (int last = 0; !last;) {
		last = (int)take(&b, 1);
		int kind = (int)take(&b, 2);
		if (kind == 3 || b.past > 8)
			return -1;
		if (!kind) {
			take(&b, b.n & 7);
			u32 k = take(&b, 16), not_k = take(&b, 16);
			if ((k ^ not_k) != 0xFFFF || k > max - n)
				return -1;
			for (; k && b.n; k--)
				out[n++] = (u8)take(&b, 8);
			if (b.past || k > (u64)(b.end - b.p))
				return -1;
			memcpy(out + n, b.p, k), n += k, b.p += k;
			b.v = 0;
			continue;
		}
		u8 length[320] = {0};
		int nl = 288, nf = 30;
		if (kind == 1) {
			for (int i = 0; i < 288; i++)
				length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
			memset(length + 288, 5, 30);
		} else {
			static const u8 ORDER[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
			u8 small[19] = {0};
			nl = (int)take(&b, 5) + 257, nf = (int)take(&b, 5) + 1;
			int ns = (int)take(&b, 4) + 4;
			if (nl > 286 || nf > 30)
				return -1;
			for (int i = 0; i < ns; i++)
				small[ORDER[i]] = (u8)take(&b, 3);
			if (!code_make(&lit, small, 19))
				return -1;
			for (int i = 0; i < nl + nf;) {
				int s = symbol(&b, &lit), again = 1, what = s;
				if (s < 0 || b.past > 8 || (s == 16 && !i))
					return -1;
				if (s >= 16)
					again = s == 16 ? 3 + (int)take(&b, 2) : s == 17 ? 3 + (int)take(&b, 3) : 11 + (int)take(&b, 7), what = s == 16 ? length[i - 1] : 0;
				if (i + again > nl + nf)
					return -1;
				while (again--)
					length[i++] = (u8)what;
			}
			if (!length[256])
				return -1;
		}
		if (!code_make(&lit, length, nl) || !code_make(&far, length + nl, nf))
			return -1;
		for (;;) {
			int s = symbol(&b, &lit);
			if (s < 0 || b.past > 8)
				return -1;
			if (s < 256) {
				if (n == max)
					return -1;
				out[n++] = (u8)s;
				continue;
			}
			if (s == 256)
				break;
			if ((s -= 257) >= LEN(LEN_BASE))
				return -1;
			u32 k = LEN_BASE[s] + take(&b, LEN_MORE[s]);
			int f = symbol(&b, &far);
			if (f < 0 || f >= 30)
				return -1;
			u64 back = FAR_BASE[f] + take(&b, f < 4 ? 0 : f / 2 - 1);
			if (back > n || k > max - n)
				return -1;
			for (; k; k--, n++)
				out[n] = out[n - back];
		}
	}
	return b.past * 8 > b.n ? -1 : (i64)n;  // More was read than there is.
}

i64 gunzip(const u8 *in, u64 size, u8 **out, u64 max)
{
	u64 at = 10;
	*out = NULL;
	if (size < 18 || in[0] != 0x1F || in[1] != 0x8B || in[2] != 8 || in[3] & 0xE0)
		return -1;
	if (in[3] & 4)
		at += 2 + (u64)(in[10] | in[11] << 8);
	for (int k = 8; k <= 16; k *= 2)  // Two texts that nobody needs: the name of the file and a note.
		if (in[3] & k) {
			while (at < size && in[at])
				at++;
			at++;
		}
	at += in[3] & 2;
	if (at + 8 > size)
		return -1;
	const u8 *e = in + size - 4;
	u64 n = (u64)e[0] | (u64)e[1] << 8 | (u64)e[2] << 16 | (u64)e[3] << 24;
	if (n > max || !(*out = malloc(n + 1)))
		return -1;
	if (inflate(in + at, size - at - 8, *out, n) != (i64)n) {
		free(*out), *out = NULL;
		return -1;
	}
	(*out)[n] = 0;
	return (i64)n;
}
