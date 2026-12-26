// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// XChaCha20, Poly1305, BLAKE2b and Argon2id, as in RFC 8439, RFC 7693 and RFC 9106.
#include "secret.h"

void *memcpy(void *d, const void *s, unsigned long n);
void *memset(void *d, int c, unsigned long n);
#define ROL(x, k) ((x) << (k) | (x) >> (32 - (k)))
#define ROR64(x, k) ((x) >> (k) | (x) << (64 - (k)))
#define LESS(a, b) ((a) < (b) ? (a) : (b))
typedef unsigned __int128 u128;

static u32 le32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static u64 le64(const u8 *p) { u64 v; memcpy(&v, p, 8); return v; }

static void quarter(u32 *x, int a, int b, int c, int d)
{
	x[a] += x[b], x[d] = ROL(x[d] ^ x[a], 16);
	x[c] += x[d], x[b] = ROL(x[b] ^ x[c], 12);
	x[a] += x[b], x[d] = ROL(x[d] ^ x[a], 8);
	x[c] += x[d], x[b] = ROL(x[b] ^ x[c], 7);
}

static void rounds20(u32 x[16])
{
	for (int i = 0; i < 10; i++) {
		quarter(x, 0, 4, 8, 12), quarter(x, 1, 5, 9, 13), quarter(x, 2, 6, 10, 14), quarter(x, 3, 7, 11, 15);
		quarter(x, 0, 5, 10, 15), quarter(x, 1, 6, 11, 12), quarter(x, 2, 7, 8, 13), quarter(x, 3, 4, 9, 14);
	}
}

static const u32 WORDS[4] = {0x61707865, 0x3320646E, 0x79622D32, 0x6B206574};

// The key for one nonce: XChaCha20 mixes the first 16 bytes of the nonce into it.
static void begin(u32 s[16], const u8 key[32], const u8 nonce[24])
{
	u32 x[16];
	memcpy(x, WORDS, 16), memcpy(x + 4, key, 32), memcpy(x + 12, nonce, 16);
	rounds20(x);
	memcpy(s, WORDS, 16), memcpy(s + 4, x, 16), memcpy(s + 8, x + 12, 16);
	s[12] = s[13] = 0, s[14] = le32(nonce + 16), s[15] = le32(nonce + 20);
	memset(x, 0, sizeof x);
}

void chacha(const u8 key[32], const u8 nonce[24], u64 block, u8 *d, u64 n)
{
	u32 s[16], x[16];
	begin(s, key, nonce);
	for (; n; block++) {
		s[12] = (u32)block, s[13] = (u32)(block >> 32);
		memcpy(x, s, 64);
		rounds20(x);
		for (int i = 0; i < 16; i++)
			x[i] += s[i];
		if (n >= 64) {
			for (int i = 0; i < 8; i++) {
				u64 v = le64(d + i * 8) ^ le64((u8 *)x + i * 8);
				memcpy(d + i * 8, &v, 8);
			}
			d += 64, n -= 64;
			continue;
		}
		for (u64 i = 0; i < n; i++)
			d[i] ^= ((u8 *)x)[i];
		n = 0;
	}
	memset(s, 0, sizeof s), memset(x, 0, sizeof x);
}

static void poly1305(const u8 k[32], const u8 *d, u64 n, u8 tag[16])
{
	u64 r0 = le64(k) & 0x0FFFFFFC0FFFFFFFull, r1 = le64(k + 8) & 0x0FFFFFFC0FFFFFFCull, h0 = 0, h1 = 0, h2 = 0;
	while (n) {
		u8 b[17] = {0};
		u64 m = LESS(n, 16);
		memcpy(b, d, m), b[m] = 1, d += m, n -= m;
		u128 t = (u128)h0 + le64(b);
		h0 = (u64)t, t = (u128)h1 + le64(b + 8) + (u64)(t >> 64), h1 = (u64)t, h2 += b[16] + (u64)(t >> 64);
		u128 a = (u128)h0 * r0, c = (u128)h0 * r1 + (u128)h1 * r0, e = (u128)h1 * r1 + (u128)(h2 * r0), f = (u128)(h2 * r1);
		h0 = (u64)a, c += (u64)(a >> 64), h1 = (u64)c, e += (u64)(c >> 64), f += (u64)(e >> 64);
		u64 g0 = (u64)e, g1 = (u64)f;
		h2 = g0 & 3;  // What is above 130 bits comes back five times.
		t = (u128)h0 + (g0 & ~3ull), h0 = (u64)t, t = (u128)h1 + g1 + (u64)(t >> 64), h1 = (u64)t, h2 += (u64)(t >> 64);
		t = (u128)h0 + (g0 >> 2 | g1 << 62), h0 = (u64)t, t = (u128)h1 + (g1 >> 2) + (u64)(t >> 64), h1 = (u64)t, h2 += (u64)(t >> 64);
	}
	u128 t = (u128)h0 + 5;
	u64 g0 = (u64)t;
	t = (u128)h1 + (u64)(t >> 64);
	u64 g1 = (u64)t, take = 0 - ((h2 + (u64)(t >> 64)) >> 2 & 1);
	h0 = (h0 & ~take) | (g0 & take), h1 = (h1 & ~take) | (g1 & take);
	t = (u128)h0 + le64(k + 16), h0 = (u64)t, h1 += le64(k + 24) + (u64)(t >> 64);
	memcpy(tag, &h0, 8), memcpy(tag + 8, &h1, 8);
}

