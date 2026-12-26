// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Two machines that meet, also with somebody in between and with damaged messages.
#include "../user/pair.h"

int printf(const char *, ...), rand(void);
_Noreturn void exit(int);

#define CHECK(c) do { if (!(c)) { printf("pair_test.c:%d: %s\n", __LINE__, #c); exit(1); } } while (0)
static void chance(u8 *b, int n) { while (n--) *b++ = (u8)(rand() >> 7); }

static struct pair start(int caller, const u8 *secret)
{
	struct pair p;
	u8 r[64];
	chance(r, 64);
	pair_begin(&p, caller, secret, r);
	return p;
}

// Lets the two talk, and turns one bit of message `hurt`. True when both came to the end.
static int meet(struct pair *a, struct pair *b, int hurt)
{
	for (int i = 0; i < PAIR_STEPS; i++) {
		struct pair *from = i % 2 ? b : a, *to = i % 2 ? a : b;
		u8 m[PAIR_MAX];
		int n = pair_length(from);
		CHECK(pair_turn(from) == 1 && pair_turn(to) == 0 && pair_length(to) == n);
		pair_say(from, m);
		if (i == hurt)
			m[rand() % n] ^= (u8)(1 << rand() % 8);
		if (!pair_hear(to, m))
			return 0;
	}
	CHECK(pair_turn(a) == -1 && pair_turn(b) == -1);
	return 1;
}

int main(void)
{
	u8 sa[32], sb[32], sx[32], pa[32], pb[32];
	chance(sa, 32), chance(sb, 32), chance(sx, 32);
	pair_public(sa, pa), pair_public(sb, pb);
	char first[8] = "";
	for (int i = 0; i < 40; i++) {
		struct pair a = start(1, sa), b = start(0, sb);
		CHECK(meet(&a, &b, -1) && !strcmp(a.code, b.code) && strlen(a.code) == 6 && strcmp(a.code, first));
		CHECK(!memcmp(a.theirs + 32, pb, 32) && !memcmp(b.theirs + 32, pa, 32));
		strlcpy(first, a.code, sizeof first);
		struct talk ao, ai, bo, bi;
		talk_begin(&a, &ao, &ai), talk_begin(&b, &bo, &bi);
		CHECK(memcmp(ao.key, ai.key, 32) && !memcmp(ao.key, bi.key, 32) && !memcmp(bo.key, ai.key, 32));
		static u8 text[TALK_MAX], m[TALK_MAX + TALK_MORE], again[TALK_MAX + TALK_MORE];
		for (int k = 0; k < 6; k++) {
			u32 n = k == 5 ? TALK_MAX : k ? (u32)rand() % 900 : 0;
			chance(text, (int)n);
			u32 all = talk_seal(k % 2 ? &ao : &bo, text, n, m);
			struct talk *in = k % 2 ? &bi : &ai, before = *in;
			memcpy(again, m, all);
			CHECK(all == n + TALK_MORE && talk_length(in, m) == (int)n + 16 && talk_open(in, m + 18, n + 16) == (int)n && !memcmp(m + 18, text, n));
			CHECK(talk_length(in, again) < 0);  // The same message once more is none.
			*in = before;
			u32 at = (u32)rand() % all;
			again[at] ^= 4;
			int len = talk_length(in, again);
			CHECK(at < 18 ? len < 0 : talk_open(in, again + 18, n + 16) < 0);
			in->n = before.n + 2;
		}
	}
	for (int i = 0; i < 250; i++) {  // No damaged message gets through to the end.
		struct pair a = start(1, sa), b = start(0, sb);
		CHECK(!meet(&a, &b, i % PAIR_STEPS));
	}
	// Somebody in between talks to both. The digits differ, and so do the keys that are kept.
	for (int i = 0; i < 40; i++) {
		struct pair a = start(1, sa), x = start(0, sx), y = start(1, sx), b = start(0, sb);
		CHECK(meet(&a, &x, -1) && meet(&y, &b, -1) && strcmp(a.code, b.code) && memcmp(a.theirs + 32, pb, 32));
	}
	// Somebody who knows only the public key of A cannot prove to be A.
	struct pair x = start(1, sx), b = start(0, sb);
	memcpy(x.mine + 32, pa, 32);
	CHECK(!meet(&x, &b, -1));
	// Own words that come back, and keys that make every secret the same.
	struct pair a = start(1, sa);
	u8 m[96], z[96] = {0};
	pair_say(&a, m);
	CHECK(!pair_hear(&a, a.mine));
	b = start(0, sb);
	u8 h[104] = "promise", o[32];
	memcpy(h + 8, z, 96), sha(256, h, 104, o);
	CHECK(pair_hear(&b, o));
	pair_say(&b, m);
	CHECK(!pair_hear(&b, z));
	a = start(1, sa), pair_say(&a, m);
	CHECK(!pair_hear(&a, z));
	printf("pair: ok\n");
	return 0;
}
