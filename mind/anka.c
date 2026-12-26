// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "anka.h"
#include "exp.h"

typedef __SIZE_TYPE__ size;
void *malloc(size n);
void *memcpy(void *d, const void *s, size n);
int memcmp(const void *a, const void *b, size n);
size strlen(const char *s);

struct matrix { const float *scale; const signed char *w; int rows, cols; };
struct layer { const float *norm1, *norm2; struct matrix q, k, v, o, gate, up, down; };
struct header { char magic[4]; unsigned vocab, dim, layers, heads, kv, ffn, byte0; float eps; unsigned begin, zero[2], marks[6]; };
#define MAX_LAYERS 24
#ifndef SURE
#define SURE 0.35f  // How sure a suggestion must be.
#endif

struct lm {
	const struct header *h;
	const double *turn;      // The cosine and sine of one step.
	const unsigned *at;      // Where each piece begins.
	const char *pieces;
	unsigned short *table;   // From a hash to a piece.
	struct layer l[MAX_LAYERS];
	struct matrix embed;
	const float *norm;
	int n, seen[LM_CTX];
	float *k, *v, *rope, *x, *y, *a, *b, *logits;
	signed char *small;
};
#define TABLE 65536

static unsigned hash(const char *s, int n)
{
	unsigned h = 2166136261u;
	while (n--)
		h = (h ^ (unsigned char)*s++) * 16777619u;
	return (h ^ h >> 16) % TABLE;
}

// The number of a piece, which is also its rank: a smaller one is joined first.
static int find(const struct lm *m, const char *s, int n)
{
	for (unsigned h = hash(s, n); m->table[h]; h = (h + 1) % TABLE) {
		int i = m->table[h];
		if ((int)(m->at[i + 1] - m->at[i]) == n && !memcmp(m->pieces + m->at[i], s, (size)n))
			return i;
	}
	return -1;
}

struct lm *lm_open(const void *data, size bytes)
{
	const char *p = data;
	const struct header *h = data;
	size left = bytes;
	int bad = 0;
#define TAKE(n) ({ size n_ = ((size)(n) + 15) / 16 * 16; const void *r_ = p; if (n_ > left) bad = 1, n_ = 0; p += n_, left -= n_; r_; })
#define FLOATS(n) TAKE((size)(n) * 4)
#define MATRIX(r, c) ({ const float *s_ = FLOATS(r); (struct matrix){s_, TAKE((size)(r) * (size)(c)), (int)(r), (int)(c)}; })
	if (bytes < sizeof *h || memcmp(h->magic, "ANK1", 4) || h->vocab > 60000 || h->layers > MAX_LAYERS || h->dim > 4096 ||
	    h->ffn > 16384 || !h->heads || !h->kv || h->heads % h->kv || h->dim % h->heads || h->dim / h->heads % 2)
		return 0;
	struct lm *m = malloc(sizeof *m);
	if (!m)
		return 0;
	size d = h->dim, head = d / h->heads, wide = h->ffn > d ? h->ffn : d, cache = h->layers * LM_CTX * h->kv * head * 4;
	*m = (struct lm){.h = h};
	TAKE(sizeof *h);
	m->turn = TAKE(head * 8);
	m->at = TAKE((h->vocab + 1) * 4);
	m->pieces = bad ? 0 : TAKE(m->at[h->vocab]);
	m->embed = MATRIX(h->vocab, d);
	for (unsigned i = 0; i < h->layers; i++) {
		struct layer *l = &m->l[i];
		l->norm1 = FLOATS(d);
		l->q = MATRIX(d, d), l->k = MATRIX(h->kv * head, d), l->v = MATRIX(h->kv * head, d), l->o = MATRIX(d, d);
		l->norm2 = FLOATS(d);
		l->gate = MATRIX(h->ffn, d), l->up = MATRIX(h->ffn, d), l->down = MATRIX(d, h->ffn);
	}
	m->norm = FLOATS(d);
	m->table = malloc(TABLE * sizeof *m->table);
	m->k = malloc(cache), m->v = malloc(cache);
	m->rope = malloc(LM_CTX * head * 4);
	float *work = malloc((d * 2 + wide * 2 + h->vocab) * 4);
	m->small = malloc(wide);
	if (bad || left || !m->table || !m->k || !m->v || !m->rope || !work || !m->small)
		return 0;
	m->x = work, m->y = m->x + d, m->a = m->y + d, m->b = m->a + wide, m->logits = m->b + wide;
	for (int i = 0; i < TABLE; i++)
		m->table[i] = 0;
	for (unsigned i = 1; i < h->vocab; i++) {
		int n = (int)(m->at[i + 1] - m->at[i]);
		unsigned t = hash(m->pieces + m->at[i], n);
		while (n && m->table[t])
			t = (t + 1) % TABLE;
		if (n)
			m->table[t] = (unsigned short)i;
	}
	// The turn at each place is the one before it, turned by one more step.
	for (size i = 0; i < head / 2; i++) {
		double c = 1, s = 0, c1 = m->turn[i], s1 = m->turn[head / 2 + i];
		for (size t = 0; t < LM_CTX; t++) {
			m->rope[t * head + i] = (float)c, m->rope[t * head + head / 2 + i] = (float)s;
			double next = c * c1 - s * s1;
			s = s * c1 + c * s1, c = next;
		}
	}
	return m;
}

