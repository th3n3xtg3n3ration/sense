// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "gemma.h"
#include "exp.h"
#include <arm_neon.h>

#define NULL ((void *)0)
typedef __SIZE_TYPE__ size;
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
void *malloc(size n);
void *memcpy(void *d, const void *s, size n);
void *memset(void *d, int c, size n);
int memcmp(const void *a, const void *b, size n);
size strlen(const char *s);

// The two ways in which weights are packed: 256 numbers of 4 or 6 bits, with a
// scale (and a lowest number) for each 32 or 16 of them.
struct q4 { __fp16 d, dmin; u8 scales[12], q[128]; };
struct q6 { u8 lo[128], hi[64]; signed char scales[16]; __fp16 d; };
struct q8 { float d; signed char q[256]; short sums[16]; };  // What they are multiplied with.
_Static_assert(sizeof(struct q4) == 144 && sizeof(struct q6) == 210, "the layout of the file");

struct matrix { const u8 *w; int kind, rows, cols; };
enum { Q4 = 12, Q6 = 14 };
struct layer {
	const float *norm1, *norm1b, *norm2, *norm2b, *normq, *normk;
	struct matrix q, k, v, o, gate, up, down;
};
#define LAYERS 64
#define TABLE (1u << 20)
struct gemma {
	int dim, layers, heads, kv, head, ffn, vocab, context, window, n;
	int rows;               // How many tokens the last reading had.
	int *was;               // The tokens that it has read.
	float eps, base, stretch;
	char name[64];
	const u8 *file;
	size *at;               // Where the text of each token is in the file.
	u32 *table;
	const u8 *types;
	int byte0;
	struct layer l[LAYERS];
	struct matrix embed;
	const float *norm;
	__fp16 *k[LAYERS], *v[LAYERS];  // [layer][head][place][number]
	float *rope[2];         // For near layers and far ones: [place][cosines, sines]
	float *x, *y, *a, *b, *c, *scores;
	struct q8 *small;
};

// Reading the file.

struct in { const u8 *p; size left; int bad; };
static const void *take(struct in *f, size n)
{
	static const u8 none[16];
	if (n > f->left) {
		f->bad = 1;
		return none;
	}
	f->p += n, f->left -= n;
	return f->p - n;
}
static u32 t32(struct in *f) { u32 v; return memcpy(&v, take(f, 4), 4), v; }
static size t64(struct in *f) { size v; return memcpy(&v, take(f, 8), 8), v; }
struct str { const char *s; size n; };
static struct str tstr(struct in *f) { size n = t64(f); struct str r = {take(f, n), n}; return f->bad ? (struct str){"", 0} : r; }
static int is(struct str a, const char *b) { return a.n == strlen(b) && !memcmp(a.s, b, a.n); }
static size width(u32 type)
{
	static const u8 w[] = {1, 1, 2, 2, 4, 4, 4, 1, 0, 0, 8, 8, 8};
	return type < sizeof w ? w[type] : 0;
}
static void skip(struct in *f, u32 type)
{
	if (type == 8) {
		tstr(f);
	} else if (type == 9) {
		u32 of = t32(f);
		size n = t64(f);
		if (of == 8)
			for (; n && !f->bad; n--)
				tstr(f);
		else if (n > f->left || !width(of))
			f->bad = 1;
		else
			take(f, n * width(of));
	} else if (width(type)) {
		take(f, width(type));
	} else {
		f->bad = 1;
	}
}

static u32 hash(const char *s, int n)
{
	u32 h = 2166136261u;
	while (n--)
		h = (h ^ (u8)*s++) * 16777619u;
	return (h ^ h >> 15) & (TABLE - 1);
}

static struct str text_of(const struct gemma *m, int t)
{
	size n;
	memcpy(&n, m->file + m->at[t], 8);
	return (struct str){(const char *)m->file + m->at[t] + 8, n};
}

// The number of a token is also its rank: a smaller one is joined first.
static int find(const struct gemma *m, const char *s, int n)
{
	for (u32 h = hash(s, n); m->table[h]; h = (h + 1) & (TABLE - 1)) {
		struct str t = text_of(m, (int)m->table[h]);
		if (t.n == (size)n && !memcmp(t.s, s, t.n))
			return (int)m->table[h];
	}
	return -1;
}

static float *floats(size n) { return malloc(n * 4 + 64); }

