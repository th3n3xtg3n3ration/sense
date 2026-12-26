// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The arithmetic of secure connections. What handles a secret (X25519, p256, the
// ciphers) takes the same time for every secret. Checking a signature works on
// public numbers only, so it need not.
#include "crypto.h"
#include <arm_neon.h>

typedef unsigned __int128 u128;

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u64 be64(const u8 *p) { return (u64)be32(p) << 32 | be32(p + 4); }
static u32 le32(const u8 *p) { return (u32)p[3] << 24 | (u32)p[2] << 16 | (u32)p[1] << 8 | p[0]; }
static u64 le64(const u8 *p) { return (u64)le32(p + 4) << 32 | le32(p); }
static void put_be(u8 *p, u64 v, int n) { while (n--) p[n] = (u8)v, v >>= 8; }
static void put_le(u8 *p, u64 v, int n) { for (int i = 0; i < n; i++, v >>= 8) p[i] = (u8)v; }

int same(const void *a, const void *b, u64 n)
{
	u8 d = 0;
	for (u64 i = 0; i < n; i++)
		d |= ((const u8 *)a)[i] ^ ((const u8 *)b)[i];
	return !d;
}

// SHA-2.

static const u32 K256[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};
static const u64 K512[80] = {
	0x428a2f98d728ae22ull, 0x7137449123ef65cdull, 0xb5c0fbcfec4d3b2full, 0xe9b5dba58189dbbcull,
	0x3956c25bf348b538ull, 0x59f111f1b605d019ull, 0x923f82a4af194f9bull, 0xab1c5ed5da6d8118ull,
	0xd807aa98a3030242ull, 0x12835b0145706fbeull, 0x243185be4ee4b28cull, 0x550c7dc3d5ffb4e2ull,
	0x72be5d74f27b896full, 0x80deb1fe3b1696b1ull, 0x9bdc06a725c71235ull, 0xc19bf174cf692694ull,
	0xe49b69c19ef14ad2ull, 0xefbe4786384f25e3ull, 0x0fc19dc68b8cd5b5ull, 0x240ca1cc77ac9c65ull,
	0x2de92c6f592b0275ull, 0x4a7484aa6ea6e483ull, 0x5cb0a9dcbd41fbd4ull, 0x76f988da831153b5ull,
	0x983e5152ee66dfabull, 0xa831c66d2db43210ull, 0xb00327c898fb213full, 0xbf597fc7beef0ee4ull,
	0xc6e00bf33da88fc2ull, 0xd5a79147930aa725ull, 0x06ca6351e003826full, 0x142929670a0e6e70ull,
	0x27b70a8546d22ffcull, 0x2e1b21385c26c926ull, 0x4d2c6dfc5ac42aedull, 0x53380d139d95b3dfull,
	0x650a73548baf63deull, 0x766a0abb3c77b2a8ull, 0x81c2c92e47edaee6ull, 0x92722c851482353bull,
	0xa2bfe8a14cf10364ull, 0xa81a664bbc423001ull, 0xc24b8b70d0f89791ull, 0xc76c51a30654be30ull,
	0xd192e819d6ef5218ull, 0xd69906245565a910ull, 0xf40e35855771202aull, 0x106aa07032bbd1b8ull,
	0x19a4c116b8d2d0c8ull, 0x1e376c085141ab53ull, 0x2748774cdf8eeb99ull, 0x34b0bcb5e19b48a8ull,
	0x391c0cb3c5c95a63ull, 0x4ed8aa4ae3418acbull, 0x5b9cca4f7763e373ull, 0x682e6ff3d6b2b8a3ull,
	0x748f82ee5defb2fcull, 0x78a5636f43172f60ull, 0x84c87814a1f0ab72ull, 0x8cc702081a6439ecull,
	0x90befffa23631e28ull, 0xa4506cebde82bde9ull, 0xbef9a3f7b2c67915ull, 0xc67178f2e372532bull,
	0xca273eceea26619cull, 0xd186b8c721c0c207ull, 0xeada7dd6cde0eb1eull, 0xf57d4f7fee6ed178ull,
	0x06f067aa72176fbaull, 0x0a637dc5a2c898a6ull, 0x113f9804bef90daeull, 0x1b710b35131c471bull,
	0x28db77f523047d84ull, 0x32caab7b40c72493ull, 0x3c9ebe0a15c9bebcull, 0x431d67c49c100d4cull,
	0x4cc5d4becb3e42b6ull, 0x597f299cfc657e2aull, 0x5fcb6fab3ad6faecull, 0x6c44198c4a475817ull,
};
static const u32 H256[8] = {
	0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
};
static const u64 H384[8] = {
	0xcbbb9d5dc1059ed8ull, 0x629a292a367cd507ull, 0x9159015a3070dd17ull, 0x152fecd8f70e5939ull,
	0x67332667ffc00b31ull, 0x8eb44a8768581511ull, 0xdb0c2e0d64f98fa7ull, 0x47b5481dbefa4fa4ull,
};
static const u64 H512[8] = {
	0x6a09e667f3bcc908ull, 0xbb67ae8584caa73bull, 0x3c6ef372fe94f82bull, 0xa54ff53a5f1d36f1ull,
	0x510e527fade682d1ull, 0x9b05688c2b3e6c1full, 0x1f83d9abfb41bd6bull, 0x5be0cd19137e2179ull,
};

#define ROR(x, n) ((x) >> (n) | (x) << (sizeof(x) * 8 - (n)))