int lm_mark(const struct lm *m, int which) { return (int)m->h->marks[which]; }
int lm_begin(const struct lm *m) { return (int)m->h->begin; }
int lm_vocab(const struct lm *m) { return (int)m->h->vocab; }

int lm_piece(const struct lm *m, int token, char *out)
{
	int byte = token - (int)m->h->byte0;
	if (byte >= 0 && byte < 256)
		return *out = (char)byte, 1;
	int n = (int)(m->at[token + 1] - m->at[token]);
	n = n > 64 ? 64 : n;
	memcpy(out, m->pieces + m->at[token], (size)n);
	return n;
}

// Joins the two neighbours that make the piece with the best rank, again and
// again. Spaces are single, and there is one before the first word.
int lm_encode(const struct lm *m, const char *s, int n, int *out, int max)
{
	enum { MOST = 2048 };
	char t[MOST];
	short from[MOST + 1], rank[MOST];
	int len = 0, parts = 0, count = 0;
	while (n && s[n - 1] == ' ')
		n--;
	for (int i = 0; i < n && len < MOST - 1; i++) {
		if (!len && s[i] != ' ')
			t[len++] = ' ';
		if (s[i] != ' ' || (len && t[len - 1] != ' '))
			t[len++] = s[i];
	}
	for (int i = 0; i < len; i++)
		if ((t[i] & 0xC0) != 0x80)
			from[parts++] = (short)i;
	if (!parts)
		return 0;
	from[0] = 0, from[parts] = (short)len;
#define RANK(i) ((i) + 1 < parts ? (short)find(m, t + from[i], from[(i) + 2] - from[i]) : (short)-1)
	for (int i = 0; i < parts; i++)
		rank[i] = RANK(i);
	for (;;) {
		int best = -1;
		for (int i = 0; i < parts - 1; i++)
			if (rank[i] >= 0 && (best < 0 || rank[i] < rank[best]))
				best = i;
		if (best < 0)
			break;
		for (int i = best + 1; i < parts; i++)
			from[i] = from[i + 1], rank[i] = i + 1 < parts ? rank[i + 1] : -1;
		parts--;
		rank[best] = RANK(best);
		if (best)
			rank[best - 1] = RANK(best - 1);
	}
	for (int i = 0; i < parts; i++) {
		int id = find(m, t + from[i], from[i + 1] - from[i]);
		if (id >= 0 && count < max)
			out[count++] = id;
		for (int k = from[i]; id < 0 && k < from[i + 1] && count < max; k++)
			out[count++] = (int)m->h->byte0 + (unsigned char)t[k];
	}
	return count;
}

// The sum is over 8-bit numbers, and the compiler turns it into vector instructions. It is there twice:
// for every processor, and for those that have an instruction for just this.
int lm_dot;
#define SUM(name, how) \
	how static int name(const signed char *a, const signed char *b, int n) \
	{ \
		int sum = 0; \
		for (int i = 0; i < n; i++) \
			sum += a[i] * b[i]; \
		return sum; \
	}
SUM(sum_any, __attribute__((noinline)))
#if defined __aarch64__ && !defined __APPLE__
SUM(sum_dot, __attribute__((noinline, target("dotprod"))))
#else
#define sum_dot sum_any
#endif

// out = W * x
static void multiply(const struct lm *m, float *out, const struct matrix *w, const float *x)
{
	signed char *s = m->small;
	float top = 1e-9f;
	for (int i = 0; i < w->cols; i++) {
		float v = x[i] < 0 ? -x[i] : x[i];
		top = v > top ? v : top;
	}
	float k = 127 / top;
	for (int i = 0; i < w->cols; i++)
		s[i] = (signed char)(int)(x[i] * k + (x[i] < 0 ? -0.5f : 0.5f));
	for (int r = 0; r < w->rows; r++) {
		const signed char *row = w->w + (size)r * (size)w->cols;
		int sum = lm_dot ? sum_dot(row, s, w->cols) : sum_any(row, s, w->cols);
		out[r] = (float)sum * w->scale[r] / k;
	}
}

