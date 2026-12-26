#include "image.h"

// ---- Inflate ----

#define QUICK 10
struct code { u16 quick[1 << QUICK]; u16 count[16], symbol[320]; };  // Quick: the symbol times 16, and its length.
struct bits { const u8 *p, *end; u64 v; int n, past; };

static void fill_up(struct bits *b)
{
	while (b->n <= 56) {
		if (b->p < b->end)
			b->v |= (u64)*b->p++ << b->n;
		else
			b->past++;
		b->n += 8;
	}
}

static u32 take(struct bits *b, int n)
{
	if (b->n < n)
		fill_up(b);
	u32 r = (u32)(b->v & ((1ull << n) - 1));
	b->v >>= n, b->n -= n;
	return r;
}

static int code_make(struct code *c, const u8 *length, int n)
{
	int left = 1, at[16] = {0}, value = 0, first[16];
	memset(c, 0, sizeof *c);
	for (int i = 0; i < n; i++)
		c->count[length[i]]++;
	c->count[0] = 0;
	for (int i = 1; i < 16; i++) {
		left = left * 2 - c->count[i];
		if (left < 0)
			return 0;
		at[i] = at[i - 1] + c->count[i - 1];
		value = (value + c->count[i - 1]) << 1, first[i] = value;
	}
	for (int i = 0; i < n; i++) {
		int l = length[i], v;
		if (!l)
			continue;
		c->symbol[at[l]++] = (u16)i, v = first[l]++;
		if (l > QUICK)
			continue;
		int turned = 0;
		for (int k = 0; k < l; k++)
			turned |= (v >> k & 1) << (l - 1 - k);
		for (int k = turned; k < 1 << QUICK; k += 1 << l)
			c->quick[k] = (u16)(i << 4 | l);
	}
	return 1;
}

static int symbol(struct bits *b, const struct code *c)
{
	if (b->n < 15)
		fill_up(b);
	int q = c->quick[b->v & ((1 << QUICK) - 1)];
	if (q) {
		b->v >>= q & 15, b->n -= q & 15;
		return q >> 4;
	}
	int v = 0, first = 0, at = 0;
	for (int l = 1; l < 16; l++) {
		v |= (int)(b->v >> (l - 1) & 1);
		if (v - first < c->count[l]) {
			b->v >>= l, b->n -= l;
			return c->symbol[at + v - first];
		}
		at += c->count[l], first = (first + c->count[l]) << 1, v <<= 1;
	}
	return -1;
}