static int tensor(struct gemma *m, struct str name, const u32 kind, const size *dim, const u8 *data, size left)
{
	struct layer *l = NULL;
	const char *s = name.s;
	size n = name.n, count = dim[0] * dim[1];
	if (n > 4 && !memcmp(s, "blk.", 4)) {
		int i = 0;
		for (s += 4, n -= 4; n && *s >= '0' && *s <= '9' && i < LAYERS; s++, n--)
			i = i * 10 + *s - '0';
		if (i >= m->layers || !n)
			return 0;
		l = &m->l[i], s++, n--;
	}
	struct str part = {s, n};
	const struct { const char *name; const float **f; struct matrix *w; int cols, rows; } T[] = {
		{"output_norm.weight", l ? NULL : &m->norm, NULL, m->dim, 1},
		{"token_embd.weight", NULL, l ? NULL : &m->embed, m->dim, m->vocab},
		{"attn_norm.weight", l ? &l->norm1 : NULL, NULL, m->dim, 1},
		{"post_attention_norm.weight", l ? &l->norm1b : NULL, NULL, m->dim, 1},
		{"ffn_norm.weight", l ? &l->norm2 : NULL, NULL, m->dim, 1},
		{"post_ffw_norm.weight", l ? &l->norm2b : NULL, NULL, m->dim, 1},
		{"attn_q_norm.weight", l ? &l->normq : NULL, NULL, m->head, 1},
		{"attn_k_norm.weight", l ? &l->normk : NULL, NULL, m->head, 1},
		{"attn_q.weight", NULL, l ? &l->q : NULL, m->dim, m->heads * m->head},
		{"attn_k.weight", NULL, l ? &l->k : NULL, m->dim, m->kv * m->head},
		{"attn_v.weight", NULL, l ? &l->v : NULL, m->dim, m->kv * m->head},
		{"attn_output.weight", NULL, l ? &l->o : NULL, m->heads * m->head, m->dim},
		{"ffn_gate.weight", NULL, l ? &l->gate : NULL, m->dim, m->ffn},
		{"ffn_up.weight", NULL, l ? &l->up : NULL, m->dim, m->ffn},
		{"ffn_down.weight", NULL, l ? &l->down : NULL, m->ffn, m->dim},
	};
	for (size i = 0; i < sizeof T / sizeof *T; i++) {
		if (!is(part, T[i].name))
			continue;
		if (dim[0] != (size)T[i].cols || dim[1] != (size)T[i].rows || (size)data % 4)
			return 0;
		if (T[i].f && kind == 0 && count * 4 <= left)
			*T[i].f = (const float *)data;
		else if (T[i].w && (kind == Q4 || kind == Q6) && count / 256 * (kind == Q4 ? 144 : 210) <= left)
			*T[i].w = (struct matrix){data, (int)kind, T[i].rows, T[i].cols};
		else
			return 0;
		return 1;
	}
	return 1;  // Something that this program does not need.
}

