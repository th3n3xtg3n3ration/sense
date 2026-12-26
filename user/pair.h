// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// How two machines at home meet, and how they talk then.
//
//   caller                          the one that waits
//   hash of (E, S, R)        ──►
//                            ◄──    E, S, R
//   E, S, R                  ──►
//                            ◄──    proof
//   proof                    ──►
//
// E is a key for this one talk, S the key that a machine keeps, and R a random number. The key of the
// talk is made of E with E and of each S with the other E, so only who has the secret of S can prove
// anything, and nobody can read an old talk later. Both screens show six digits, made of all that was
// said. Somebody in between has to choose the own keys before the other side shows its numbers, so
// there is one guess in a million. Machines that know each other compare S instead of the digits.
#pragma once
#include "crypto.h"

enum { PAIR_MAX = 96, PAIR_STEPS = 5, TALK_MAX = 16384, TALK_MORE = 34 };

struct pair {
	int caller, step;            // Five messages: the caller says those with an even number.
	u8 mine[96], theirs[96];     // E, S and R.
	u8 e[32], s[32], promise[32], proof[2][32];
	u8 key[2][32];               // What the caller sends, and what it hears.
	char code[8];                // The digits, once the numbers of the other side are there.
};

void pair_public(const u8 secret[32], u8 out[32]);
// `chance` is new for every talk. The secret is the one that the machine keeps.
void pair_begin(struct pair *p, int caller, const u8 secret[32], const u8 chance[64]);
int pair_turn(const struct pair *p);              // 1: say something, 0: hear something, -1: it is done.
int pair_length(const struct pair *p);            // Of the next message.
void pair_say(struct pair *p, u8 *out);
int pair_hear(struct pair *p, const u8 *in);      // False: it is somebody else, or somebody is in between.

// One direction of the talk. A message has its length, sealed, and then its text, sealed.
struct talk { u8 key[32]; u64 n; };
void talk_begin(const struct pair *p, struct talk *out, struct talk *in);
u32 talk_seal(struct talk *t, const u8 *d, u32 n, u8 *out);  // The size, which is n + 34.
int talk_length(struct talk *t, const u8 head[18]);          // How much follows the first 18 bytes, or -1.
int talk_open(struct talk *t, u8 *d, u32 n);                 // In place. The size of the text, or -1.
