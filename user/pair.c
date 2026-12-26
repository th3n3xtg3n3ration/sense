// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "pair.h"

static void clean(void *p, u64 n)
{
	memset(p, 0, n);
	asm volatile("" : : "r"(p) : "memory");
}

void pair_public(const u8 secret[32], u8 out[32]) { x25519(out, secret, (const u8[32]){9}); }

void pair_begin(struct pair *p, int caller, const u8 secret[32], const u8 chance[64])
{
	*p = (struct pair){.caller = caller};
	memcpy(p->e, chance, 32), memcpy(p->s, secret, 32);
	pair_public(p->e, p->mine), pair_public(p->s, p->mine + 32), memcpy(p->mine + 64, chance + 32, 32);
}

int pair_turn(const struct pair *p) { return p->step == PAIR_STEPS ? -1 : p->step % 2 == !p->caller; }
int pair_length(const struct pair *p) { return p->step == 1 || p->step == 2 ? 96 : 32; }

static void promise_of(const u8 *all, u8 out[32])
{
	u8 b[104] = "promise";
	memcpy(b + 8, all, 96);
	sha(256, b, sizeof b, out);
}

// The keys and the digits, out of the numbers of both.
static int agree(struct pair *p)
{
	const u8 *a = p->caller ? p->mine : p->theirs, *b = p->caller ? p->theirs : p->mine;
	u8 d[96], said[32], root[32], out[32], none[32] = {0};
	struct sha h;
	sha_init(&h, 256), sha_add(&h, "Sense home 1", 12), sha_add(&h, a, 96), sha_add(&h, b, 96), sha_end(&h, said);
	x25519(d, p->e, p->theirs);
	x25519(d + 32, p->caller ? p->s : p->e, p->caller ? p->theirs : p->theirs + 32);  // The caller's S with the other E.
	x25519(d + 64, p->caller ? p->e : p->s, p->caller ? p->theirs + 32 : p->theirs);  // The other S with the caller's E.
	int ok = !same(d, none, 32) && !same(d + 32, none, 32) && !same(d + 64, none, 32);  // A point that gives always the same is no key.
	hmac(said, 32, d, sizeof d, root);
	hmac(root, 32, "caller", 6, p->key[0]), hmac(root, 32, "waiter", 6, p->key[1]);
	hmac(root, 32, "proof caller", 12, p->proof[0]), hmac(root, 32, "proof waiter", 12, p->proof[1]);
	sha_init(&h, 256), sha_add(&h, "digits", 6), sha_add(&h, said, 32), sha_end(&h, out);
	u64 n = 0;
	for (int i = 0; i < 8; i++)
		n = n << 8 | out[i];
	n %= 1000000;
	for (int i = 5; i >= 0; i--, n /= 10)
		p->code[i] = (char)('0' + n % 10);
	clean(d, sizeof d), clean(root, sizeof root), clean(p->e, 32), clean(p->s, 32);
	return ok;
}

void pair_say(struct pair *p, u8 *out)
{
	if (!p->step)
		promise_of(p->mine, out);
	else if (p->step < 3)
		memcpy(out, p->mine, 96);
	else
		memcpy(out, p->proof[!p->caller], 32);
	p->step++;
}

int pair_hear(struct pair *p, const u8 *in)
{
	int ok = 1;
	if (!p->step) {
		memcpy(p->promise, in, 32);
	} else if (p->step < 3) {
		u8 h[32];
		memcpy(p->theirs, in, 96);
		promise_of(p->theirs, h);
		// The own words, sent back, are nobody.
		ok = (p->caller || same(h, p->promise, 32)) && !same(p->theirs + 32, p->mine + 32, 32) && !same(p->theirs, p->mine, 32);
		ok = ok && agree(p);  // Now this side has all of it.
	} else {
		ok = same(in, p->proof[p->caller], 32);
	}
	p->step++;
	return ok;
}

void talk_begin(const struct pair *p, struct talk *out, struct talk *in)
{
	*out = *in = (struct talk){0};
	memcpy(out->key, p->key[!p->caller], 32), memcpy(in->key, p->key[p->caller], 32);
}

static void nonce_of(struct talk *t, u8 nonce[12])
{
	memset(nonce, 0, 12);
	memcpy(nonce + 4, &t->n, 8);
	t->n++;
}

u32 talk_seal(struct talk *t, const u8 *d, u32 n, u8 *out)
{
	u8 nonce[12];
	out[0] = (u8)(n >> 8), out[1] = (u8)n;
	nonce_of(t, nonce), seal(CHACHA20, t->key, nonce, NULL, 0, out, 2);
	memcpy(out + 18, d, n);
	nonce_of(t, nonce), seal(CHACHA20, t->key, nonce, NULL, 0, out + 18, n);
	return n + TALK_MORE;
}

int talk_length(struct talk *t, const u8 head[18])
{
	u8 b[18], nonce[12];
	memcpy(b, head, 18);
	nonce_of(t, nonce);
	if (!unseal(CHACHA20, t->key, nonce, NULL, 0, b, 2))
		return -1;
	int n = b[0] << 8 | b[1];
	return n > TALK_MAX ? -1 : n + 16;
}

int talk_open(struct talk *t, u8 *d, u32 n)
{
	u8 nonce[12];
	nonce_of(t, nonce);
	return n >= 16 && unseal(CHACHA20, t->key, nonce, NULL, 0, d, n - 16) ? (int)n - 16 : -1;
}