struct gemma *gm_open(const void *file, size bytes, int context)
{
	struct in f = {file, bytes, 0};
	if (bytes < 64 || memcmp(take(&f, 4), "GGUF", 4) || t32(&f) != 3)
		return NULL;
	size tensors = t64(&f), keys = t64(&f), align = 32;
	struct gemma *m = malloc(sizeof *m);
	if (!m || tensors > 4096 || keys > 4096)
		return NULL;
	memset(m, 0, sizeof *m);
	m->file = file, m->window = 1 << 30, m->eps = 1e-6f, m->base = 1e6f, m->stretch = 1, m->context = context;
	int right = 0;
	size ntypes = 0;
	for (; keys && !f.bad; keys--) {
		struct str k = tstr(&f);
		u32 type = t32(&f), v = 0;
		struct in was = f;
		if (type == 4 || type == 5 || type == 6)
			memcpy(&v, take(&was, 4), 4);
		float real;
		memcpy(&real, &v, 4);
		static const char *const ints[] = {"gemma3.embedding_length", "gemma3.block_count", "gemma3.attention.head_count", "gemma3.attention.head_count_kv",
			"gemma3.attention.key_length", "gemma3.feed_forward_length", "gemma3.attention.sliding_window"};
		int *to[] = {&m->dim, &m->layers, &m->heads, &m->kv, &m->head, &m->ffn, &m->window};
		for (int i = 0; i < 7; i++)
			if (is(k, ints[i]))
				*to[i] = (int)v;
		if (is(k, "gemma3.rope.freq_base"))
			m->base = real;
		if (is(k, "gemma3.rope.scaling.factor"))
			m->stretch = real;
		if (is(k, "gemma3.attention.layer_norm_rms_epsilon"))
			m->eps = real;
		if (is(k, "general.alignment"))
			align = v;
		if (type == 8 && (is(k, "general.architecture") || is(k, "general.name"))) {
			struct str s = tstr(&was);
			if (k.n == 12 && s.n < sizeof m->name)
				memcpy(m->name, s.s, s.n);
			else if (k.n > 12)
				right = is(s, "gemma3");
		}
		if (type == 9 && is(k, "tokenizer.ggml.tokens")) {
			u32 of = t32(&was);
			size n = t64(&was);
			if (of != 8 || n > TABLE / 2 || n < 300 || !(m->at = malloc(n * sizeof(size))) || !(m->table = malloc(TABLE * 4)))
				return NULL;
			memset(m->table, 0, TABLE * 4);
			m->vocab = (int)n;
			for (size i = 0; i < n && !was.bad; i++) {
				m->at[i] = (size)(was.p - m->file);
				struct str s = tstr(&was);
				if (s.n == 6 && !memcmp(s.s, "<0x00>", 6))
					m->byte0 = (int)i;
				u32 h = hash(s.s, (int)s.n);
				while (i && s.n && m->table[h])
					h = (h + 1) & (TABLE - 1);
				if (i && s.n)
					m->table[h] = (u32)i;
			}
			f = was;
			continue;
		}
		if (type == 9 && is(k, "tokenizer.ggml.token_type")) {
			was = f;
			u32 of = t32(&was);
			size n = t64(&was);
			if (of == 5 || of == 4)
				ntypes = n, m->types = take(&was, n * 4);
			f = was.bad ? was : f;
		}
		skip(&f, type);
	}
	int sound = right && !f.bad && m->types && ntypes == (size)m->vocab && m->byte0 && m->dim > 0 && m->dim <= 8192 && m->dim % 256 == 0 && m->layers > 0 && m->layers <= LAYERS &&
		    m->heads > 0 && m->heads <= 64 && m->kv > 0 && m->heads % m->kv == 0 && m->head > 0 && m->head <= 512 && m->head % 16 == 0 &&
		    m->ffn > 0 && m->ffn <= 65536 && m->ffn % 256 == 0 && m->heads * m->head % 256 == 0;
	if (!sound)
		return NULL;
	struct in list = f;
	for (int pass = 0; pass < 2; pass++) {
		size start = 0;
		if (pass) {  // The data begins after the list.
			size at = (size)(f.p - m->file);
			if (align < 32 || align > 65536 || align % 32)
				return NULL;
			start = (at + align - 1) / align * align;
			f = list;
		}
		for (size i = 0; i < tensors; i++) {
			struct str name = tstr(&f);
			u32 dims = t32(&f);
			size dim[2] = {1, 1};
			if (dims > 2)
				return NULL;
			for (u32 d = 0; d < dims; d++)
				if ((dim[d] = t64(&f)) > 1u << 24)
					return NULL;
			u32 kind = t32(&f);
			size at = t64(&f);
			if (f.bad || at > bytes || start > bytes - at)
				return NULL;
			if (pass && !tensor(m, name, kind, dim, m->file + start + at, bytes - start - at))
				return NULL;
		}
	}
	if (!m->norm || !m->embed.w)
		return NULL;
	for (int i = 0; i < m->layers; i++) {
		struct layer *l = &m->l[i];
		if (!l->norm1 || !l->norm1b || !l->norm2 || !l->norm2b || !l->normq || !l->normk || !l->q.w || !l->k.w || !l->v.w || !l->o.w ||
		    !l->gate.w || !l->up.w || !l->down.w)
			return NULL;
	}
	size B = GM_BATCH, wide = (size)(m->ffn > m->heads * m->head ? m->ffn : m->heads * m->head), d = (size)m->dim, h = (size)m->head;
	for (int i = 0; i < m->layers; i++) {
		size cache = (size)m->kv * (size)context * h * 2;
		if (!(m->k[i] = malloc(cache)) || !(m->v[i] = malloc(cache)))
			return NULL;
	}
	m->x = floats(B * d), m->y = floats(B * d), m->a = floats(B * wide), m->b = floats(B * wide), m->c = floats(B * wide), m->scores = floats((size)m->vocab * (GM_GUESS + 1)), m->was = malloc((size)context * 4);
	m->small = malloc(B * wide / 256 * sizeof *m->small + 64);
	m->rope[0] = floats((size)context * h), m->rope[1] = floats((size)context * h);
	if (!m->x || !m->y || !m->a || !m->b || !m->c || !m->scores || !m->was || !m->small || !m->rope[0] || !m->rope[1])
		return NULL;
	// Each number turns a bit slower than the one before. The first one turns by one
	// radian for each place, or less when the model is stretched for long texts.
	for (int far = 0; far < 2; far++) {
		double base = far ? (double)m->base : 10000, r = base;
		// base^(-2/head): the head is a power of two, so roots are enough.
		for (size k = h / 2; k > 1; k /= 2)
			r = __builtin_sqrt(r);
		double angle = far ? 1 / (double)m->stretch : 1;
		for (size i = 0; i < h / 2; i++, angle /= r) {
			double term = 1, c1 = 1, s1 = 0, c = 1, s = 0;
			for (int k = 1; k < 24; k++) {
				term *= angle / k;
				if (k % 2)
					s1 += k % 4 == 1 ? term : -term;
				else
					c1 += k % 4 == 2 ? -term : term;
			}
			for (size t = 0; t < (size)context; t++) {
				m->rope[far][t * h + i] = (float)c, m->rope[far][t * h + h / 2 + i] = (float)s;
				double next = c * c1 - s * s1;
				s = s * c1 + c * s1, c = next;
			}
		}
	}
	return m;
}

