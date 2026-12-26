// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Runs the Anka language model. It writes text that goes on from a given text;
// what it writes is a guess, never a command.
#pragma once

#define LM_CTX 512  // The most tokens that it looks back on.
enum { LM_ANKA, LM_USER, LM_USER_END, LM_ASSISTANT, LM_ASSISTANT_END, LM_END };

struct lm;
struct lm *lm_open(const void *data, unsigned long size);  // Zero when the data is not whole.
extern int lm_dot;  // Set when the processor has sums of products of 8-bit numbers.
int lm_encode(const struct lm *m, const char *s, int n, int *out, int max);
int lm_piece(const struct lm *m, int token, char *out);    // The bytes of a token, at most 64.
int lm_mark(const struct lm *m, int which);                // The token of an LM_ mark.
int lm_begin(const struct lm *m);

// Reads tokens. What it has already read at the start is not worked out again.
// Gives the score of every token that may come next.
const float *lm_read(struct lm *m, const int *tokens, int n);
int lm_vocab(const struct lm *m);

// Suggests how `text` goes on: at most a few words, and nothing when the model is
// not sure enough. Returns the length.
int lm_suggest(struct lm *m, const char *text, char *out, int max);

// An answer, one token at a time.
struct lm_chat { int tokens[LM_CTX], n, from; unsigned long long seed; };
void lm_ask(struct lm *m, struct lm_chat *c, const char *question, unsigned long long seed);
int lm_answer(struct lm *m, struct lm_chat *c, char *out);  // The bytes of the next piece, or -1 at the end.