void seal_tag(const u8 key[32], const u8 nonce[24], const u8 *d, u64 n, u8 tag[16])
{
	u8 k[32] = {0};
	chacha(key, nonce, 0, k, 32);
	poly1305(k, d, n, tag);
	memset(k, 0, sizeof k);
}

int same(const u8 *a, const u8 *b, u32 n)
{
	u8 x = 0;
	for (u32 i = 0; i < n; i++)
		x |= a[i] ^ b[i];
	return !x;
}

struct blake { u64 h[8], done; u8 b[128]; u32 at; };
static const u64 IV[8] = {0x6A09E667F3BCC908, 0xBB67AE8584CAA73B, 0x3C6EF372FE94F82B, 0xA54FF53A5F1D36F1, 0x510E527FADE682D1, 0x9B05688C2B3E6C1F, 0x1F83D9ABFB41BD6B, 0x5BE0CD19137E2179};

static void blake_block(struct blake *s, int last)
{
	static const u8 order[10][16] = {
		{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3},
		{11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4}, {7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8},
		{9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13}, {2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9},
		{12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11}, {13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10},
		{6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5}, {10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0}};
	static const u8 at[8][4] = {{0, 4, 8, 12}, {1, 5, 9, 13}, {2, 6, 10, 14}, {3, 7, 11, 15}, {0, 5, 10, 15}, {1, 6, 11, 12}, {2, 7, 8, 13}, {3, 4, 9, 14}};
	u64 v[16], m[16];
	memcpy(v, s->h, 64), memcpy(v + 8, IV, 64), memcpy(m, s->b, 128);
	v[12] ^= s->done, v[14] ^= last ? ~0ull : 0;
	for (int r = 0; r < 12; r++)
		for (int i = 0; i < 8; i++) {
			u64 *a = &v[at[i][0]], *b = &v[at[i][1]], *c = &v[at[i][2]], *d = &v[at[i][3]];
			*a += *b + m[order[r % 10][i * 2]], *d = ROR64(*d ^ *a, 32), *c += *d, *b = ROR64(*b ^ *c, 24);
			*a += *b + m[order[r % 10][i * 2 + 1]], *d = ROR64(*d ^ *a, 16), *c += *d, *b = ROR64(*b ^ *c, 63);
		}
	for (int i = 0; i < 8; i++)
		s->h[i] ^= v[i] ^ v[i + 8];
}

static void blake_add(struct blake *s, const void *data, u64 n)
{
	for (const u8 *d = data; n;) {
		if (s->at == 128)
			s->done += 128, blake_block(s, 0), s->at = 0;
		u32 k = (u32)LESS(n, 128 - s->at);
		memcpy(s->b + s->at, d, k);
		s->at += k, d += k, n -= k;
	}
}

static void blake_begin(struct blake *s, u32 len)
{
	*s = (struct blake){0};
	memcpy(s->h, IV, 64);
	s->h[0] ^= 0x01010000 ^ len;
}

static void blake_end(struct blake *s, u8 *out, u32 len)
{
	s->done += s->at;
	memset(s->b + s->at, 0, 128 - s->at);
	blake_block(s, 1);
	memcpy(out, s->h, len);
	memset(s, 0, sizeof *s);
}

void blake2b(u8 *out, u32 len, const void *a, u64 an, const void *b, u64 bn)
{
	struct blake s;
	blake_begin(&s, len), blake_add(&s, a, an), blake_add(&s, b, bn), blake_end(&s, out, len);
}