static void block256(u64 *h, const u8 *p)
{
	u32 w[64], s[8];
	for (int i = 0; i < 16; i++)
		w[i] = be32(p + 4 * i);
	for (int i = 16; i < 64; i++)
		w[i] = w[i - 16] + w[i - 7] + (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ w[i - 15] >> 3) +
		       (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ w[i - 2] >> 10);
	for (int i = 0; i < 8; i++)
		s[i] = (u32)h[i];
	for (int i = 0; i < 64; i++) {
		u32 a = s[7] + (ROR(s[4], 6) ^ ROR(s[4], 11) ^ ROR(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + K256[i] + w[i];
		u32 b = (ROR(s[0], 2) ^ ROR(s[0], 13) ^ ROR(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
		memmove(s + 1, s, 28);
		s[4] += a, s[0] = a + b;
	}
	for (int i = 0; i < 8; i++)
		h[i] = (u32)(h[i] + s[i]);
}

static void block512(u64 *h, const u8 *p)
{
	u64 w[80], s[8];
	for (int i = 0; i < 16; i++)
		w[i] = be64(p + 8 * i);
	for (int i = 16; i < 80; i++)
		w[i] = w[i - 16] + w[i - 7] + (ROR(w[i - 15], 1) ^ ROR(w[i - 15], 8) ^ w[i - 15] >> 7) +
		       (ROR(w[i - 2], 19) ^ ROR(w[i - 2], 61) ^ w[i - 2] >> 6);
	memcpy(s, h, 64);
	for (int i = 0; i < 80; i++) {
		u64 a = s[7] + (ROR(s[4], 14) ^ ROR(s[4], 18) ^ ROR(s[4], 41)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + K512[i] + w[i];
		u64 b = (ROR(s[0], 28) ^ ROR(s[0], 34) ^ ROR(s[0], 39)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
		memmove(s + 1, s, 56);
		s[4] += a, s[0] = a + b;
	}
	for (int i = 0; i < 8; i++)
		h[i] += s[i];
}

void sha_init(struct sha *s, int bits)
{
	s->size = bits / 8, s->block = bits == 256 ? 64 : 128, s->n = 0;
	for (int i = 0; i < 8; i++)
		s->h[i] = bits == 256 ? H256[i] : bits == 384 ? H384[i] : H512[i];
}

void sha_add(struct sha *s, const void *data, u64 n)
{
	const u8 *p = data;
	for (; n; n--) {
		s->b[s->n++ % (u64)s->block] = *p++;
		if (s->n % (u64)s->block == 0)
			(s->block == 64 ? block256 : block512)(s->h, s->b);
	}
}

void sha_end(struct sha *s, u8 *out)
{
	// The length at the end takes 8 bytes, or 16 with the larger blocks.
	u64 bits = s->n * 8, w = s->block == 64 ? 4 : 8;
	u8 pad = 0x80, len[16] = {0};
	put_be(len + 2 * w - 8, bits, 8);
	sha_add(s, &pad, 1);
	for (pad = 0; s->n % (u64)s->block != (u64)s->block - 2 * w;)
		sha_add(s, &pad, 1);
	sha_add(s, len, 2 * w);
	for (int i = 0; i < s->size / (int)w; i++)
		put_be(out + (u64)i * w, s->h[i], (int)w);
}

void sha(int bits, const void *data, u64 n, u8 *out)
{
	struct sha s;
	sha_init(&s, bits), sha_add(&s, data, n), sha_end(&s, out);
}

void hmac_with(int bits, const u8 *key, u64 klen, const void *data, u64 n, u8 *out)
{
	struct sha s;
	u8 k[128] = {0};
	u64 block = bits == 256 ? 64 : 128;
	if (klen > block)
		sha(bits, key, klen, k);
	else
		memcpy(k, key, klen);
	for (u64 i = 0; i < block; i++)
		k[i] ^= 0x36;
	sha_init(&s, bits), sha_add(&s, k, block), sha_add(&s, data, n), sha_end(&s, out);
	for (u64 i = 0; i < block; i++)
		k[i] ^= 0x36 ^ 0x5C;
	sha_init(&s, bits), sha_add(&s, k, block), sha_add(&s, out, (u64)bits / 8), sha_end(&s, out);
}

void hmac(const u8 *key, u64 klen, const void *data, u64 n, u8 out[32]) { hmac_with(256, key, klen, data, n, out); }

// ChaCha20 and Poly1305.

static void chacha(const u8 *key, u32 count, const u8 *nonce, u8 out[64])
{
	u32 s[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574}, x[16];
	for (int i = 0; i < 8; i++)
		s[4 + i] = le32(key + 4 * i);
	s[12] = count;
	for (int i = 0; i < 3; i++)
		s[13 + i] = le32(nonce + 4 * i);
	memcpy(x, s, 64);
#define Q(a, b, c, d) x[a] += x[b], x[d] = ROR(x[d] ^ x[a], 16), x[c] += x[d], x[b] = ROR(x[b] ^ x[c], 20), \
	x[a] += x[b], x[d] = ROR(x[d] ^ x[a], 24), x[c] += x[d], x[b] = ROR(x[b] ^ x[c], 25)
	for (int i = 0; i < 10; i++) {
		Q(0, 4, 8, 12), Q(1, 5, 9, 13), Q(2, 6, 10, 14), Q(3, 7, 11, 15);
		Q(0, 5, 10, 15), Q(1, 6, 11, 12), Q(2, 7, 8, 13), Q(3, 4, 9, 14);
	}
	for (int i = 0; i < 16; i++)
		put_le(out + 4 * i, x[i] + s[i], 4);
}

struct poly { u64 h[3], r0, r1, k0, k1; };

// h = (h + block) * r mod 2^130 - 5, in words of 64 bits.
static void poly_block(struct poly *p, const u8 *b)
{
	u128 t = (u128)p->h[0] + le64(b);
	u64 h0 = (u64)t;
	t = (u128)p->h[1] + le64(b + 8) + (u64)(t >> 64);
	u64 h1 = (u64)t, h2 = p->h[2] + 1 + (u64)(t >> 64);
	u128 m0 = (u128)h0 * p->r0, m1 = (u128)h0 * p->r1, a = (u128)h1 * p->r0, m2 = (u128)h1 * p->r1;
	u64 g0 = (u64)m0;
	t = (u128)(u64)m1 + (u64)a + (u64)(m0 >> 64);
	u64 g1 = (u64)t;
	u128 c = (u128)h2 * p->r0;
	t = (t >> 64) + (m1 >> 64) + (a >> 64) + (u64)m2 + (u64)c;
	u64 g2 = (u64)t;
	u64 g3 = (u64)(t >> 64) + (u64)(m2 >> 64) + (u64)(c >> 64) + h2 * p->r1;
	// What is above 130 bits comes back five times.
	u64 l0 = (g2 & ~3ull), l1 = g3;
	t = (u128)g0 + l0;
	g0 = (u64)t;
	t = (u128)g1 + l1 + (u64)(t >> 64);
	g1 = (u64)t;
	g2 = (g2 & 3) + (u64)(t >> 64);
	l0 = l0 >> 2 | l1 << 62, l1 >>= 2;
	t = (u128)g0 + l0;
	p->h[0] = (u64)t;
	t = (u128)g1 + l1 + (u64)(t >> 64);
	p->h[1] = (u64)t, p->h[2] = g2 + (u64)(t >> 64);
}

static void poly_add(struct poly *p, const u8 *d, u64 n)  // Filled up with zeros to 16 bytes.
{
	for (; n >= 16; d += 16, n -= 16)
		poly_block(p, d);
	if (n) {
		u8 b[16] = {0};
		memcpy(b, d, n);
		poly_block(p, b);
	}
}

static void poly_tag(const u8 *key, const u8 *aad, u64 alen, const u8 *d, u64 n, u8 tag[16])
{
	struct poly p = {{0}, le64(key) & 0x0FFFFFFC0FFFFFFFull, le64(key + 8) & 0x0FFFFFFC0FFFFFFCull, le64(key + 16), le64(key + 24)};
	u8 len[16];
	put_le(len, alen, 8), put_le(len + 8, n, 8);
	poly_add(&p, aad, alen), poly_add(&p, d, n), poly_block(&p, len);
	u128 t = (u128)p.h[0] + 5;
	u64 g0 = (u64)t;
	t = (u128)p.h[1] + (u64)(t >> 64);
	u64 g1 = (u64)t, g2 = p.h[2] + (u64)(t >> 64), over = 0 - (g2 >> 2 & 1);  // All ones when h is the prime or more.
	g0 = (g0 & over) | (p.h[0] & ~over), g1 = (g1 & over) | (p.h[1] & ~over);
	t = (u128)g0 + p.k0;
	put_le(tag, (u64)t, 8);
	put_le(tag + 8, g1 + p.k1 + (u64)(t >> 64), 8);
}

static void chacha_run(const u8 *key, const u8 *nonce, u8 *d, u64 n)
{
	u8 b[64];
	for (u32 c = 1; n; c++) {
		chacha(key, c, nonce, b);
		u64 k = MIN(n, 64);
		for (u64 i = 0; i < k; i++)
			d[i] ^= b[i];
		d += k, n -= k;
	}
}

// AES in Galois/Counter mode, with the instructions that the processor has. A key of 16 bytes
// takes 10 rounds, and one of 32 bytes takes 14.

struct aes { uint8x16_t k[15]; int rounds; };

static void aes_key(int cipher, const u8 *key, struct aes *a)
{
	u32 w[60];
	int n = cipher == AES256_GCM ? 8 : 4;
	a->rounds = n + 6;
	memcpy(w, key, (u64)n * 4);
	u8 r = 1;
	for (int i = n; i < 4 * (a->rounds + 1); i++) {
		u32 t = w[i - 1];
		if (i % n == 0 || (n == 8 && i % 8 == 4)) {
			// The table lookup of AES, without its shift of rows: all columns are the same.
			t = vgetq_lane_u32(vreinterpretq_u32_u8(vaeseq_u8(vreinterpretq_u8_u32(vdupq_n_u32(t)), vdupq_n_u8(0))), 0);
			if (i % n == 0) {
				t = ROR(t, 8) ^ r;
				r = (u8)(r << 1 ^ (r >> 7) * 0x1B);
			}
		}
		w[i] = w[i - n] ^ t;
	}
	memcpy(a->k, w, 16 * (u64)(a->rounds + 1));
}

static uint8x16_t aes(const struct aes *a, uint8x16_t b)
{
	int last = a->rounds - 1;
	for (int i = 0; i < last; i++)
		b = vaesmcq_u8(vaeseq_u8(b, a->k[i]));
	return veorq_u8(vaeseq_u8(b, a->k[last]), a->k[last + 1]);
}

static u128 mul(u64 a, u64 b) { return (u128)vmull_p64((poly64_t)a, (poly64_t)b); }

static void ghash(u64 y[2], const u64 h[2], const u8 *d, u64 n)
{
	while (n) {
		u8 b[16] = {0};
		u64 k = MIN(n, 16), v[2];
		memcpy(b, d, k);
		vst1q_u8((u8 *)v, vrbitq_u8(vld1q_u8(b)));
		d += k, n -= k;
		u64 a0 = y[0] ^ v[0], a1 = y[1] ^ v[1];
		u128 lo = mul(a0, h[0]), hi = mul(a1, h[1]), mid = mul(a0, h[1]) ^ mul(a1, h[0]);
		lo ^= mid << 64, hi ^= mid >> 64;
		// x^128 is x^7 + x^2 + x + 1.
		u128 t = mul((u64)(hi >> 64), 0x87), s = mul((u64)hi, 0x87);
		lo ^= s ^ t << 64;
		lo ^= mul((u64)(t >> 64), 0x87);
		y[0] = (u64)lo, y[1] = (u64)(lo >> 64);
	}
}

static void gcm_run(const struct aes *k, const u8 *nonce, u8 *d, u64 n)
{
	u8 c[16], b[16];
	memcpy(c, nonce, 12);
	for (u32 i = 2; n; i++) {
		put_be(c + 12, i, 4);
		vst1q_u8(b, aes(k, vld1q_u8(c)));
		u64 m = MIN(n, 16);
		for (u64 j = 0; j < m; j++)
			d[j] ^= b[j];
		d += m, n -= m;
	}
}

static void gcm_tag(const struct aes *k, const u8 *nonce, const u8 *aad, u64 alen, const u8 *d, u64 n, u8 tag[16])
{
	u64 h[2], y[2] = {0};
	u8 c[16], len[16];
	vst1q_u8((u8 *)h, vrbitq_u8(aes(k, vdupq_n_u8(0))));
	put_be(len, alen * 8, 8), put_be(len + 8, n * 8, 8);
	ghash(y, h, aad, alen), ghash(y, h, d, n), ghash(y, h, len, 16);
	memcpy(c, nonce, 12), put_be(c + 12, 1, 4);
	vst1q_u8(tag, veorq_u8(vrbitq_u8(vld1q_u8((u8 *)y)), aes(k, vld1q_u8(c))));
}

static void tag_of(int cipher, const u8 *key, const struct aes *k, const u8 *nonce, const u8 *aad, u64 alen, const u8 *d, u64 n, u8 *tag)
{
	u8 b[64];
	if (cipher != CHACHA20) {
		gcm_tag(k, nonce, aad, alen, d, n, tag);
		return;
	}
	chacha(key, 0, nonce, b);
	poly_tag(b, aad, alen, d, n, tag);
}

void seal(int cipher, const u8 *key, const u8 nonce[12], const u8 *aad, u64 alen, u8 *d, u64 n)
{
	struct aes k;
	if (cipher != CHACHA20)
		aes_key(cipher, key, &k), gcm_run(&k, nonce, d, n);
	else
		chacha_run(key, nonce, d, n);
	tag_of(cipher, key, &k, nonce, aad, alen, d, n, d + n);
}

int unseal(int cipher, const u8 *key, const u8 nonce[12], const u8 *aad, u64 alen, u8 *d, u64 n)
{
	struct aes k;
	u8 tag[16];
	if (cipher != CHACHA20)
		aes_key(cipher, key, &k);
	tag_of(cipher, key, &k, nonce, aad, alen, d, n, tag);
	if (!same(tag, d + n, 16))
		return 0;
	if (cipher != CHACHA20)
		gcm_run(&k, nonce, d, n);
	else
		chacha_run(key, nonce, d, n);
	return 1;
}

// X25519. A number is five words of 51 bits.

typedef u64 fe[5];
#define M51 ((1ull << 51) - 1)

static void fe_mul(fe r, const fe a, const fe b)
{
	u128 t[5] = {0};
	for (int i = 0; i < 5; i++)
		for (int j = 0; j < 5; j++)
			t[(i + j) % 5] += (u128)a[i] * (i + j > 4 ? 19 * b[j] : b[j]);
	u64 c = 0;
	for (int i = 0; i < 5; i++) {
		t[i] += c;
		r[i] = (u64)t[i] & M51, c = (u64)(t[i] >> 51);
	}
	r[0] += 19 * c, r[1] += r[0] >> 51, r[0] &= M51;
}

static void fe_add(fe r, const fe a, const fe b) { for (int i = 0; i < 5; i++) r[i] = a[i] + b[i]; }

static void fe_sub(fe r, const fe a, const fe b)  // Adds four times the prime, so that nothing goes below zero.
{
	for (int i = 0; i < 5; i++)
		r[i] = a[i] + (i ? 4 * M51 : 4 * (M51 - 18)) - b[i];
}

static void fe_swap(fe a, fe b, u64 yes)
{
	for (int i = 0; i < 5; i++) {
		u64 t = (a[i] ^ b[i]) & (0 - yes);
		a[i] ^= t, b[i] ^= t;
	}
}

void x25519(u8 out[32], const u8 secret[32], const u8 point[32])
{
	u8 k[32];
	memcpy(k, secret, 32);
	k[0] &= 248, k[31] = (k[31] & 127) | 64;
	fe x1 = {le64(point) & M51, le64(point + 6) >> 3 & M51, le64(point + 12) >> 6 & M51, le64(point + 19) >> 1 & M51, le64(point + 24) >> 12 & M51};
	fe x2 = {1}, z2 = {0}, x3, z3 = {1}, a, aa, b, bb, e, c, d, da, cb;
	static const fe small = {121665};
	memcpy(x3, x1, sizeof x1);
	u64 swap = 0;
	for (int i = 254; i >= 0; i--) {
		u64 bit = k[i / 8] >> (i % 8) & 1;
		fe_swap(x2, x3, swap ^ bit), fe_swap(z2, z3, swap ^ bit);
		swap = bit;
		fe_add(a, x2, z2), fe_mul(aa, a, a), fe_sub(b, x2, z2), fe_mul(bb, b, b), fe_sub(e, aa, bb);
		fe_add(c, x3, z3), fe_sub(d, x3, z3), fe_mul(da, d, a), fe_mul(cb, c, b);
		fe_add(x3, da, cb), fe_mul(x3, x3, x3);
		fe_sub(z3, da, cb), fe_mul(z3, z3, z3), fe_mul(z3, z3, x1);
		fe_mul(x2, aa, bb);
		fe_mul(z2, small, e), fe_add(z2, z2, aa), fe_mul(z2, z2, e);
	}
	fe_swap(x2, x3, swap), fe_swap(z2, z3, swap);
	// Divide: z^(p - 2). All its bits are ones but the second and the fourth.
	fe r = {1};
	for (int i = 254; i >= 0; i--) {
		fe_mul(r, r, r);
		if (i != 2 && i != 4)
			fe_mul(r, r, z2);
	}
	fe_mul(r, r, x2);
	for (int k = 0; k < 2; k++) {
		for (int i = 0; i < 4; i++)
			r[i + 1] += r[i] >> 51, r[i] &= M51;
		r[0] += 19 * (r[4] >> 51), r[4] &= M51;
	}
	u64 q = (r[0] + 19) >> 51;  // Is it the prime or more?
	for (int i = 1; i < 5; i++)
		q = (r[i] + q) >> 51;
	r[0] += 19 * q;
	for (int i = 0; i < 4; i++)
		r[i + 1] += r[i] >> 51, r[i] &= M51;
	r[4] &= M51;
	put_le(out, r[0] | r[1] << 51, 8), put_le(out + 8, r[1] >> 13 | r[2] << 38, 8);
	put_le(out + 16, r[2] >> 26 | r[3] << 25, 8), put_le(out + 24, r[3] >> 39 | r[4] << 12, 8);
}

// Large numbers for checking signatures: up to 4096 bits, lowest word first, in
// Montgomery's form while they are multiplied.

#define WORDS 64
struct mod { u64 m[WORDS], one[WORDS], rr[WORDS], inv; int n; };

static int big_less(const u64 *a, const u64 *b, int n)
{
	while (n--)
		if (a[n] != b[n])
			return a[n] < b[n];
	return 0;
}

static u64 big_sub(u64 *r, const u64 *a, const u64 *b, int n)
{
	u64 borrow = 0;
	for (int i = 0; i < n; i++) {
		u128 t = (u128)a[i] - b[i] - borrow;
		r[i] = (u64)t, borrow = (u64)(t >> 64) & 1;
	}
	return borrow;
}

static void mod_add(const struct mod *m, u64 *r, const u64 *a, const u64 *b)
{
	u64 c = 0;
	for (int i = 0; i < m->n; i++) {
		u128 t = (u128)a[i] + b[i] + c;
		r[i] = (u64)t, c = (u64)(t >> 64);
	}
	if (c || !big_less(r, m->m, m->n))
		big_sub(r, r, m->m, m->n);
}

static void mod_sub(const struct mod *m, u64 *r, const u64 *a, const u64 *b)
{
	if (big_sub(r, a, b, m->n)) {
		u64 c = 0;
		for (int i = 0; i < m->n; i++) {
			u128 t = (u128)r[i] + m->m[i] + c;
			r[i] = (u64)t, c = (u64)(t >> 64);
		}
	}
}

static void mod_mul(const struct mod *m, u64 *r, const u64 *a, const u64 *b)
{
	u64 t[WORDS + 2] = {0};
	int n = m->n;
	for (int i = 0; i < n; i++) {
		u64 c = 0;
		for (int j = 0; j < n; j++) {
			u128 v = (u128)a[j] * b[i] + t[j] + c;
			t[j] = (u64)v, c = (u64)(v >> 64);
		}
		u128 v = (u128)t[n] + c;
		t[n] = (u64)v, t[n + 1] = (u64)(v >> 64);
		u64 q = t[0] * m->inv;
		v = (u128)q * m->m[0] + t[0], c = (u64)(v >> 64);
		for (int j = 1; j < n; j++) {
			v = (u128)q * m->m[j] + t[j] + c;
			t[j - 1] = (u64)v, c = (u64)(v >> 64);
		}
		v = (u128)t[n] + c;
		t[n - 1] = (u64)v, t[n] = t[n + 1] + (u64)(v >> 64);
	}
	if (t[n] || !big_less(t, m->m, n))
		big_sub(r, t, m->m, n);
	else
		memcpy(r, t, (u64)n * 8);
}

// The modulus is odd, and its highest word is not zero.
static void mod_set(struct mod *m, const u64 *v, int n)
{
	memset(m, 0, sizeof *m);
	memcpy(m->m, v, (u64)n * 8);
	m->n = n;
	u64 x = 1;
	for (int i = 0; i < 6; i++)
		x *= 2 - v[0] * x;
	m->inv = 0 - x;
	u64 r[WORDS] = {1};
	if (n == 1 && v[0] == 1)
		r[0] = 0;
	for (int i = 0; i < 128 * n; i++) {
		if (i == 64 * n)
			memcpy(m->one, r, sizeof r);
		mod_add(m, r, r, r);
	}
	memcpy(m->rr, r, sizeof r);
}

static void mod_pow(const struct mod *m, u64 *r, const u64 *a, const u64 *e, int words)
{
	u64 t[WORDS];
	memcpy(t, m->one, sizeof t);
	for (int i = words * 64; i--;) {
		mod_mul(m, t, t, t);
		if (e[i / 64] >> (i % 64) & 1)
			mod_mul(m, t, t, a);
	}
	memcpy(r, t, (u64)m->n * 8);
}

static int big_read(u64 *r, int words, const u8 *p, u64 n)
{
	while (n && !*p)
		p++, n--;
	if (n > (u64)words * 8)
		return 0;
	memset(r, 0, (u64)words * 8);
	for (u64 i = 0; i < n; i++)
		r[i / 8] |= (u64)p[n - 1 - i] << (i % 8 * 8);
	return 1;
}

int rsa_check(int pss, int bits, const u8 *hash, const u8 *n, u64 nlen, const u8 *e, u64 elen, const u8 *sig, u64 slen)
{
	static const u8 kinds[3][19] = {
		{0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20},
		{0x30, 0x41, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x02, 0x05, 0x00, 0x04, 0x30},
		{0x30, 0x51, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x03, 0x05, 0x00, 0x04, 0x40}};
	static struct mod m;
	u64 num[WORDS], s[WORDS], ex[1];
	u8 em[512], want[512];
	u64 hl = (u64)bits / 8;
	while (nlen && !*n)
		n++, nlen--;
	if (nlen < 256 || nlen > 512 || nlen % 8 || !(n[0] & 0x80) || !(n[nlen - 1] & 1) || slen != nlen)
		return 0;
	int w = (int)nlen / 8;
	if (!big_read(num, w, n, nlen) || !big_read(s, w, sig, slen) || !big_less(s, num, w) || !big_read(ex, 1, e, elen) || ex[0] < 3 || ex[0] >> 32)
		return 0;
	mod_set(&m, num, w);
	mod_mul(&m, s, s, m.rr);
	mod_pow(&m, s, s, ex, 1);
	u64 one[WORDS] = {1};
	mod_mul(&m, s, s, one);
	for (int i = 0; i < w; i++)
		put_be(em + nlen - 8 - 8 * i, s[i], 8);
	if (!pss) {
		// There is only one right answer, so it is built and compared.
		memset(want, 0xFF, nlen);
		want[0] = 0, want[1] = 1, want[nlen - hl - 20] = 0;
		memcpy(want + nlen - hl - 19, kinds[bits == 256 ? 0 : bits == 384 ? 1 : 2], 19);
		memcpy(want + nlen - hl, hash, hl);
		return same(want, em, nlen);
	}
	u64 dl = nlen - hl - 1;
	u8 *h = em + dl, mask[64], c[4];
	struct sha d;
	if (em[nlen - 1] != 0xBC || em[0] & 0x80)
		return 0;
	for (u64 i = 0; i * hl < dl; i++) {
		put_be(c, i, 4);
		sha_init(&d, bits), sha_add(&d, h, hl), sha_add(&d, c, 4), sha_end(&d, mask);
		for (u64 j = 0; j < hl && i * hl + j < dl; j++)
			em[i * hl + j] ^= mask[j];
	}
	em[0] &= 0x7F;
	for (u64 i = 0; i < dl - hl - 1; i++)
		if (em[i])
			return 0;
	if (em[dl - hl - 1] != 1)
		return 0;
	static const u8 zero[8];
	sha_init(&d, bits), sha_add(&d, zero, 8), sha_add(&d, hash, hl), sha_add(&d, em + dl - hl, hl), sha_end(&d, mask);
	return same(mask, h, hl);
}

// The curves P-256 and P-384: y^2 = x^3 - 3x + b.

struct curve { int n; const char *p, *q, *b, *x, *y; };
static const struct curve CURVES[2] = {
	{4, "ffffffff00000001000000000000000000000000ffffffffffffffffffffffff", "ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551",
	 "5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63bce3c3e27d2604b", "6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296",
	 "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5"},
	{6, "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffeffffffff0000000000000000ffffffff",
	 "ffffffffffffffffffffffffffffffffffffffffffffffffc7634d81f4372ddf581a0db248b0a77aecec196accc52973",
	 "b3312fa7e23ee7e4988e056be3f82d19181d9c6efe8141120314088f5013875ac656398d8a2ed19d2a85c8edd3ec2aef",
	 "aa87ca22be8b05378eb1c71ef320ad746e1d3b628ba79b9859f741e082542a385502f25dbf55296c3a545e3872760ab7",
	 "3617de4a96262c6f5d9e98bf9292dc29f8f41dbd289a147ce9da3113b5f0b8c00a60b1ce1d7e819d7a431d7c90ea0e5f"}};

struct point { u64 x[6], y[6], z[6]; };

static void from_hex(u64 *r, const char *s, int n)
{
	memset(r, 0, (u64)n * 8);
	for (int i = 0; i < n * 16; i++) {
		int c = s[n * 16 - 1 - i];
		r[i / 16] |= (u64)(c <= '9' ? c - '0' : c - 'a' + 10) << (i % 16 * 4);
	}
}

static int is_zero(const u64 *a, int n)
{
	u64 v = 0;
	while (n--)
		v |= a[n];
	return !v;
}

static void pt_double(const struct mod *m, struct point *r, const struct point *a)
{
	u64 d[6], g[6], b[6], t[6], u[6];
	mod_mul(m, d, a->z, a->z), mod_mul(m, g, a->y, a->y), mod_mul(m, b, a->x, g);
	mod_sub(m, t, a->x, d), mod_add(m, u, a->x, d), mod_mul(m, t, t, u);
	mod_add(m, u, t, t), mod_add(m, t, u, t);  // t = 3 (x - z^2) (x + z^2)
	mod_add(m, u, a->y, a->z), mod_mul(m, u, u, u), mod_sub(m, u, u, g), mod_sub(m, r->z, u, d);
	mod_add(m, b, b, b), mod_add(m, b, b, b);  // b = 4 x y^2
	mod_mul(m, u, t, t), mod_sub(m, u, u, b), mod_sub(m, r->x, u, b);
	mod_sub(m, b, b, r->x), mod_mul(m, b, b, t);
	mod_mul(m, g, g, g), mod_add(m, g, g, g), mod_add(m, g, g, g), mod_add(m, g, g, g);
	mod_sub(m, r->y, b, g);
}

static void pt_add(const struct mod *m, struct point *r, const struct point *a, const struct point *b)
{
	u64 za[6], zb[6], u1[6], u2[6], s1[6], s2[6], h[6], v[6], hh[6], hhh[6], t[6];
	if (is_zero(a->z, m->n) || is_zero(b->z, m->n)) {
		*r = is_zero(a->z, m->n) ? *b : *a;
		return;
	}
	mod_mul(m, za, a->z, a->z), mod_mul(m, zb, b->z, b->z);
	mod_mul(m, u1, a->x, zb), mod_mul(m, u2, b->x, za);
	mod_mul(m, s1, a->y, b->z), mod_mul(m, s1, s1, zb), mod_mul(m, s2, b->y, a->z), mod_mul(m, s2, s2, za);
	mod_sub(m, h, u2, u1), mod_sub(m, v, s2, s1);
	if (is_zero(h, m->n)) {
		if (is_zero(v, m->n))
			pt_double(m, r, a);
		else
			memset(r, 0, sizeof *r);
		return;
	}
	mod_mul(m, hh, h, h), mod_mul(m, hhh, hh, h), mod_mul(m, u1, u1, hh);
	mod_mul(m, t, a->z, b->z), mod_mul(m, r->z, t, h);
	mod_mul(m, t, v, v), mod_sub(m, t, t, hhh), mod_sub(m, t, t, u1), mod_sub(m, r->x, t, u1);
	mod_sub(m, t, u1, r->x), mod_mul(m, t, t, v), mod_mul(m, s1, s1, hhh), mod_sub(m, r->y, t, s1);
}

int ecdsa_check(int curve, const u8 *hash, u64 hlen, const u8 *key, u64 klen, const u8 *r, u64 rlen, const u8 *s, u64 slen)
{
	static struct mod p, q;
	const struct curve *c = &CURVES[curve == 384];
	int n = c->n;
	u64 size = (u64)n * 8, v[6], rn[6], sn[6], e[6], u1[6], u2[6], one[WORDS] = {1}, t[6], b[6];
	struct point g = {0}, k = {0}, both, sum = {0};
	if (klen != 1 + 2 * size || key[0] != 4)
		return 0;
	from_hex(v, c->p, n), mod_set(&p, v, n), from_hex(v, c->q, n), mod_set(&q, v, n);
	if (!big_read(rn, n, r, rlen) || !big_read(sn, n, s, slen) || is_zero(rn, n) || is_zero(sn, n) || !big_less(rn, q.m, n) || !big_less(sn, q.m, n))
		return 0;
	big_read(k.x, n, key + 1, size), big_read(k.y, n, key + 1 + size, size);
	if (!big_less(k.x, p.m, n) || !big_less(k.y, p.m, n))
		return 0;
	from_hex(g.x, c->x, n), from_hex(g.y, c->y, n), from_hex(b, c->b, n);
	mod_mul(&p, k.x, k.x, p.rr), mod_mul(&p, k.y, k.y, p.rr), mod_mul(&p, g.x, g.x, p.rr), mod_mul(&p, g.y, g.y, p.rr), mod_mul(&p, b, b, p.rr);
	memcpy(k.z, p.one, size), memcpy(g.z, p.one, size);
	// Is the key a point of the curve?
	mod_mul(&p, t, k.x, k.x), mod_mul(&p, t, t, k.x);
	for (int i = 0; i < 3; i++)
		mod_sub(&p, t, t, k.x);
	mod_add(&p, t, t, b), mod_mul(&p, v, k.y, k.y);
	if (memcmp(t, v, size))
		return 0;
	big_read(e, n, hash, MIN(hlen, size));
	if (!big_less(e, q.m, n))
		big_sub(e, e, q.m, n);
	// u1 = e / s and u2 = r / s
	u64 two[6] = {2}, ex[6];
	big_sub(ex, q.m, two, n);
	mod_mul(&q, sn, sn, q.rr), mod_pow(&q, sn, sn, ex, n);
	mod_mul(&q, u1, e, sn), mod_mul(&q, u2, rn, sn);
	pt_add(&p, &both, &g, &k);
	for (int i = n * 64; i--;) {
		int j = (int)(u1[i / 64] >> (i % 64) & 1) | (int)(u2[i / 64] >> (i % 64) & 1) << 1;
		struct point d;
		if (!is_zero(sum.z, n))
			pt_double(&p, &d, &sum), sum = d;
		if (j)
			pt_add(&p, &d, &sum, j == 1 ? &g : j == 2 ? &k : &both), sum = d;
	}
	if (is_zero(sum.z, n))
		return 0;
	big_sub(ex, p.m, two, n);
	mod_pow(&p, t, sum.z, ex, n), mod_mul(&p, t, t, t), mod_mul(&p, t, t, sum.x), mod_mul(&p, t, t, one);
	if (!big_less(t, q.m, n))
		big_sub(t, t, q.m, n);
	return !memcmp(t, rn, size);
}

// Agreeing on a key over P-256. The code above is for public numbers and takes its time from them, so
// this has its own arithmetic, without a branch or an address that depends on the secret. A number is
// four words in Montgomery's form. The points are x/z and y/z, and one formula adds any two of them,
// also a point to itself (Renes, Costello and Batina, "Complete addition formulas", number 4).

typedef u64 f4[4];
struct flat { f4 x, y, z; };
static const f4 P4 = {~0ull, 0xFFFFFFFFull, 0, 0xFFFFFFFF00000001ull};

// r = c 2^256 + t, less the prime when it is the prime or more.
static void f4_less(f4 r, const u64 *t, u64 c)
{
	f4 d;
	u64 keep = 0 - (big_sub(d, t, P4, 4) & (c ^ 1));
	for (int i = 0; i < 4; i++)
		r[i] = (t[i] & keep) | (d[i] & ~keep);
}

static void f4_mul(f4 r, const f4 a, const f4 b)
{
	u64 t[6] = {0};
	for (int i = 0; i < 4; i++) {
		u64 c = 0;
		for (int j = 0; j < 4; j++) {
			u128 v = (u128)a[j] * b[i] + t[j] + c;
			t[j] = (u64)v, c = (u64)(v >> 64);
		}
		u128 v = (u128)t[4] + c;
		t[4] = (u64)v, t[5] = (u64)(v >> 64);
		u64 q = t[0];  // The prime ends in 64 ones, so this is the number that makes the lowest word zero.
		v = (u128)q * P4[0] + t[0], c = (u64)(v >> 64);
		for (int j = 1; j < 4; j++) {
			v = (u128)q * P4[j] + t[j] + c;
			t[j - 1] = (u64)v, c = (u64)(v >> 64);
		}
		v = (u128)t[4] + c;
		t[3] = (u64)v, t[4] = t[5] + (u64)(v >> 64);
	}
	f4_less(r, t, t[4]);
}

static void f4_add(f4 r, const f4 a, const f4 b)
{
	f4 t;
	u64 c = 0;
	for (int i = 0; i < 4; i++) {
		u128 v = (u128)a[i] + b[i] + c;
		t[i] = (u64)v, c = (u64)(v >> 64);
	}
	f4_less(r, t, c);
}

static void f4_sub(f4 r, const f4 a, const f4 b)
{
	u64 under = 0 - big_sub(r, a, b, 4), c = 0;
	for (int i = 0; i < 4; i++) {
		u128 v = (u128)r[i] + (P4[i] & under) + c;
		r[i] = (u64)v, c = (u64)(v >> 64);
	}
}

static void flat_add(struct flat *r, const struct flat *p, const struct flat *q, const f4 b)
{
	f4 t0, t1, t2, t3, t4, x, y, z;
	f4_mul(t0, p->x, q->x), f4_mul(t1, p->y, q->y), f4_mul(t2, p->z, q->z);
	f4_add(t3, p->x, p->y), f4_add(t4, q->x, q->y), f4_mul(t3, t3, t4);
	f4_add(t4, t0, t1), f4_sub(t3, t3, t4), f4_add(t4, p->y, p->z);
	f4_add(x, q->y, q->z), f4_mul(t4, t4, x), f4_add(x, t1, t2);
	f4_sub(t4, t4, x), f4_add(x, p->x, p->z), f4_add(y, q->x, q->z);
	f4_mul(x, x, y), f4_add(y, t0, t2), f4_sub(y, x, y);
	f4_mul(z, b, t2), f4_sub(x, y, z), f4_add(z, x, x);
	f4_add(x, x, z), f4_sub(z, t1, x), f4_add(x, t1, x);
	f4_mul(y, b, y), f4_add(t1, t2, t2), f4_add(t2, t1, t2);
	f4_sub(y, y, t2), f4_sub(y, y, t0), f4_add(t1, y, y);
	f4_add(y, t1, y), f4_add(t1, t0, t0), f4_add(t0, t1, t0);
	f4_sub(t0, t0, t2), f4_mul(t1, t4, y), f4_mul(t2, t0, y);
	f4_mul(y, x, z), f4_add(r->y, y, t2), f4_mul(x, t3, x);
	f4_sub(r->x, x, t1), f4_mul(z, t4, z), f4_mul(t1, t3, t0);
	f4_add(r->z, z, t1);
}

int p256(u8 out[65], const u8 secret[32], const u8 *point)
{
	static const f4 one = {1};
	f4 r1 = {1}, rr, b, v, t;
	struct flat g, sum = {0}, both;
	for (int i = 0; i < 512; i++) {
		if (i == 256)
			memcpy(v, r1, sizeof v);
		f4_add(r1, r1, r1);
	}
	memcpy(rr, r1, sizeof rr), memcpy(r1, v, sizeof r1);  // 2^512 and 2^256.
	from_hex(b, CURVES[0].b, 4), f4_mul(b, b, rr);
	if (point) {
		if (point[0] != 4 || !big_read(g.x, 4, point + 1, 32) || !big_read(g.y, 4, point + 33, 32) || !big_less(g.x, P4, 4) || !big_less(g.y, P4, 4))
			return 0;
	} else {
		from_hex(g.x, CURVES[0].x, 4), from_hex(g.y, CURVES[0].y, 4);
	}
	f4_mul(g.x, g.x, rr), f4_mul(g.y, g.y, rr), memcpy(g.z, r1, sizeof r1);
	// Only a point of the curve, or the answer would tell something about the secret.
	f4_mul(t, g.x, g.x), f4_mul(t, t, g.x);
	for (int i = 0; i < 3; i++)
		f4_sub(t, t, g.x);
	f4_add(t, t, b), f4_mul(v, g.y, g.y);
	if (memcmp(t, v, sizeof t))
		return 0;
	memcpy(sum.y, r1, sizeof r1);
	for (int i = 0; i < 256; i++) {
		u64 take = 0 - (u64)(secret[i / 8] >> (7 - i % 8) & 1);
		flat_add(&sum, &sum, &sum, b), flat_add(&both, &sum, &g, b);
		for (int j = 0; j < 4; j++) {
			sum.x[j] ^= (sum.x[j] ^ both.x[j]) & take;
			sum.y[j] ^= (sum.y[j] ^ both.y[j]) & take;
			sum.z[j] ^= (sum.z[j] ^ both.z[j]) & take;
		}
	}
	if (is_zero(sum.z, 4))
		return 0;
	// Divide: z^(p - 2). The number of steps is the same for every secret.
	memcpy(v, r1, sizeof v);
	for (int i = 256; i--;) {
		f4_mul(v, v, v);
		if ((i / 64 ? P4[i / 64] : P4[0] - 2) >> (i % 64) & 1)
			f4_mul(v, v, sum.z);
	}
	f4_mul(sum.x, sum.x, v), f4_mul(sum.y, sum.y, v), f4_mul(sum.x, sum.x, one), f4_mul(sum.y, sum.y, one);
	out[0] = 4;
	for (int i = 0; i < 4; i++)
		put_be(out + 25 - 8 * i, sum.x[i], 8), put_be(out + 57 - 8 * i, sum.y[i], 8);
	return 1;
}
