// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Runs a Gemma 3 language model from its GGUF file, as it is, without copying
// the weights. What it writes is a guess. It never does anything by itself.
#pragma once

struct gemma;
typedef void gm_job(void *arg, int from, int to);
// Does job(arg, from, to) for all of 0..n, in pieces of `piece`, perhaps on several
// cores, and returns when everything is done. The program that uses this gives it.
void gm_parallel(gm_job *job, void *arg, int n, int piece);

#define GM_BATCH 64
#define GM_GUESS 10
struct gemma *gm_open(const void *file, unsigned long size, int context);  // NULL if it is not such a file.
const char *gm_name(const struct gemma *m);
int gm_context(const struct gemma *m);
int gm_token(const struct gemma *m, const char *mark);  // The number of a control mark, such as "<end_of_turn>".
int gm_encode(const struct gemma *m, const char *s, int n, int *out, int max);  // Marks in the text are only text.
int gm_piece(const struct gemma *m, int token, char *out);  // Its bytes, at most 64. None for a control mark.

// What it has read so far. gm_read goes on from there, and gm_back forgets what
// came after a place, so a beginning that stays the same is read only once.
int gm_length(const struct gemma *m);
void gm_back(struct gemma *m, int length);
const int *gm_history(const struct gemma *m);  // The tokens of what it has read.
int gm_read(struct gemma *m, const int *tokens, int n);  // At most GM_BATCH. False when the context is full.
const float *gm_scores(struct gemma *m);                 // For what may come after the last token.
int gm_vocab(const struct gemma *m);
int gm_choose(struct gemma *m, float heat, unsigned long long *seed);  // Heat 0 takes the best.
// Reads `token` and chooses what comes next. Where the text before went on after
// the same words, it guesses that this one does too, and reads the guesses along:
// one long read is much cheaper than several short ones. The guesses do not change what
// is chosen, only how soon. Returns how many it chose, up to GM_GUESS + 1, or 0 when
// the context is full. All but the last one have been read.
int gm_next(struct gemma *m, int token, float heat, unsigned long long *seed, int *out);