const char *gm_name(const struct gemma *m) { return m->name; }
int gm_context(const struct gemma *m) { return m->context; }
int gm_length(const struct gemma *m) { return m->n; }
int gm_vocab(const struct gemma *m) { return m->vocab; }
void gm_back(struct gemma *m, int n) { m->n = n < m->n ? n : m->n; }
int gm_token(const struct gemma *m, const char *mark) { return find(m, mark, (int)strlen(mark)); }

static u32 type_of(const struct gemma *m, int t) { u32 v; return memcpy(&v, m->types + (size)t * 4, 4), v; }

int gm_piece(const struct gemma *m, int t, char *out)
{
	if (t < 0 || t >= m->vocab)
		return 0;
	if (t >= m->byte0 && t < m->byte0 + 256)
		return *out = (char)(t - m->byte0), 1;
	if (type_of(m, t) != 1)
		return 0;
	struct str s = text_of(m, t);
	int n = 0;
	for (size i = 0; i < s.n && n < 64;) {
		if (s.n - i >= 3 && !memcmp(s.s + i, "\xE2\x96\x81", 3))  // Stands for a space.
			out[n++] = ' ', i += 3;
		else
			out[n++] = s.s[i++];
	}
	return n;
}

// Joins the two neighbours that make the token with the best rank, again and
// again. It works on a piece of the text at a time, and cuts before a space.
int gm_encode(const struct gemma *m, const char *s, int n, int *out, int max)
{
	enum { MOST = 480 };
	int count = 0;
	while (n > 0) {
		char t[MOST * 3];
		short from[MOST + 1];
		int rank[MOST], len = 0, parts = 0, cut = n < MOST ? n : MOST;
		if (cut < n) {
			int c = cut;
			while (c > 1 && !(s[c] == ' ' && s[c - 1] != ' '))
				c--;
			if (c > 1)
				cut = c;
			else
				while (cut > 1 && (s[cut] & 0xC0) == 0x80)
					cut--;
		}
		for (int i = 0; i < cut; i++) {
			if ((s[i] & 0xC0) != 0x80)
				from[parts++] = (short)len;
			if (s[i] == ' ')
				memcpy(t + len, "\xE2\x96\x81", 3), len += 3;
			else
				t[len++] = s[i];
		}
		s += cut, n -= cut;
		if (!parts)
			continue;
		from[0] = 0, from[parts] = (short)len;
#define RANK(i) ({ int r_ = (i) + 1 < parts ? find(m, t + from[i], from[(i) + 2] - from[i]) : -1; r_ >= 0 && type_of(m, r_) == 1 ? r_ : -1; })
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
			if (id >= 0 && type_of(m, id) != 1)
				id = -1;
			if (id >= 0 && count < max)
				out[count++] = id;
			for (int k = from[i]; id < 0 && k < from[i + 1] && count < max; k++)
				out[count++] = m->byte0 + (u8)t[k];
		}
	}
	return count;
}

// Multiplying. The numbers from the layer before become 8-bit ones first.