static void normal(const struct lm *m, float *out, const float *x, const float *w)
{
	int d = (int)m->h->dim;
	float s = 0;
	for (int i = 0; i < d; i++)
		s += x[i] * x[i];
	s = 1 / __builtin_sqrtf(s / (float)d + m->h->eps);
	for (int i = 0; i < d; i++)
		out[i] = x[i] * s * w[i];
}

static void turn(float *x, const float *rope, int half)
{
	for (int i = 0; i < half; i++) {
		float a = x[i], b = x[half + i], c = rope[i], s = rope[half + i];
		x[i] = a * c - b * s, x[half + i] = b * c + a * s;
	}
}

static void step(struct lm *m, int token, int t)
{
	const struct header *h = m->h;
	int d = (int)h->dim, heads = (int)h->heads, head = d / heads, kvd = (int)h->kv * head;
	const float *rope = m->rope + t * head;
	float w[LM_CTX], *x = m->x, *y = m->y;
	for (int i = 0; i < d; i++)
		x[i] = (float)m->embed.w[(size)token * (size)d + (size)i] * m->embed.scale[token];
	for (int n = 0; n < (int)h->layers; n++) {
		const struct layer *l = &m->l[n];
		float *ks = m->k + (size)n * LM_CTX * (size)kvd, *vs = m->v + (size)n * LM_CTX * (size)kvd;
		normal(m, y, x, l->norm1);
		multiply(m, m->a, &l->q, y);
		multiply(m, ks + t * kvd, &l->k, y);
		multiply(m, vs + t * kvd, &l->v, y);
		for (int i = 0; i < heads; i++)
			turn(m->a + i * head, rope, head / 2);
		for (int i = 0; i < (int)h->kv; i++)
			turn(ks + t * kvd + i * head, rope, head / 2);
		for (int i = 0; i < heads; i++) {
			const float *q = m->a + i * head;
			float *o = m->b + i * head, top = -1e30f, sum = 0, k = 1 / __builtin_sqrtf((float)head);
			int g = i * (int)h->kv / heads * head;
			for (int j = 0; j <= t; j++) {
				float s = 0;
				for (int e = 0; e < head; e++)
					s += q[e] * ks[j * kvd + g + e];
				w[j] = s * k, top = w[j] > top ? w[j] : top;
			}
			for (int j = 0; j <= t; j++)
				sum += w[j] = exp_(w[j] - top);
			for (int e = 0; e < head; e++)
				o[e] = 0;
			for (int j = 0; j <= t; j++) {
				float s = w[j] / sum;
				for (int e = 0; e < head; e++)
					o[e] += s * vs[j * kvd + g + e];
			}
		}
		multiply(m, y, &l->o, m->b);
		for (int i = 0; i < d; i++)
			x[i] += y[i];
		normal(m, y, x, l->norm2);
		multiply(m, m->a, &l->gate, y);
		multiply(m, m->b, &l->up, y);
		for (int i = 0; i < (int)h->ffn; i++)
			m->a[i] = m->a[i] < -60 ? 0 : m->a[i] / (1 + exp_(-m->a[i] > 60 ? 60 : -m->a[i])) * m->b[i];
		multiply(m, y, &l->down, m->a);
		for (int i = 0; i < d; i++)
			x[i] += y[i];
	}
}

const float *lm_read(struct lm *m, const int *tokens, int n)
{
	int same = 0;
	n = n > LM_CTX ? LM_CTX : n;
	while (same < n - 1 && same < m->n && m->seen[same] == tokens[same])
		same++;
	for (m->n = same; m->n < n; m->n++) {
		m->seen[m->n] = tokens[m->n];
		step(m, tokens[m->n], m->n);
	}
	normal(m, m->y, m->x, m->norm);
	multiply(m, m->logits, &m->embed, m->y);
	return m->logits;
}

// Whether a piece can come next when the text has to begin with `need`.
static int fits(const struct lm *m, int t, const char *need, int n)
{
	int k = (int)(m->at[t + 1] - m->at[t]);
	return !n || (k && !memcmp(m->pieces + m->at[t], need, (size)(k < n ? k : n)));
}

