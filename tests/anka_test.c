// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Checks the engine of the language model: the tokens and the scores that
// PyTorch and sentencepiece gave for the same text, and broken files.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../mind/anka.h"

static const int WANT[] = {492, 2464, 379, 362, 298, 1469, 1242, 530, 571, 1346, 620, 2464, 1502, 2439, 40, 2473, 661, 293, 307, 846, 2422, 270, 189, 182, 158};
#define HALF "örneğin yapay ze"
#define N (int)(sizeof WANT / sizeof *WANT)

static double loss(struct lm *m, const int *t, int n)
{
	double sum = 0;
	for (int i = 1; i < n; i++) {
		const float *l = lm_read(m, t, i);
		double z = 0;
		for (int j = 0; j < lm_vocab(m); j++)
			z += exp((double)l[j]);
		sum += log(z) - (double)l[t[i]];
	}
	return sum / (n - 1);
}

int main(void)
{
	const char *s = "Türkiye'nin  en kalabalık şehri İstanbul'dur.\nGüzel bir gün 😀";
	FILE *f = fopen("assets/anka.bin", "rb");
	fseek(f, 0, SEEK_END);
	unsigned long n = (unsigned long)ftell(f);
	rewind(f);
	char *d = malloc(n), out[260], again[260];
	assert(d && fread(d, 1, n, f) == n);
	fclose(f);
	struct lm *m = lm_open(d, n);
	assert(m);
	int t[LM_CTX], k = lm_encode(m, s, (int)strlen(s), t, LM_CTX);
	assert(k == N && !memcmp(t, WANT, sizeof WANT));
	assert(lm_encode(m, "", 0, t, 9) == 0 && lm_encode(m, "   ", 3, t, 9) == 0 && lm_encode(m, s, (int)strlen(s), t, 5) == 5);
	double l = loss(m, WANT, N);
	assert(fabs(l - 5.0328) < 0.05);
	// What was read before changes nothing.
	float *a = malloc((size_t)lm_vocab(m) * 4);
	assert(a);
	memcpy(a, lm_read(m, WANT, 12), (size_t)lm_vocab(m) * 4);
	lm_read(m, WANT + 5, 9);
	assert(!memcmp(a, lm_read(m, WANT, 12), (size_t)lm_vocab(m) * 4));
	// The same text gets the same suggestion, and a very long one is cut.
	int g = lm_suggest(m, HALF, out, sizeof out);
	assert(g > 0 && lm_suggest(m, HALF, again, sizeof again) == g && !strcmp(out, again) && !strcmp(out, "ka"));
	assert(!lm_suggest(m, "", out, sizeof out));
	char *big = calloc(1, 9001);
	for (int i = 0; i < 9000; i++)
		big[i] = i % 7 ? 'a' + i % 26 : ' ';
	lm_suggest(m, big, out, sizeof out);
	memset(big, 'x', 9000);
	lm_suggest(m, big, out, sizeof out);
	struct lm_chat *c = malloc(sizeof *c);
	lm_ask(m, c, big, 1);
	while (c->n < c->from + 20 && lm_answer(m, c, out) >= 0)
		;
	// A file that is cut short or changed at its start is refused.
	char *bad = malloc(n);
	assert(!lm_open(d, 10) && !lm_open(d, n / 2) && !lm_open(d, n - 16));
	memcpy(bad, d, n);
	bad[0] = 'X';
	assert(!lm_open(bad, n));
	printf("anka: ok, the loss is %.3f\n", l);
	free(bad), free(c), free(big), free(a), free(d);
	return 0;
}