static void shrink(struct q8 *out, const float *x, int n)
{
	for (; n > 0; n -= 256, x += 256, out++) {
		float32x4_t top = vdupq_n_f32(0);
		for (int i = 0; i < 256; i += 4)
			top = vmaxq_f32(top, vabsq_f32(vld1q_f32(x + i)));
		float t = vmaxvq_f32(top), k = t > 0 ? 127 / t : 0;
		out->d = t / 127;
		for (int i = 0; i < 256; i += 16) {
			int32x4_t a = vcvtnq_s32_f32(vmulq_n_f32(vld1q_f32(x + i), k)), b = vcvtnq_s32_f32(vmulq_n_f32(vld1q_f32(x + i + 4), k));
			int32x4_t c = vcvtnq_s32_f32(vmulq_n_f32(vld1q_f32(x + i + 8), k)), d = vcvtnq_s32_f32(vmulq_n_f32(vld1q_f32(x + i + 12), k));
			int8x16_t q = vcombine_s8(vmovn_s16(vcombine_s16(vmovn_s32(a), vmovn_s32(b))), vmovn_s16(vcombine_s16(vmovn_s32(c), vmovn_s32(d))));
			vst1q_s8(out->q + i, q);
			out->sums[i / 16] = vaddlvq_s8(q);
		}
	}
}

// One row with up to GM_BATCH inputs. They are `step` blocks apart.
static void row4(const struct q4 *w, int blocks, const struct q8 *x, int step, int nx, float *out)
{
	const uint8x16_t low = vdupq_n_u8(15);
	for (int i = 0; i < nx; i++)
		out[i] = 0;
	for (int b = 0; b < blocks; b++, w++) {
		int8x16_t q[16];
		for (int i = 0; i < 4; i++) {
			uint8x16_t p0 = vld1q_u8(w->q + i * 32), p1 = vld1q_u8(w->q + i * 32 + 16);
			q[i * 4] = vreinterpretq_s8_u8(vandq_u8(p0, low)), q[i * 4 + 1] = vreinterpretq_s8_u8(vandq_u8(p1, low));
			q[i * 4 + 2] = vreinterpretq_s8_u8(vshrq_n_u8(p0, 4)), q[i * 4 + 3] = vreinterpretq_s8_u8(vshrq_n_u8(p1, 4));
		}
		u32 s[3], t[4];
		memcpy(s, w->scales, 12);
		t[0] = s[0] & 0x3f3f3f3f, t[1] = (s[2] & 0x0f0f0f0f) | (s[0] >> 6 & 0x03030303) << 4;
		t[2] = s[1] & 0x3f3f3f3f, t[3] = (s[2] >> 4 & 0x0f0f0f0f) | (s[1] >> 6 & 0x03030303) << 4;
		const u8 *scale = (const u8 *)t;
		int16x8_t mins = vreinterpretq_s16_u16(vmovl_u8(vld1_u8(scale + 8)));
		float d = w->d, dmin = w->dmin;
		for (int i = 0; i < nx; i++) {
			const struct q8 *v = x + i * step + b;
			int32x4_t sum = vdupq_n_s32(0);
			for (int j = 0; j < 8; j++) {
				int32x4_t p = vdotq_s32(vdupq_n_s32(0), q[j * 2], vld1q_s8(v->q + j * 32));
				p = vdotq_s32(p, q[j * 2 + 1], vld1q_s8(v->q + j * 32 + 16));
				sum = vmlaq_n_s32(sum, p, scale[j]);
			}
			int16x8_t two = vpaddq_s16(vld1q_s16(v->sums), vld1q_s16(v->sums + 8));
			int32x4_t under = vmlal_high_s16(vmull_s16(vget_low_s16(two), vget_low_s16(mins)), two, mins);
			out[i] += v->d * (d * (float)vaddvq_s32(sum) - dmin * (float)vaddvq_s32(under));
		}
	}
}