i64 inflate(const u8 *in, u64 size, u8 *out, u64 max)
{
	static const u16 LEN_BASE[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
	static const u8 LEN_MORE[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
	static const u16 FAR_BASE[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
	static struct code lit, far;
	struct bits b = {in, in + size, 0, 0, 0};
	u64 n = 0;
	for (int last = 0; !last;) {
		last = (int)take(&b, 1);
		int kind = (int)take(&b, 2);
		if (kind == 3 || b.past > 8)
			return -1;
		if (!kind) {
			take(&b, b.n & 7);
			u32 k = take(&b, 16), not_k = take(&b, 16);
			if ((k ^ not_k) != 0xFFFF || k > max - n)
				return -1;
			for (; k && b.n; k--)
				out[n++] = (u8)take(&b, 8);
			if (b.past || k > (u64)(b.end - b.p))
				return -1;
			memcpy(out + n, b.p, k), n += k, b.p += k;
			b.v = 0;
			continue;
		}
		u8 length[320] = {0};
		int nl = 288, nf = 30;
		if (kind == 1) {
			for (int i = 0; i < 288; i++)
				length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
			memset(length + 288, 5, 30);
		} else {
			static const u8 ORDER[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
			u8 small[19] = {0};
			nl = (int)take(&b, 5) + 257, nf = (int)take(&b, 5) + 1;
			int ns = (int)take(&b, 4) + 4;
			if (nl > 286 || nf > 30)
				return -1;
			for (int i = 0; i < ns; i++)
				small[ORDER[i]] = (u8)take(&b, 3);
			if (!code_make(&lit, small, 19))
				return -1;
			for (int i = 0; i < nl + nf;) {
				int s = symbol(&b, &lit), again = 1, what = s;
				if (s < 0 || b.past > 8 || (s == 16 && !i))
					return -1;
				if (s >= 16)
					again = s == 16 ? 3 + (int)take(&b, 2) : s == 17 ? 3 + (int)take(&b, 3) : 11 + (int)take(&b, 7), what = s == 16 ? length[i - 1] : 0;
				if (i + again > nl + nf)
					return -1;
				while (again--)
					length[i++] = (u8)what;
			}
			if (!length[256])
				return -1;
		}
		if (!code_make(&lit, length, nl) || !code_make(&far, length + nl, nf))
			return -1;
		for (;;) {
			int s = symbol(&b, &lit);
			if (s < 0 || b.past > 8)
				return -1;
			if (s < 256) {
				if (n == max)
					return -1;
				out[n++] = (u8)s;
				continue;
			}
			if (s == 256)
				break;
			if ((s -= 257) >= LEN(LEN_BASE))
				return -1;
			u32 k = LEN_BASE[s] + take(&b, LEN_MORE[s]);
			int f = symbol(&b, &far);
			if (f < 0 || f >= 30)
				return -1;
			u64 back = FAR_BASE[f] + take(&b, f < 4 ? 0 : f / 2 - 1);
			if (back > n || k > max - n)
				return -1;
			for (; k; k--, n++)
				out[n] = out[n - back];
		}
	}
	return b.past * 8 > b.n ? -1 : (i64)n;  // More was read than there is.
}

// ---- Dots, row by row ----

// Takes the rows of the whole picture and writes the smaller one: each dot is the average of a square.
struct sink { struct image *p; int by, rows; u32 *sum; };

static int sink_open(struct sink *s, struct image *p, int w, int h)
{
	if (w < 1 || h < 1 || w > 32768 || h > 32768)
		return E_INVAL;
	*s = (struct sink){p, 1, 0, NULL};
	while ((u64)((w + s->by - 1) / s->by) * (u64)((h + s->by - 1) / s->by) > IMAGE_DOTS)
		s->by++;
	*p = (struct image){NULL, (w + s->by - 1) / s->by, (h + s->by - 1) / s->by, w, h};
	p->px = malloc((u64)p->w * (u64)p->h * 4);
	if (s->by > 1)
		s->sum = malloc((u64)p->w * 20);
	if (!p->px || (s->by > 1 && !s->sum))
		return E_NOMEM;
	if (s->sum)
		memset(s->sum, 0, (u64)p->w * 20);
	return 0;
}

static void sink_row(struct sink *s, const u32 *row, int y)
{
	struct image *p = s->p;
	u32 *out = p->px + (u64)(y / s->by) * (u64)p->w;
	if (s->by == 1) {
		memcpy(out, row, (u64)p->w * 4);
		return;
	}
	for (int x = 0; x < p->full_w; x++) {
		u32 *q = s->sum + x / s->by * 5, v = row[x], a = v >> 24;
		q[0] += (v >> 16 & 255) * a / 255, q[1] += (v >> 8 & 255) * a / 255, q[2] += (v & 255) * a / 255, q[3] += a, q[4]++;
	}
	if ((y + 1) % s->by && y + 1 != p->full_h)
		return;
	for (int x = 0; x < p->w; x++) {
		u32 *q = s->sum + x * 5, a = q[3] / q[4], k = MAX(q[3], 1u);
		out[x] = a << 24 | MIN(q[0] * 255 / k, 255u) << 16 | MIN(q[1] * 255 / k, 255u) << 8 | MIN(q[2] * 255 / k, 255u);
	}
	memset(s->sum, 0, (u64)p->w * 20);
}

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u32 be16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }

// ---- PNG ----

struct png { u32 w, h; int depth, kind, woven, many; u32 pal[256]; int clear[3], has_clear; };

static u64 png_row(const struct png *g, u32 w) { return ((u64)w * (u64)(g->many * g->depth) + 7) / 8; }

// Undoes the filter of one row. `up` is the row before, or NULL.
static int png_plain(u8 *r, const u8 *up, u64 n, u64 one, int filter)
{
	if (filter > 4)
		return 0;
	for (u64 i = 0; i < n && filter; i++) {
		int a = i >= one ? r[i - one] : 0, b = up ? up[i] : 0, c = up && i >= one ? up[i - one] : 0, v;
		if (filter == 4) {
			int pa = b - c, pb = a - c, pc = pa + pb;
			pa = pa < 0 ? -pa : pa, pb = pb < 0 ? -pb : pb, pc = pc < 0 ? -pc : pc;
			v = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
		} else
			v = filter == 1 ? a : filter == 2 ? b : (a + b) / 2;
		r[i] = (u8)(r[i] + v);
	}
	return 1;
}

static u32 png_dot(const struct png *g, const u8 *r, u32 x)
{
	int v[4], d = g->depth, most = (1 << MIN(d, 8)) - 1;
	for (int i = 0; i < g->many; i++) {
		u64 at = (u64)x * (u64)g->many + (u64)i;
		v[i] = d == 16 ? (int)be16(r + at * 2) : d == 8 ? r[at] : r[at * (u64)d / 8] >> (8 - d - (int)(at * (u64)d % 8)) & most;
	}
	if (g->kind == 3)
		return g->pal[v[0]];
	int clear = g->has_clear && v[0] == g->clear[0] && (g->kind == 0 || (v[1] == g->clear[1] && v[2] == g->clear[2]));
	for (int i = 0; i < g->many; i++)
		v[i] = d == 16 ? v[i] >> 8 : v[i] * 255 / most;
	u32 a = g->kind == 4 ? (u32)v[1] : g->kind == 6 ? (u32)v[3] : clear ? 0 : 255;
	return g->kind & 2 ? a << 24 | (u32)v[0] << 16 | (u32)v[1] << 8 | (u32)v[2] : a << 24 | (u32)v[0] * 0x10101;
}

static int png_open(struct image *p, const u8 *f, u64 size)
{
	static struct png g;
	static const u8 X0[] = {0, 4, 0, 2, 0, 1, 0}, Y0[] = {0, 0, 4, 0, 2, 0, 1}, DX[] = {8, 8, 4, 4, 2, 2, 1}, DY[] = {8, 8, 8, 4, 4, 2, 2};
	memset(&g, 0, sizeof g);
	u8 *packed = malloc(size), *raw = NULL;
	u64 n = 0, need = 0;
	u32 *row = NULL;
	struct sink s = {0};
	int e = E_INVAL;
	if (!packed)
		return E_NOMEM;
	for (u64 at = 8; size - at >= 12;) {
		u32 k = be32(f + at);
		const u8 *name = f + at + 4, *b = f + at + 8;
		if (k > size - at - 12)
			k = (u32)(size - at - 12);  // A file that was cut off shows what it has, if that is enough.
		if (!memcmp(name, "IHDR", 4) && k >= 13) {
			static const u8 MANY[] = {1, 0, 3, 1, 2, 0, 4};
			g.w = be32(b), g.h = be32(b + 4), g.depth = b[8], g.kind = b[9], g.woven = b[12];
			g.many = g.kind < 7 ? MANY[g.kind] : 0;
			int d = g.depth, fits = d == 8 || (d == 16 && g.kind != 3) || ((d == 1 || d == 2 || d == 4) && (g.kind == 0 || g.kind == 3));
			if (!fits || !g.many || g.woven > 1 || !g.w || !g.h || g.w > 32768 || g.h > 32768)
				goto out;
			for (int i = 0; i < 256; i++)
				g.pal[i] = 0xFF000000;
		} else if (!memcmp(name, "PLTE", 4)) {
			for (u32 i = 0; i < MIN(k / 3, 256u); i++)
				g.pal[i] = (g.pal[i] & 0xFF000000) | (u32)b[i * 3] << 16 | (u32)b[i * 3 + 1] << 8 | b[i * 3 + 2];
		} else if (!memcmp(name, "tRNS", 4)) {
			for (u32 i = 0; g.kind == 3 && i < MIN(k, 256u); i++)
				g.pal[i] = (g.pal[i] & 0xFFFFFF) | (u32)b[i] << 24;
			if ((g.kind == 0 && k >= 2) || (g.kind == 2 && k >= 6)) {
				for (u32 i = 0; i < (g.kind ? 3u : 1u); i++)
					g.clear[i] = (int)be16(b + i * 2);
				g.has_clear = 1;
			}
		} else if (!memcmp(name, "IDAT", 4)) {
			memcpy(packed + n, b, k), n += k;
		} else if (!memcmp(name, "IEND", 4))
			break;
		at += 12 + (u64)k;
	}
	if (!g.w || n < 6)
		goto out;
	for (int i = 0; i < 7; i++) {
		u32 w = g.woven ? (g.w + DX[i] - 1 - X0[i]) / DX[i] : g.w, h = g.woven ? (g.h + DY[i] - 1 - Y0[i]) / DY[i] : g.h;
		if (w && (g.woven || !i))
			need += (png_row(&g, w) + 1) * h;
	}
	e = E_NOMEM;
	if (need > 200u << 20 || !(raw = malloc(need)) || !(row = malloc((u64)g.w * 4)))
		goto out;
	e = E_INVAL;
	if (inflate(packed + 2, n - 2, raw, need) != (i64)need)
		goto out;
	free(packed), packed = NULL;
	if ((e = sink_open(&s, p, (int)g.w, (int)g.h)))
		goto out;
	u64 at = 0, one = MAX((u64)(g.many * g.depth / 8), 1ull);
	e = E_INVAL;
	for (int i = 0; i < (g.woven ? 7 : 1); i++) {
		u32 w = g.woven ? (g.w + DX[i] - 1 - X0[i]) / DX[i] : g.w, h = g.woven ? (g.h + DY[i] - 1 - Y0[i]) / DY[i] : g.h;
		u64 line = png_row(&g, w);
		const u8 *up = NULL;
		for (u32 y = 0; w && y < h; y++, at += line + 1) {
			u8 *r = raw + at + 1;
			if (!png_plain(r, up, line, one, raw[at]))
				goto out;
			up = r;
			if (!g.woven) {
				for (u32 x = 0; x < w; x++)
					row[x] = png_dot(&g, r, x);
				sink_row(&s, row, (int)y);
				continue;
			}
			for (u32 x = 0; x < w; x++) {  // Out of order, so a smaller picture takes one dot of each square.
				u32 px = X0[i] + x * DX[i], py = Y0[i] + y * DY[i];
				if (px % (u32)s.by == 0 && py % (u32)s.by == 0)
					p->px[(u64)(py / (u32)s.by) * (u64)p->w + px / (u32)s.by] = png_dot(&g, r, x);
			}
		}
	}
	e = 0;
out:
	free(packed), free(raw), free(row), free(s.sum);
	return e;
}

// ---- JPEG ----

struct huff { int most[18], first[17], at[17]; u8 symbol[256]; u16 quick[256]; int ok; };
struct part { int id, h, v, q, w8, h8, stride; short *co; int dc_, ac_, pred; };  // w8, h8: how many squares it has. Stride: with what fills up.
static struct jpeg {
	const u8 *p, *end;
	u32 acc;
	int nacc, marker, w, h, n, progressive, most_h, most_v, mcu_w, mcu_h, every, turn;
	u16 q[4][64];
	struct huff dc[4], ac[4];
	struct part c[3];
	int eob;
} J;

static const u8 ZIG[64] = {0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
			   35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

static int huff_make(struct huff *h, const u8 *count, const u8 *sym, int n)
{
	int code = 0, k = 0;
	memset(h, 0, sizeof *h);
	memcpy(h->symbol, sym, (u64)n);
	for (int l = 1; l <= 16; l++) {
		h->at[l] = k, h->first[l] = code;
		for (int i = 0; i < count[l - 1]; i++, k++, code++)
			for (int j = 0; l <= 8 && j < 1 << (8 - l) && code < 1 << l; j++)
				h->quick[code << (8 - l) | j] = (u16)(l << 8 | sym[k]);
		if (code > 1 << l)
			return 0;
		h->most[l] = code, code <<= 1;
	}
	return h->ok = 1;
}

static void more(void)
{
	while (J.nacc <= 24) {
		u32 b = 0;
		if (!J.marker && J.p < J.end) {
			b = *J.p++;
			if (b == 0xFF) {
				while (J.p < J.end && *J.p == 0xFF)
					J.p++;
				u32 m = J.p < J.end ? *J.p++ : 0xD9;
				if (m)
					J.marker = (int)m, b = 0;  // From here on zeros are read.
			}
		}
		J.acc |= b << (24 - J.nacc), J.nacc += 8;
	}
}

static int bits(int n)
{
	if (!n)
		return 0;
	if (J.nacc < n)
		more();
	int v = (int)(J.acc >> (32 - n));
	J.acc <<= n, J.nacc -= n;
	return v;
}

static int huff(const struct huff *h)
{
	if (J.nacc < 16)
		more();
	int q = h->quick[J.acc >> 24];
	if (q) {
		J.acc <<= q >> 8, J.nacc -= q >> 8;
		return q & 255;
	}
	for (int l = 1; l <= 16; l++) {
		int v = (int)(J.acc >> (32 - l));
		if (v < h->most[l]) {
			J.acc <<= l, J.nacc -= l;
			return v >= h->first[l] ? h->symbol[(h->at[l] + v - h->first[l]) & 255] : 0;
		}
	}
	J.acc <<= 16, J.nacc -= 16;
	return 0;
}

static int number(int n)
{
	int v = bits(n);
	return n && v < 1 << (n - 1) ? v - (1 << n) + 1 : v;
}

// One square of 8 by 8 in one pass. A picture of one pass only has from 0, to 63 and no bits left out.
static void square(struct part *c, short *b, int from, int to, int high, int low)
{
	const struct huff *ac = &J.ac[c->ac_];
	if (!from) {
		if (high)
			b[0] |= (short)(bits(1) << low);
		else
			c->pred = (int)((u32)c->pred + (u32)number(huff(&J.dc[c->dc_]) & 15)), b[0] = (short)((u32)c->pred << low);
		from = 1;
	}
	if (to < from)
		return;
	if (!high) {
		if (J.eob) {
			J.eob--;
			return;
		}
		for (int k = from; k <= to; k++) {
			int s = huff(ac), run = s >> 4;
			if (!(s &= 15)) {
				if (run < 15) {
					J.eob = J.progressive ? (1 << run) - 1 + bits(run) : 0;
					return;
				}
				k += 15;
				continue;
			}
			k += run;
			int v = number(s);
			if (k <= 63)
				b[ZIG[k]] = (short)((u32)v << low);
		}
		return;
	}
	int k = from, one = 1 << low;
	if (!J.eob)
		for (; k <= to; k++) {
			int s = huff(ac), run = s >> 4, v = 0;
			if (s &= 15)
				v = bits(1) ? one : -one;
			else if (run < 15) {
				J.eob = (1 << run) + bits(run);
				break;
			}
			for (; k <= to; k++) {
				short *x = &b[ZIG[k]];
				if (*x) {
					if (bits(1) && !(*x & one))
						*x = (short)(*x + (*x > 0 ? one : -one));
				} else if (!run--)
					break;
			}
			if (v && k <= to)
				b[ZIG[k]] = (short)v;
		}
	if (J.eob) {
		for (; k <= to; k++) {
			short *x = &b[ZIG[k]];
			if (*x && bits(1) && !(*x & one))
				*x = (short)(*x + (*x > 0 ? one : -one));
		}
		J.eob--;
	}
}

static int scan(const u8 *b, u32 k)
{
	struct part *c[3];
	int n = k ? b[0] : 0;
	if (n < 1 || n > J.n || k < 4 + 2 * (u32)n)
		return 0;
	for (int i = 0; i < n; i++) {
		c[i] = NULL;
		for (int j = 0; j < J.n; j++)
			if (J.c[j].id == b[1 + i * 2])
				c[i] = &J.c[j];
		if (!c[i])
			return 0;
		c[i]->dc_ = b[2 + i * 2] >> 4 & 3, c[i]->ac_ = b[2 + i * 2] & 3;
	}
	int from = b[1 + n * 2], to = b[2 + n * 2], high = b[3 + n * 2] >> 4, low = b[3 + n * 2] & 15;
	if (!J.progressive)
		from = 0, to = 63, high = low = 0;
	if (from > to || to > 63 || low > 13 || (from && n > 1) || (J.progressive && !from && to))
		return 0;
	for (int i = 0; i < n; i++)
		if ((!from && !high && !J.dc[c[i]->dc_].ok) || (to && !J.ac[c[i]->ac_].ok))
			return 0;
	J.acc = 0, J.nacc = 0, J.marker = 0, J.eob = 0;
	int across = n > 1 ? J.mcu_w : c[0]->w8, down = n > 1 ? J.mcu_h : c[0]->h8, left = J.every;
	for (int i = 0; i < J.n; i++)
		J.c[i].pred = 0;
	for (int y = 0; y < down; y++)
		for (int x = 0; x < across; x++) {
			if (J.every && !left--) {
				if (!J.marker)  // It comes after the bits that fill up the last byte.
					J.nacc = 0, J.acc = 0, more();
				if (J.marker < 0xD0 || J.marker > 0xD7)
					return 1;  // Broken from here on. What there is can be shown.
				J.acc = 0, J.nacc = 0, J.marker = 0, J.eob = 0, left = J.every - 1;
				for (int i = 0; i < J.n; i++)
					J.c[i].pred = 0;
			}
			if (n == 1) {
				square(c[0], c[0]->co + ((u64)y * (u64)c[0]->stride + (u64)x) * 64, from, to, high, low);
				continue;
			}
			for (int i = 0; i < n; i++)
				for (int v = 0; v < c[i]->v; v++)
					for (int h = 0; h < c[i]->h; h++)
						square(c[i], c[i]->co + ((u64)(y * c[i]->v + v) * (u64)c[i]->stride + (u64)(x * c[i]->h + h)) * 64, from, to, high, low);
		}
	return 1;
}

static void square_dots(const short *b, const u16 *q, u8 *out, int stride)
{
	// Half the cosine of k times pi / 16.
	static const float C[9] = {.5f, .49039264f, .46193977f, .41573481f, .35355339f, .27778512f, .19134172f, .09754516f, 0};
	static float t[8][8];
	float a[64], m[64];
	if (!t[0][0])
		for (int u = 0; u < 8; u++)
			for (int x = 0; x < 8; x++) {
				int k = (2 * x + 1) * u % 32;
				k = k > 16 ? 32 - k : k;
				t[u][x] = u ? k > 8 ? -C[16 - k] : C[k] : .35355339f;
			}
	int flat = 1;
	for (int i = 1; i < 64; i++)
		flat &= !b[i];
	if (flat) {
		float v = (float)(b[0] * q[0]) / 8 + 128.5f;
		for (int y = 0; y < 8; y++)
			memset(out + y * stride, v < 0 ? 0 : v > 255 ? 255 : (int)v, 8);
		return;
	}
	for (int i = 0; i < 64; i++)
		a[i] = (float)(b[i] * q[i]);
	for (int y = 0; y < 8; y++)
		for (int x = 0; x < 8; x++) {
			float s = 0;
			for (int u = 0; u < 8; u++)
				s += a[y * 8 + u] * t[u][x];
			m[y * 8 + x] = s;
		}
	for (int y = 0; y < 8; y++)
		for (int x = 0; x < 8; x++) {
			float s = 128.5f;
			for (int u = 0; u < 8; u++)
				s += m[u * 8 + x] * t[u][y];
			out[y * stride + x] = (u8)(s < 0 ? 0 : s > 255 ? 255 : (int)s);
		}
}

static u32 colour(int y, int b, int r)
{
	b -= 128, r -= 128;
	int R = y + ((91881 * r + 32768) >> 16), G = y - ((22554 * b + 46802 * r + 32768) >> 16), B = y + ((116130 * b + 32768) >> 16);
	return 0xFF000000 | (u32)MAX(0, MIN(R, 255)) << 16 | (u32)MAX(0, MIN(G, 255)) << 8 | (u32)MAX(0, MIN(B, 255));
}

// How the camera was held, from the notes that it leaves in the file: 1 to 8.
static int held(const u8 *b, u32 k)
{
	if (k < 14 || memcmp(b, "Exif\0\0", 6))
		return 1;
	b += 6, k -= 6;
	int little = b[0] == 'I';
#define G16(at) (little ? (u32)(b[at] | b[(at) + 1] << 8) : be16(b + (at)))
	u32 at = little ? (u32)b[4] | (u32)b[5] << 8 | (u32)b[6] << 16 | (u32)b[7] << 24 : be32(b + 4);
	if (at > k || k - at < 2)
		return 1;
	u32 n = G16(at);
	for (u32 i = 0, p = at + 2; i < n && k >= 12 && p <= k - 12; i++, p += 12)
		if (G16(p) == 0x112)
			return G16(p + 8) >= 1 && G16(p + 8) <= 8 ? (int)G16(p + 8) : 1;
#undef G16
	return 1;
}

static int turned(struct image *p, int how)
{
	if (how < 2)
		return 0;
	int side = how > 4, w = side ? p->h : p->w, h = side ? p->w : p->h;
	u32 *o = malloc((u64)w * (u64)h * 4);
	if (!o)
		return E_NOMEM;
	for (int y = 0; y < p->h; y++)
		for (int x = 0; x < p->w; x++) {
			int rx = p->w - 1 - x, ry = p->h - 1 - y;
			int nx = how == 2 || how == 3 ? rx : how == 4 ? x : how == 5 || how == 8 ? y : ry;
			int ny = how == 2 ? y : how == 3 || how == 4 ? ry : how == 5 || how == 6 ? x : rx;
			o[(u64)ny * (u64)w + (u64)nx] = p->px[(u64)y * (u64)p->w + (u64)x];
		}
	free(p->px);
	int fw = p->full_w;
	p->px = o, p->w = w, p->h = h;
	if (side)
		p->full_w = p->full_h, p->full_h = fw;
	return 0;
}

static int frame(const u8 *b, u32 k)
{
	if (k < 6 || b[0] != 8 || J.w)
		return E_INVAL;
	J.h = (int)be16(b + 1), J.w = (int)be16(b + 3), J.n = b[5];
	if (!J.w || !J.h || J.w > 32768 || J.h > 32768 || (J.n != 1 && J.n != 3) || k < 6 + 3 * (u32)J.n) {
		J.w = 0;
		return E_INVAL;
	}
	for (int i = 0; i < J.n; i++) {
		struct part *c = &J.c[i];
		c->id = b[6 + i * 3], c->h = b[7 + i * 3] >> 4, c->v = b[7 + i * 3] & 15, c->q = b[8 + i * 3] & 3;
		if (c->h < 1 || c->h > 4 || c->v < 1 || c->v > 4)
			return E_INVAL;
		if (J.n == 1)
			c->h = c->v = 1;
		J.most_h = MAX(J.most_h, c->h), J.most_v = MAX(J.most_v, c->v);
	}
	J.mcu_w = (J.w + 8 * J.most_h - 1) / (8 * J.most_h), J.mcu_h = (J.h + 8 * J.most_v - 1) / (8 * J.most_v);
	for (int i = 0; i < J.n; i++) {
		struct part *c = &J.c[i];
		c->w8 = ((J.w * c->h + J.most_h - 1) / J.most_h + 7) / 8, c->h8 = ((J.h * c->v + J.most_v - 1) / J.most_v + 7) / 8;
		c->stride = J.mcu_w * c->h;
		u64 n = (u64)c->stride * (u64)(J.mcu_h * c->v) * 128;
		if (n > 200u << 20 || !(c->co = malloc(n)))
			return E_NOMEM;
		memset(c->co, 0, n);
	}
	return 0;
}

static int jpeg_open(struct image *p, const u8 *f, u64 size)
{
	int e = E_INVAL, seen = 0;
	u8 *band[3] = {0};
	u32 *row = NULL;
	struct sink s = {0};
	memset(&J, 0, sizeof J);
	J.turn = 1, J.end = f + size;
	for (const u8 *at = f + 2; J.end - at >= 4;) {
		if (*at != 0xFF) {
			at++;
			continue;
		}
		int m = at[1];
		if (m == 0xFF || !m || (m >= 0xD0 && m <= 0xD8) || m == 1) {
			at += m == 0xFF ? 1 : 2;
			continue;
		}
		if (m == 0xD9)
			break;
		u32 k = be16(at + 2);
		const u8 *b = at + 4;
		if (k < 2 || k > (u64)(J.end - at - 2))
			break;
		k -= 2, at = b + k;
		if (m == 0xDB)
			for (u32 i = 0; i < k;) {
				int wide = b[i] >> 4 ? 2 : 1, t = b[i] & 3;
				if (k - i < 1 + 64 * (u32)wide)
					break;
				for (int j = 0; j < 64; j++)
					J.q[t][ZIG[j]] = (u16)(wide == 2 ? be16(b + i + 1 + j * 2) : b[i + 1 + (u32)j]);
				i += 1 + 64 * (u32)wide;
			}
		else if (m == 0xC4)
			for (u32 i = 0; k - i >= 17 && i < k;) {
				int n = 0, t = b[i] & 3;
				for (int j = 1; j <= 16; j++)
					n += b[i + (u32)j];
				if (n > 256 || k - i - 17 < (u32)n || !huff_make(b[i] >> 4 ? &J.ac[t] : &J.dc[t], b + i + 1, b + i + 17, n))
					goto out;
				i += 17 + (u32)n;
			}
		else if (m == 0xDD && k >= 2)
			J.every = (int)be16(b);
		else if (m == 0xE1 && J.turn == 1)
			J.turn = held(b, k);
		else if (m >= 0xC0 && m <= 0xC2) {
			J.progressive = m == 0xC2;
			if ((e = frame(b, k)))
				goto out;
			e = E_INVAL;
		} else if (m > 0xC2 && m <= 0xCF && m != 0xC8 && m != 0xCC)
			goto out;  // Other kinds, which nobody uses.
		else if (m == 0xDA) {
			if (!J.w)
				goto out;
			J.p = at;
			if (!scan(b, k))
				break;
			seen = 1, at = J.p - (J.marker ? 2 : 0);  // Back to the mark that ended it.
		}
	}
	if (!seen || (e = sink_open(&s, p, J.w, J.h)))
		goto out;
	e = E_NOMEM;
	for (int i = 0; i < J.n; i++)
		if (!(band[i] = malloc((u64)J.c[i].stride * 8 * (u64)(J.c[i].v * 8))))
			goto out;
	if (!(row = malloc((u64)J.w * 4)))
		goto out;
	for (int my = 0; my < J.mcu_h; my++) {
		for (int i = 0; i < J.n; i++) {
			struct part *c = &J.c[i];
			for (int y = 0; y < c->v; y++)
				for (int x = 0; x < c->stride; x++)
					square_dots(c->co + ((u64)(my * c->v + y) * (u64)c->stride + (u64)x) * 64, J.q[c->q], band[i] + (y * c->stride * 8 + x) * 8, c->stride * 8);
		}
		for (int y = 0; y < 8 * J.most_v && my * 8 * J.most_v + y < J.h; y++) {
			const u8 *l[3];
			for (int i = 0; i < J.n; i++)
				l[i] = band[i] + y * J.c[i].v / J.most_v * J.c[i].stride * 8;
			for (int x = 0; x < J.w; x++)
				row[x] = J.n == 1 ? 0xFF000000 | l[0][x] * 0x10101u
						  : colour(l[0][x * J.c[0].h / J.most_h], l[1][x * J.c[1].h / J.most_h], l[2][x * J.c[2].h / J.most_h]);
			sink_row(&s, row, my * 8 * J.most_v + y);
		}
	}
	for (int i = 0; i < J.n; i++)
		free(J.c[i].co), J.c[i].co = NULL;
	e = turned(p, J.turn);
out:
	for (int i = 0; i < 3; i++)
		free(J.c[i].co), free(band[i]);
	free(row), free(s.sum);
	return e;
}

int image_open(struct image *p, const u8 *f, u64 size)
{
	memset(p, 0, sizeof *p);
	int e = size > 33 && !memcmp(f, "\x89PNG\r\n\x1a\n", 8) ? png_open(p, f, size) : size > 20 && f[0] == 0xFF && f[1] == 0xD8 ? jpeg_open(p, f, size) : E_INVAL;
	if (e)
		free(p->px), memset(p, 0, sizeof *p);
	return e;
}
