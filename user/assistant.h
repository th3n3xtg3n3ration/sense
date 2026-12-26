// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Talks to the large language model, which runs as the program "model" with no
// rights at all, once for the whole system. A question goes down a pipe, and the
// answer comes back in pieces. Who asks while it is busy waits for its turn.
#pragma once
#include "sense.h"

struct zeka {
	int pid, to, from, busy, percent;
	const char *trouble;
	char *out;       // A question that is not all sent yet.
	u64 size, sent;
};
int zeka_there(void);              // Is there a model, here or on another machine at home?
// The turns are the person's and the model's, one after the other, and end with
// NULL. The first one starts with what the model has to know.
int zeka_ask(struct zeka *z, const char *const *turns, int most, int heat);  // Heat in 1/100.
// Waits at most so long. Returns the number of bytes in `out`, which takes 65.
// When z->busy is 0 the answer is over, and z->trouble may tell why.
int zeka_read(struct zeka *z, char *out, int wait_ms);
void zeka_stop(struct zeka *z);

enum { ZEKA_CONTEXT = 3064 };