static void row6(const struct q6 *w, int blocks, const struct q8 *x, int step, int nx, float *out)
{
	const uint8x16_t low = vdupq_n_u8(15), two = vdupq_n_u8(3);
	for (int i = 0; i < nx; i++)
		out[i] = 0;
	for (int b = 0; b < blocks; b++, w++) {
		int8x16_t q[16];
		for (int i = 0; i < 2; i++)
			for (int j = 0; j < 2; j++) {
				uint8x16_t h = vld1q_u8(w->hi + i * 32 + j * 16), l0 = vld1q_u8(w->lo + i * 64 + j * 16), l1 = vld1q_u8(w->lo + i * 64 + 32 + j * 16);
				int8x16_t *o = q + i * 8 + j;
				o[0] = vreinterpretq_s8_u8(vorrq_u8(vandq_u8(l0, low), vshlq_n_u8(vandq_u8(h, two), 4)));
				o[2] = vreinterpretq_s8_u8(vorrq_u8(vandq_u8(l1, low), vshlq_n_u8(vandq_u8(vshrq_n_u8(h, 2), two), 4)));
				o[4] = vreinterpretq_s8_u8(vorrq_u8(vshrq_n_u8(l0, 4), vshlq_n_u8(vandq_u8(vshrq_n_u8(h, 4), two), 4)));
				o[6] = vreinterpretq_s8_u8(vorrq_u8(vshrq_n_u8(l1, 4), vshlq_n_u8(vshrq_n_u8(h, 6), 4)));
			}
		int16x8_t s0 = vmovl_s8(vld1_s8(w->scales)), s1 = vmovl_s8(vld1_s8(w->scales + 8));
		float d = w->d;
		for (int i = 0; i < nx; i++) {
			const struct q8 *v = x + i * step + b;
			int32x4_t sum = vdupq_n_s32(0);
			for (int j = 0; j < 16; j++)
				sum = vmlaq_n_s32(sum, vdotq_s32(vdupq_n_s32(0), q[j], vld1q_s8(v->q + j * 16)), w->scales[j]);
			int16x8_t a = vld1q_s16(v->sums), c = vld1q_s16(v->sums + 8);
			int32x4_t under = vmlal_high_s16(vmull_s16(vget_low_s16(a), vget_low_s16(s0)), a, s0);
			under = vmlal_high_s16(vmlal_s16(under, vget_low_s16(c), vget_low_s16(s1)), c, s1);
			out[i] += v->d * d * (float)(vaddvq_s32(sum) - 32 * vaddvq_s32(under));
		}
	}
}

struct mul { const struct matrix *w; const struct q8 *x; float *out; int nx; };
static void mul_rows(void *arg, int from, int to)
{
	const struct mul *j = arg;
	const struct matrix *w = j->w;
	int blocks = w->cols / 256;
	size bytes = (size)blocks * (w->kind == Q4 ? sizeof(struct q4) : sizeof(struct q6));
	float o[GM_BATCH];
	for (int r = from; r < to; r++) {
		const u8 *p = w->w + (size)r * bytes;
		if (w->kind == Q4)
			row4((const void *)p, blocks, j->x, blocks, j->nx, o);
		else
			row6((const void *)p, blocks, j->x, blocks, j->nx, o);
		for (int i = 0; i < j->nx; i++)
			j->out[(size)i * (size)w->rows + (size)r] = o[i];
	}
}

// out[i] = W x[i], for each of nx inputs.
static void multiply(struct gemma *m, float *out, const struct matrix *w, const float *x, int nx)
{
	for (int i = 0; i < nx; i++)
		shrink(m->small + i * w->cols / 256, x + (size)i * (size)w->cols, w->cols);
	struct mul j = {w, m->small, out, nx};
	gm_parallel(mul_rows, &j, w->rows, w->rows > 20000 ? 1024 : 64);
}

static void expand(const struct matrix *w, int row, float *out)  // One row as plain numbers.
{
	int blocks = w->cols / 256;
	if (w->kind == Q6) {
		const struct q6 *b = (const struct q6 *)w->w + (size)row * (size)blocks;
		for (int n = 0; n < blocks; n++, b++)
			for (int i = 0; i < 256; i++) {
				int half = i / 128 * 64, k = i % 128, l = b->lo[half + k % 64], h = b->hi[half / 2 + k % 32];
				int v = (k < 64 ? l & 15 : l >> 4) | (h >> (k / 32 * 2) & 3) << 4;
				*out++ = (float)b->d * (float)b->scales[i / 16] * (float)(v - 32);
			}
		return;
	}
	const struct q4 *b = (const struct q4 *)w->w + (size)row * (size)blocks;
	for (int n = 0; n < blocks; n++, b++) {
		u32 s[3], t[4];
		memcpy(s, b->scales, 12);
		t[0] = s[0] & 0x3f3f3f3f, t[1] = (s[2] & 0x0f0f0f0f) | (s[0] >> 6 & 0x03030303) << 4;
		t[2] = s[1] & 0x3f3f3f3f, t[3] = (s[2] >> 4 & 0x0f0f0f0f) | (s[1] >> 6 & 0x03030303) << 4;
		for (int i = 0; i < 256; i++) {
			int p = b->q[i / 64 * 32 + i % 32], v = i % 64 < 32 ? p & 15 : p >> 4;
			*out++ = (float)b->d * (float)((u8 *)t)[i / 32] * (float)v - (float)b->dmin * (float)((u8 *)t)[8 + i / 32];
		}
	}
}