// A hash of any length, made of hashes of 64 bytes that lie half over each other.
static void long_hash(u8 *out, u32 len, const void *d, u64 n)
{
	u8 h[64];
	if (len <= 64) {
		blake2b(out, len, &len, 4, d, n);
		return;
	}
	blake2b(h, 64, &len, 4, d, n);
	for (; len > 64; out += 32, len -= 32) {
		memcpy(out, h, 32);
		blake2b(h, len - 32 > 64 ? 64 : len - 32, h, 64, 0, 0);
		if (len - 32 <= 64) {
			memcpy(out + 32, h, len - 32);
			return;
		}
	}
}

static void mix(u64 *a, u64 *b, u64 *c, u64 *d)
{
#define STEP(x, y) (*x += *y + 2 * (u64)(u32)*x * (u32)*y)
	STEP(a, b), *d = ROR64(*d ^ *a, 32), STEP(c, d), *b = ROR64(*b ^ *c, 24);
	STEP(a, b), *d = ROR64(*d ^ *a, 16), STEP(c, d), *b = ROR64(*b ^ *c, 63);
}

static void mix16(u64 *v, const u8 p[16])
{
	for (int i = 0; i < 4; i++)
		mix(&v[p[i]], &v[p[4 + i]], &v[p[8 + i]], &v[p[12 + i]]);
	for (int i = 0; i < 4; i++)
		mix(&v[p[i]], &v[p[4 + (i + 1) % 4]], &v[p[8 + (i + 2) % 4]], &v[p[12 + (i + 3) % 4]]);
}

static void fill(const struct argon *a, const struct argon *b, struct argon *to, int over)
{
	struct argon r, z;
	for (int i = 0; i < 128; i++)
		r.v[i] = z.v[i] = a->v[i] ^ b->v[i];
	for (int i = 0; i < 16; i++) {  // First its eight rows, and then its eight columns, which are two numbers wide.
		u8 p[16];
		for (int k = 0; k < 16; k++)
			p[k] = (u8)(i < 8 ? i * 16 + k : k / 2 * 16 + (i - 8) * 2 + k % 2);
		mix16(z.v, p);
	}
	for (int i = 0; i < 128; i++)
		to->v[i] = (over ? to->v[i] : 0) ^ r.v[i] ^ z.v[i];
}

void argon2id(const u8 *word, u32 n, const u8 salt[16], u32 rounds, struct argon *m, u32 kb, u8 out[32])
{
	struct blake s;
	u8 h[72];
	static const u32 zero;
	u32 lanes = 1, len = 32, version = 0x13, type = 2, sixteen = 16, quarter_ = kb / 4;
	blake_begin(&s, 64);
	const u32 *in[] = {&lanes, &len, &kb, &rounds, &version, &type, &n};
	for (int i = 0; i < 7; i++)
		blake_add(&s, in[i], 4);
	blake_add(&s, word, n), blake_add(&s, &sixteen, 4), blake_add(&s, salt, 16), blake_add(&s, &zero, 4), blake_add(&s, &zero, 4);
	blake_end(&s, h, 64);
	memset(h + 64, 0, 8);
	for (u32 i = 0; i < 2; i++)
		h[64] = (u8)i, long_hash((u8 *)&m[i], 1024, h, 72);
	for (u32 r = 0; r < rounds; r++)
		for (u32 part = 0; part < 4; part++) {
			// In the first half of the first round the places do not depend on the word, so nobody can watch them.
			struct argon what = {{r, 0, part, kb, rounds, type}}, places, none = {{0}};
			int blind = !r && part < 2;
			for (u32 i = 0; i < quarter_; i++) {
				u32 at = part * quarter_ + i;
				if (blind && !(i % 128)) {
					what.v[6]++;
					fill(&none, &what, &places, 0), fill(&none, &places, &places, 0);
				}
				if (!r && at < 2)
					continue;
				u32 before = at ? at - 1 : kb - 1;
				u64 j = blind ? places.v[i % 128] : m[before].v[0];
				u32 area = (r ? kb - quarter_ : part * quarter_) + i - 1, first = r && part < 3 ? (part + 1) * quarter_ : 0;
				u64 x = (u64)(u32)j * (u32)j >> 32;
				u32 back = area - 1 - (u32)(area * x >> 32);
				fill(&m[before], &m[(first + back) % kb], &m[at], r > 0);
			}
		}
	long_hash(out, 32, &m[kb - 1], 1024);
	memset(h, 0, sizeof h);
}