// A half word is not made of the same pieces as the whole one. So the last word
// is taken back, and the model writes it again with the letters that are there.
int lm_suggest(struct lm *m, const char *text, char *out, int max)
{
	enum { BACK = 400, WORDS = 4, MORE = 24 };
	int tokens[LM_CTX], n = 1, len = (int)strlen(text), got = 0, whole = 0, words = 0;
	float sure = 1;
	// It begins at a word, so that adding a letter does not change every token.
	if (len > BACK) {
		text += (len - BACK / 2) / (BACK / 2) * (BACK / 2), len = (int)strlen(text);
		while (len && *text != ' ' && *text != '\n')
			text++, len--;
	}
	int from = len;
	while (from && text[from - 1] != ' ' && text[from - 1] != '\n')
		from--;
	char need[80];
	int left = len - from;
	if (!len || left > 60)
		return 0;
	const char *before = text + from;  // The word before, to compare with.
	int before_n = 0;
	if (!left && from > 1)
		for (before--; before > text && before[-1] != ' ' && before[-1] != '\n'; before--)
			before_n++;
	int spaced = !from || text[from - 1] == ' ';
	need[0] = ' ';
	memcpy(need + spaced, text + from, (size)left);
	left += spaced;
	const char *rest = need;
	tokens[0] = lm_begin(m);
	n += lm_encode(m, text, from, tokens + 1, LM_CTX - MORE - 1);
	for (int i = 0; i < MORE; i++) {
		const float *l = lm_read(m, tokens, n);
		int best = -1, v = lm_vocab(m);
		float top = -1e30f, sum = 0;
		for (int t = 0; t < v; t++)
			if (l[t] > top && fits(m, t, rest, left))
				top = l[t], best = t;
		if (best < 0)
			break;
		for (int t = 0; t < v; t++)
			if (fits(m, t, rest, left))
				sum += exp_(l[t] - top);
		sure /= sum;
		char p[64];
		int k = lm_piece(m, best, p), had = k < left ? k : left;
		rest += had, left -= had;
		if (k > 0 && p[0] == ' ' && !had) {
			// The word before this one is complete. Saying it twice helps nobody.
			const char *w = out + whole + (out[whole] == ' ');
			int bytes = (int)(out + got - w);
			if (got && bytes == before_n && !memcmp(w, before, (size)bytes))
				break;
			before = w, before_n = bytes, whole = got;
			if (got && ++words == WORDS)
				break;
		}
		if (sure < SURE || k <= 0 || (k > had && p[had] == '\n') || got + k >= max || (p[0] & 0x80 && k == 1))
			break;
		memcpy(out + got, p + had, (size)(k - had));
		got += k - had;
		tokens[n++] = best;
	}
	return out[whole] = 0, whole;
}

void lm_ask(struct lm *m, struct lm_chat *c, const char *q, unsigned long long seed)
{
	int *t = c->tokens, n = 0;
	t[n++] = lm_mark(m, LM_ANKA), t[n++] = lm_mark(m, LM_USER);
	n += lm_encode(m, q, (int)strlen(q), t + n, LM_CTX / 2);
	t[n++] = lm_mark(m, LM_USER_END), t[n++] = lm_mark(m, LM_ASSISTANT);
	c->n = c->from = n, c->seed = seed;
}

int lm_answer(struct lm *m, struct lm_chat *c, char *out)
{
	enum { KEEP = 40 };
	const float WARM = 0.6f, AGAIN = 1.15f;
	int best[KEEP], n = 0, v = lm_vocab(m);
	float score[KEEP], sum = 0;
	if (c->n >= LM_CTX)
		return -1;
	float *l = (float *)lm_read(m, c->tokens, c->n);
	for (int i = c->from; i < c->n; i++) {  // Saying the same thing again is made less likely.
		int t = c->tokens[i], first = 1;
		for (int j = c->from; j < i; j++)
			first &= c->tokens[j] != t;
		if (first)
			l[t] = l[t] > 0 ? l[t] / AGAIN : l[t] * AGAIN;
	}
	for (int t = 0; t < v; t++) {
		if (n == KEEP && l[t] <= score[n - 1])
			continue;
		int i = n < KEEP ? n++ : n - 1;
		for (; i && score[i - 1] < l[t]; i--)
			score[i] = score[i - 1], best[i] = best[i - 1];
		score[i] = l[t], best[i] = t;
	}
	float top = score[0];
	for (int i = 0; i < n; i++)
		sum += score[i] = exp_((score[i] - top) / WARM);
	float part = 0;  // Only the likely ones that make up nine tenths together.
	int keep = 0;
	while (keep < n && part < sum * 0.9f)
		part += score[keep++];
	c->seed = c->seed * 6364136223846793005ull + 1442695040888963407ull;
	float r = (float)(c->seed >> 40) / 16777216.0f * part;
	int i = 0;
	while (i < keep - 1 && (r -= score[i]) > 0)
		i++;
	int t = best[i], k = lm_piece(m, t, out);
	c->tokens[c->n++] = t;
	return k > 0 ? k : -1;
}