static void normal(const struct gemma *m, float *x, const float *w, int n)  // In place.
{
	float32x4_t s = vdupq_n_f32(0);
	for (int i = 0; i < n; i += 4) {
		float32x4_t v = vld1q_f32(x + i);
		s = vfmaq_f32(s, v, v);
	}
	float k = 1 / __builtin_sqrtf(vaddvq_f32(s) / (float)n + m->eps);
	for (int i = 0; i < n; i++)
		x[i] = x[i] * k * w[i];
}

static void turn(float *x, const float *rope, int half)  // The first half turns with the second.
{
	for (int i = 0; i < half; i++) {
		float a = x[i], b = x[half + i], c = rope[i], s = rope[half + i];
		x[i] = a * c - b * s, x[half + i] = b * c + a * s;
	}
}

struct look { struct gemma *m; int layer, nx, far; };
static void look_heads(void *arg, int from, int to)  // One piece is one head of one token.
{
	const struct look *j = arg;
	struct gemma *m = j->m;
	int h = m->head;
	float w[8192];
	for (int item = from; item < to; item++) {
		int i = item / m->heads, e = item % m->heads, g = e * m->kv / m->heads, t = m->n + i;
		int first = j->far || t < m->window ? 0 : t - m->window + 1;
		const float *q = m->a + (size)(i * m->heads + e) * (size)h;
		float *o = m->b + (size)(i * m->heads + e) * (size)h, top = -1e30f, sum = 0, k = 1 / __builtin_sqrtf((float)h);
		size block = (size)g * (size)m->context * (size)h;
		const __fp16 *ks = m->k[j->layer] + block, *vs = m->v[j->layer] + block;
		for (int p = first; p <= t; p++) {
			const __fp16 *key = ks + (size)p * (size)h;
			float32x4_t s0 = vdupq_n_f32(0), s1 = s0;
			for (int c = 0; c < h; c += 8) {
				s0 = vfmaq_f32(s0, vcvt_f32_f16(vld1_f16(key + c)), vld1q_f32(q + c));
				s1 = vfmaq_f32(s1, vcvt_f32_f16(vld1_f16(key + c + 4)), vld1q_f32(q + c + 4));
			}
			w[p] = vaddvq_f32(vaddq_f32(s0, s1)) * k, top = w[p] > top ? w[p] : top;
		}
		for (int p = first; p <= t; p++)
			sum += w[p] = exp_(w[p] - top);
		for (int c = 0; c < h; c++)
			o[c] = 0;
		for (int p = first; p <= t; p++) {
			float s = w[p] / sum;
			const __fp16 *v = vs + (size)p * (size)h;
			if (s > 1e-7f)
				for (int c = 0; c < h; c += 4)
					vst1q_f32(o + c, vfmaq_n_f32(vld1q_f32(o + c), vcvt_f32_f16(vld1_f16(v + c)), s));
		}
	}
}

static void bend(void *arg, int from, int to)  // a = gelu(a) * b
{
	struct gemma *m = arg;
	for (size i = (size)from * 256; i < (size)to * 256; i++) {
		float x = m->a[i], z = 1.5957691f * (x + 0.044715f * x * x * x);
		z = z > 40 ? 40 : z < -40 ? -40 : z;
		m->a[i] = x * (1 - 1 / (1 + exp_(z))) * m->b[i];
	}
}

