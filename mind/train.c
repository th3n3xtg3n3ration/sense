// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Teaches the network on the host. The sentences are made from the patterns in
// train.txt, with spelling mistakes added. eval.txt is only used to measure.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define TRAINING
#include "mind.c"

#define EXAMPLES 100000
#define EPOCHS 8
#define MAXL 400
#define KINDS "NFJnfj"  // Notes, files and other words, in Turkish and in English.

static unsigned long long rng = 20261224;
static unsigned rnd(unsigned n) { rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17; return (unsigned)(rng >> 20) % n; }

static char pat[MAXL][700], words[6][9000];
static int pat_y[MAXL], npat, by[IN_COUNT][MAXL], nby[IN_COUNT];

static int intent_of(const char *s, int n)
{
	for (int i = 0; i < IN_COUNT; i++)
		if ((int)strlen(INTENT_NAMES[i]) == n && !strncmp(INTENT_NAMES[i], s, (size_t)n))
			return i;
	fprintf(stderr, "unknown intent: %.*s\n", n, s);
	exit(1);
}

static void pick(const char *list, const char *end, char *out)
{
	int n = 1, k;
	for (const char *c = list; c < end; c++)
		n += *c == '|';
	for (k = (int)rnd((unsigned)n); k; list++)
		k -= *list == '|';
	while (list < end && *list != '|')
		strncat(out, list++, 1);
}

static void make(const char *p, char *out)
{
	*out = 0;
	static const char *pre[] = {"lütfen ", "hey sense ", "sense ", "ya ", "hadi ", "bana ", "şimdi ", "acaba ", "bir ", "please ", "hey sense ", "can you ", "could you "};
	static const char *post[] = {" lütfen", " artık", " hemen", " bana", " şimdi", " acaba", " ya", " bi zahmet", " please", " now", " for me"};
	if (rnd(5) == 0)
		strcat(out, pre[rnd(13)]);
	for (; *p; p++) {
		if (*p == '(') {
			const char *e = strchr(p, ')');
			pick(p + 1, e, out);
			p = e;
		} else if (*p == '{') {
			int k = (int)(strchr(KINDS, p[1]) - KINDS);
			for (int r = k % 3 == 2 ? 1 + (int)rnd(6) : 1; r; r--) {
				pick(words[k], words[k] + strlen(words[k]), out);
				if (r > 1)
					strcat(out, " ");
			}
			p = strchr(p, '}');
		} else {
			strncat(out, p, 1);
		}
	}
	if (rnd(6) == 0)
		strcat(out, post[rnd(11)]);
	size_t n = strlen(out);
	for (int t = 0; t < 2; t++)
		if (n > 6 && rnd(8) == 0) {
			size_t i = 1 + rnd((unsigned)n - 3);
			if ((out[i] | out[i + 1]) & 0x80)
				continue;
			if (rnd(2))
				memmove(out + i, out + i + 1, n - i), n--;
			else {
				char c = out[i];
				out[i] = out[i + 1], out[i + 1] = c;
			}
		}
}

static float in[FEATURES][HIDDEN], out_[HIDDEN][IN_COUNT], bh[HIDDEN], bo[IN_COUNT];

static int forward(const unsigned short *f, int n, float *h, float *p)
{
	float k = 1 / sqrtf((float)(n ? n : 1)), sum = 0, top = -1e9f;
	int best = 0;
	for (int j = 0; j < HIDDEN; j++) {
		float a = 0;
		for (int i = 0; i < n; i++)
			a += in[f[i]][j];
		h[j] = fmaxf(a * k + bh[j], 0);
	}
	for (int o = 0; o < IN_COUNT; o++) {
		p[o] = bo[o];
		for (int j = 0; j < HIDDEN; j++)
			p[o] += h[j] * out_[j][o];
		if (p[o] > top)
			top = p[o], best = o;
	}
	for (int o = 0; o < IN_COUNT; o++)
		sum += p[o] = expf(p[o] - top);
	for (int o = 0; o < IN_COUNT; o++)
		p[o] /= sum;
	return best;
}

static float quantize(float *w, int n)
{
	float m = 0;
	for (int i = 0; i < n; i++)
		m = fmaxf(m, fabsf(w[i]));
	return m / 127;
}

int main(void)
{
	char s[2000];
	FILE *f = fopen("mind/train.txt", "r");
	while (fgets(s, sizeof s, f)) {
		s[strcspn(s, "\n")] = 0;
		char *c = strchr(s, ':');
		if (*s == '#' || !c)
			continue;
		int y = intent_of(s, (int)(c - s));
		by[y][nby[y]++] = npat;
		pat_y[npat] = y;
		strcpy(pat[npat++], c + 2);
	}
	fclose(f);
	static char l[9000];
	f = fopen("mind/words.txt", "r");
	while (fgets(l, sizeof l, f)) {
		l[strcspn(l, "\n")] = 0;
		if (*l != '#' && strchr(l, ':'))
			strcpy(words[strchr(KINDS, *l) - KINDS], strchr(l, ':') + 2);
	}
	fclose(f);

	for (int i = 0; i < FEATURES; i++)
		for (int j = 0; j < HIDDEN; j++)
			in[i][j] = ((float)rnd(2001) / 1000 - 1) * 0.1f;
	for (int j = 0; j < HIDDEN; j++)
		for (int o = 0; o < IN_COUNT; o++)
			out_[j][o] = ((float)rnd(2001) / 1000 - 1) * 0.3f;

	for (int e = 0; e < EPOCHS; e++) {
		float loss = 0, rate = 0.08f * (1 - (float)e / EPOCHS);
		for (int k = 0; k < EXAMPLES; k++) {
			// One in five shows something that Sense cannot do.
			int y = rnd(5) ? 1 + (int)rnd(IN_COUNT - 1) : 0;
			unsigned short ft[MAX_FEATS];
			float h[HIDDEN], p[IN_COUNT], gh[HIDDEN] = {0};
			make(pat[by[y][rnd((unsigned)nby[y])]], s);
			int n = mind_features(s, ft);
			forward(ft, n, h, p);
			loss -= logf(p[y] + 1e-9f);
			float d = 1 / sqrtf((float)(n ? n : 1));
			for (int o = 0; o < IN_COUNT; o++) {
				float g = p[o] - (o == y);
				for (int j = 0; j < HIDDEN; j++) {
					gh[j] += h[j] > 0 ? g * out_[j][o] : 0;
					out_[j][o] -= rate * (g * h[j] + 1e-5f * out_[j][o]);
				}
				bo[o] -= rate * g;
			}
			for (int j = 0; j < HIDDEN; j++) {
				bh[j] -= rate * gh[j];
				for (int i = 0; i < n; i++)
					in[ft[i]][j] -= rate * gh[j] * d;
			}
		}
		printf("epoch %d: loss %.4f\n", e + 1, (double)(loss / EXAMPLES));
	}

	float si = quantize(&in[0][0], FEATURES * HIDDEN), so = quantize(&out_[0][0], HIDDEN * IN_COUNT);
	f = fopen("assets/mind.bin", "wb");
	fwrite(&si, 4, 1, f), fwrite(&so, 4, 1, f), fwrite(bh, 4, HIDDEN, f), fwrite(bo, 4, IN_COUNT, f);
	for (int i = 0; i < FEATURES * HIDDEN; i++)
		fputc((signed char)lrintf((&in[0][0])[i] / si), f);
	for (int i = 0; i < HIDDEN * IN_COUNT; i++)
		fputc((signed char)lrintf((&out_[0][0])[i] / so), f);
	fclose(f);
}