int gm_read(struct gemma *m, const int *tokens, int n)
{
	int d = m->dim, h = m->head;
	if (n < 1 || n > GM_BATCH || m->n + n > m->context || m->context > 8192)
		return 0;
	float scale = __builtin_sqrtf((float)d);
	for (int i = 0; i < n; i++) {
		if (tokens[i] < 0 || tokens[i] >= m->vocab)
			return 0;
		float *x = m->x + i * d;
		expand(&m->embed, tokens[i], x);
		for (int c = 0; c < d; c++)
			x[c] *= scale;
	}
	for (int L = 0; L < m->layers; L++) {
		const struct layer *l = &m->l[L];
		int far = L % 6 == 5, kvd = m->kv * h;
		memcpy(m->y, m->x, (size)(n * d) * 4);
		for (int i = 0; i < n; i++)
			normal(m, m->y + i * d, l->norm1, d);
		multiply(m, m->a, &l->q, m->y, n);
		multiply(m, m->b, &l->k, m->y, n);
		multiply(m, m->c, &l->v, m->y, n);
		for (int i = 0; i < n; i++) {
			const float *rope = m->rope[far] + (size)(m->n + i) * (size)h;
			for (int e = 0; e < m->heads; e++) {
				float *q = m->a + (i * m->heads + e) * h;
				normal(m, q, l->normq, h), turn(q, rope, h / 2);
			}
			for (int g = 0; g < m->kv; g++) {
				float *k = m->b + i * kvd + g * h, *v = m->c + i * kvd + g * h;
				normal(m, k, l->normk, h), turn(k, rope, h / 2);
				size at = ((size)g * (size)m->context + (size)(m->n + i)) * (size)h;
				for (int c = 0; c < h; c++)
					m->k[L][at + (size)c] = (__fp16)k[c], m->v[L][at + (size)c] = (__fp16)v[c];
			}
		}
		struct look j = {m, L, n, far};
		gm_parallel(look_heads, &j, n * m->heads, 1);
		multiply(m, m->y, &l->o, m->b, n);
		for (int i = 0; i < n; i++)
			normal(m, m->y + i * d, l->norm1b, d);
		for (int i = 0; i < n * d; i++)
			m->x[i] += m->y[i];
		memcpy(m->y, m->x, (size)(n * d) * 4);
		for (int i = 0; i < n; i++)
			normal(m, m->y + i * d, l->norm2, d);
		multiply(m, m->a, &l->gate, m->y, n);
		multiply(m, m->b, &l->up, m->y, n);
		gm_parallel(bend, m, n * m->ffn / 256, 8);
		multiply(m, m->y, &l->down, m->a, n);
		for (int i = 0; i < n; i++)
			normal(m, m->y + i * d, l->norm2b, d);
		for (int i = 0; i < n * d; i++)
			m->x[i] += m->y[i];
	}
	memcpy(m->was + m->n, tokens, (size)n * 4);
	m->n += n, m->rows = n;
	return 1;
}

static const float *judge(struct gemma *m, int n)  // Scores for each of the last n tokens.
{
	memcpy(m->y, m->x + (m->rows - n) * m->dim, (size)(n * m->dim) * 4);
	for (int i = 0; i < n; i++)
		normal(m, m->y + i * m->dim, m->norm, m->dim);
	multiply(m, m->scores, &m->embed, m->y, n);
	return m->scores;
}
const float *gm_scores(struct gemma *m) { return judge(m, 1); }
const int *gm_history(const struct gemma *m) { return m->was; }

static int choose(const struct gemma *m, const float *s, float heat, unsigned long long *seed)
{
	enum { TOP = 40 };
	int best[TOP], n = 0;
	for (int t = 0; t < m->vocab; t++) {
		if (n == TOP && s[t] <= s[best[n - 1]])
			continue;
		int i = n < TOP ? n++ : n - 1;
		for (; i && s[best[i - 1]] < s[t]; i--)
			best[i] = best[i - 1];
		best[i] = t;
	}
	if (heat <= 0)
		return best[0];
	float p[TOP], sum = 0, all = 0;
	for (int i = 0; i < n; i++)
		sum += p[i] = exp_((s[best[i]] - s[best[0]]) / heat);
	int keep = 0;
	while (keep < n && all < 0.92f * sum)
		all += p[keep++];
	*seed ^= *seed << 13, *seed ^= *seed >> 7, *seed ^= *seed << 17;
	float at = (float)(*seed >> 40) / 16777216.0f * all;
	for (int i = 0; i < keep; i++)
		if ((at -= p[i]) < 0)
			return best[i];
	return best[0];
}

int gm_choose(struct gemma *m, float heat, unsigned long long *seed) { return choose(m, gm_scores(m), heat, seed); }

int gm_next(struct gemma *m, int token, float heat, unsigned long long *seed, int *out)
{
	int t[GM_GUESS + 1] = {token}, k = 0, n = m->n, most = m->context - n - 1;
	const int *was = m->was;
	// The latest place with the same three tokens, or else the same two.
	for (int same = 3; same > 1 && !k && n > same; same--)
		for (int at = n - 1; at >= same - 1 && !k; at--) {
			if (was[at] != token || was[at - 1] != was[n - 1] || (same > 2 && was[at - 2] != was[n - 2]))
				continue;
			int far = same > 2 ? GM_GUESS : 3;
			while (k < far && k < most && at + 1 + k < n)
				t[1 + k] = was[at + 1 + k], k++;
			if (!k)
				break;
		}
	if (!gm_read(m, t, k + 1))
		return 0;
	const float *s = judge(m, k + 1);
	int c = 0;
	do
		out[c] = choose(m, s + (size)c * (size)m->vocab, heat, seed);
	while (c < k && out[c] == t[c + 1] && ++c);
	gm_back(m, n + c + 1);
	return c + 1;
}
