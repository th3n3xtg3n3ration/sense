// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "gfx.h"

struct fhead { short ascent, height; u32 first, count, pairs, npairs; };
struct glyph { u32 cp; short x, y; u8 w, h; u16 adv; u32 off; };
struct pair { u16 b, a; i32 by; };  // How much nearer b is drawn after a.
static const u8 *fonts;

const struct theme THEMES[2] = {
	{0xFFFFFFFF, 0xFFF4F5F7, 0xFF1B1F27, 0xFF687180, 0xFF0A7D73, 0xFFFFFFFF, 0xFFE2E5EA, 0xFFFFFFFF, 0xFFE9ECF0, 0xFFCF3A2E},
	{0xFF1A1C22, 0xFF23262D, 0xFFECEEF2, 0xFF9AA2AF, 0xFF3CCBBC, 0xFF08201D, 0xFF343943, 0xFF131519, 0xFF2F333C, 0xFFF0736A},
};

struct canvas canvas_of(u32 *px, int w, int h) { return (struct canvas){px, w, h, w * S, S, 0, 0, w, h}; }
struct canvas picture_of(u32 *px, int w, int h) { return (struct canvas){px, w, h, w, 1, 0, 0, w, h}; }

struct canvas clip(struct canvas c, int x, int y, int w, int h)
{
	c.x0 = MAX(c.x0, x), c.y0 = MAX(c.y0, y);
	c.x1 = MIN(c.x1, x + w), c.y1 = MIN(c.y1, y + h);
	return c;
}

static inline void blend(u32 *p, u32 color, u32 a)
{
	a = a * (color >> 24) / 255;
	if (a >= 255) {
		*p = color | 0xFF000000;
		return;
	}
	u32 d = *p, ia = 256 - a;
	u32 rb = ((color & 0xFF00FF) * a + (d & 0xFF00FF) * ia + 0x800080) >> 8 & 0xFF00FF;
	u32 g = ((color & 0xFF00) * a + (d & 0xFF00) * ia + 0x8000) >> 8 & 0xFF00;
	*p = 0xFF000000 | rb | g;
}

// From here on, dots: DOTS turns the clip into them.
#define DOTS int s = c->s, X0 = c->x0 * s, Y0 = c->y0 * s, X1 = c->x1 * s, Y1 = c->y1 * s; (void)X0, (void)Y0, (void)X1, (void)Y1

static void span(struct canvas *c, int j, int x0, int x1, u32 color)
{
	u32 *p = c->px + j * c->stride;
	if (color >> 24 == 255)
		for (int i = x0; i < x1; i++)
			p[i] = color;
	else
		for (int i = x0; i < x1; i++)
			blend(p + i, color, 255);
}

void fill(struct canvas *c, int x, int y, int w, int h, u32 color)
{
	DOTS;
	for (int j = MAX(y * s, Y0); j < MIN((y + h) * s, Y1); j++)
		span(c, j, MAX(x * s, X0), MIN((x + w) * s, X1), color);
}

static inline float fabs_(float v) { return v < 0 ? -v : v; }
static inline float root(float v) { return __builtin_sqrtf(v); }

static inline u32 cover(float d)
{
	return d <= -0.5f ? 255 : d >= 0.5f ? 0 : (u32)((0.5f - d) * 255.0f);
}

// The distance from a point to the edge of a rounded rectangle, negative inside.
static inline float box(float px, float py, float hw, float hh, float r)
{
	float qx = fabs_(px) - hw + r, qy = fabs_(py) - hh + r;
	float ox = MAX(qx, 0.0f), oy = MAX(qy, 0.0f), in = MIN(MAX(qx, qy), 0.0f);
	return root(ox * ox + oy * oy) + in - r;
}

static u32 mix(u32 a, u32 b, int k, int n)
{
	u32 v = 0;
	for (int i = 0; i < 32; i += 8) {
		int p = a >> i & 255, q = b >> i & 255;
		v |= (u32)(p + (q - p) * k / n) << i;
	}
	return v;
}

void grad(struct canvas *c, int x, int y, int w, int h, float r, u32 top, u32 bottom)
{
	DOTS;
	x *= s, y *= s, w *= s, h *= s;
	r = MIN(r * (float)s, (float)MIN(w, h) / 2);
	int R = (int)r + 1;
	float hw = (float)w / 2, hh = (float)h / 2;
	for (int j = MAX(y, Y0); j < MIN(y + h, Y1); j++) {
		u32 color = top == bottom ? top : mix(top, bottom, j - y, h);
		int corner = r > 0 && (j - y < R || y + h - 1 - j < R), k = corner ? MIN(R, (w + 1) / 2) : 0;
		span(c, j, MAX(x + k, X0), MIN(x + w - k, X1), color);
		if (!corner)
			continue;
		for (int side = 0; side < 2; side++) {
			int from = side ? MAX(x + w - k, x + k) : x, to = side ? x + w : x + k;
			for (int i = MAX(from, X0); i < MIN(to, X1); i++) {
				u32 a = cover(box((float)(i - x) + 0.5f - hw, (float)(j - y) + 0.5f - hh, hw, hh, r));
				if (a)
					blend(c->px + j * c->stride + i, color, a);
			}
		}
	}
}

void rrect(struct canvas *c, int x, int y, int w, int h, float r, u32 color) { grad(c, x, y, w, h, r, color, color); }

void rframe(struct canvas *c, int x, int y, int w, int h, float r, float t, u32 color)
{
	DOTS;
	x *= s, y *= s, w *= s, h *= s, r *= (float)s, t *= (float)s;
	int R = (int)MAX(r, t) + 1;
	float hw = (float)w / 2, hh = (float)h / 2;
	for (int j = MAX(y, Y0); j < MIN(y + h, Y1); j++) {
		int mid = j - y >= R && y + h - 1 - j >= R;
		for (int i = MAX(x, X0); i < MIN(x + w, X1); i++) {
			if (mid && i - x >= R && x + w - 1 - i >= R)
				i = x + w - R;
			if (i >= X1)
				break;
			u32 a = cover(fabs_(box((float)(i - x) + 0.5f - hw, (float)(j - y) + 0.5f - hh, hw, hh, r) + t / 2) - t / 2);
			if (a)
				blend(c->px + j * c->stride + i, color, a);
		}
	}
}

// Darkens what lies around a rounded rectangle, and nothing inside it.
void shadow(struct canvas *c, int x, int y, int w, int h, float r, int reach, int alpha)
{
	DOTS;
	x *= s, y *= s, w *= s, h *= s, reach *= s, r *= (float)s;
	int R = (int)r + 1, drop = reach / 4;
	float hw = (float)w / 2, hh = (float)h / 2, k = 1 / (float)(reach * reach);
	for (int j = MAX(Y0, y - reach + drop); j < MIN(Y1, y + h + reach + drop); j++) {
		int skip = j >= y + R && j < y + h - R;
		for (int i = MAX(X0, x - reach); i < MIN(X1, x + w + reach); i++) {
			if (skip && i >= x && i < x + w)
				i = x + w;
			if (i >= X1)
				break;
			float px = (float)(i - x) + .5f - hw, py = (float)(j - y) + .5f - hh;
			float d = (float)reach - MAX(box(px, py - (float)drop, hw, hh, r), 0);
			if (d > 0 && box(px, py, hw, hh, r) > -1)
				blend(c->px + j * c->stride + i, 0xFF000000, (u32)(d * d * k * (float)alpha));
		}
	}
}

void picture(struct canvas *c, int x, int y, const struct canvas *from)
{
	DOTS;
	for (int j = MAX(y * s, Y0); j < MIN((y + from->h) * s, Y1); j++) {
		const u32 *q = from->px + (j - y * s) * from->s / s * from->stride;
		u32 *p = c->px + j * c->stride;
		for (int i = MAX(x * s, X0); i < MIN((x + from->w) * s, X1); i++)
			p[i] = q[(i - x * s) * from->s / s];
	}
}

#define AREA(ax, ay, bx, by) \
	for (int j = MAX((int)(ay), Y0); j < MIN((int)(by) + 1, Y1); j++) \
		for (int i = MAX((int)(ax), X0); i < MIN((int)(bx) + 1, X1); i++)

void line(struct canvas *c, float ax, float ay, float bx, float by, float t, u32 color)
{
	DOTS;
	float f = (float)s;
	ax *= f, ay *= f, bx *= f, by *= f, t *= f;
	float dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy, m = t / 2 + 1;
	AREA(MIN(ax, bx) - m, MIN(ay, by) - m, MAX(ax, bx) + m, MAX(ay, by) + m) {
		float px = (float)i + 0.5f - ax, py = (float)j + 0.5f - ay;
		float k = l > 0 ? (px * dx + py * dy) / l : 0;
		k = MIN(MAX(k, 0.0f), 1.0f);
		float ex = px - k * dx, ey = py - k * dy;
		u32 a = cover(root(ex * ex + ey * ey) - t / 2);
		if (a)
			blend(c->px + j * c->stride + i, color, a);
	}
}

void circle(struct canvas *c, float x, float y, float r, u32 color) { line(c, x, y, x, y, r * 2, color); }

void arc(struct canvas *c, float x, float y, float r, float t, float mx, float my, float cosine, u32 color)
{
	DOTS;
	float f = (float)s;
	x *= f, y *= f, r *= f, t *= f;
	float sine = root(1 - cosine * cosine), m = r + t / 2 + 1;
	float e1x = mx * cosine - my * sine, e1y = mx * sine + my * cosine;
	float e2x = mx * cosine + my * sine, e2y = -mx * sine + my * cosine;
	AREA(x - m, y - m, x + m, y + m) {
		float px = (float)i + 0.5f - x, py = (float)j + 0.5f - y, l = root(px * px + py * py), d;
		if (px * mx + py * my >= l * cosine) {
			d = fabs_(l - r) - t / 2;
		} else {
			float ax = px - e1x * r, ay = py - e1y * r, bx = px - e2x * r, by = py - e2y * r;
			d = root(MIN(ax * ax + ay * ay, bx * bx + by * by)) - t / 2;
		}
		u32 a = cover(d);
		if (a)
			blend(c->px + j * c->stride + i, color, a);
	}
}

// The mark of Sense: an S made of two arcs that hold a spark each. The same
// numbers draw assets/logo.svg.
void logo(struct canvas *c, float x, float y, float s, int alpha)
{
	u32 a = (u32)alpha << 24;
	float r = s * 0.21f, t = s * 0.115f;
	arc(c, x, y - r, r, t, -0.8870f, -0.4617f, -0.4617f, a | 0x35C4B5);
	arc(c, x, y + r, r, t, 0.8870f, 0.4617f, -0.4617f, a | 0xF2A541);
	circle(c, x, y - r, s * 0.062f, a | 0xF2A541);
	circle(c, x, y + r, s * 0.062f, a | 0x35C4B5);
}

static const struct fhead *font_of(int f)
{
	if (!fonts)
		fonts = (const u8 *)SYS(SYS_SHARED, SHARED_FONTS);
	return (const struct fhead *)(fonts + 16) + f;
}

static const struct glyph *find(int f, u32 cp)
{
	const struct fhead *h = font_of(f);
	const struct glyph *g = (const struct glyph *)(fonts + ((const u32 *)fonts)[1]) + h->first;
	int lo = 0, hi = (int)h->count - 1;
	if (cp >= 32 && cp < 127)
		return g + cp - 32;
	while (lo <= hi) {
		int m = (lo + hi) / 2;
		if (g[m].cp == cp)
			return g + m;
		if (g[m].cp < cp)
			lo = m + 1;
		else
			hi = m - 1;
	}
	return cp == 0xFFFD ? g : find(f, 0xFFFD);
}

static int nearer(int f, u32 a, u32 b)  // In 1/64 of a dot.
{
	const struct fhead *h = font_of(f);
	const struct pair *p = (const struct pair *)(fonts + ((const u32 *)fonts)[2]) + h->pairs;
	u32 want = a << 16 | b;
	int lo = 0, hi = (int)h->npairs - 1;
	if (a > 0xFFFF || b > 0xFFFF)
		return 0;
	while (lo <= hi) {
		int m = (lo + hi) / 2;
		u32 at = (u32)p[m].a << 16 | p[m].b;
		if (at == want)
			return p[m].by;
		if (at < want)
			lo = m + 1;
		else
			hi = m - 1;
	}
	return 0;
}

int textn(struct canvas *c, int font, int x, int y, const char *t, int bytes, u32 color)
{
	DOTS;
	const char *end = t + bytes;
	int pen = x * S * 64, last = 0;
	font_of(font);
	const u8 *bits = fonts + ((const u32 *)fonts)[3];
	for (int cp; t < end && (cp = utf8_next(&t)); last = cp) {
		const struct glyph *g = find(font, (u32)cp);
		pen += nearer(font, (u32)last, (u32)cp);
		int gx = (pen + 32) / 64 + g->x, gy = y * S + g->y;
		if (gx < X1 && gx + g->w > X0)
			for (int j = MAX(0, Y0 - gy); j < g->h && gy + j < Y1; j++) {
				const u8 *b = bits + g->off + j * g->w;
				u32 *p = c->px + (gy + j) * c->stride + gx;
				for (int i = MAX(0, X0 - gx); i < g->w && gx + i < X1; i++)
					if (b[i])
						blend(p + i, color, b[i]);
			}
		pen += g->adv;
	}
	return (pen + 32 * S) / (64 * S);
}

int text(struct canvas *c, int font, int x, int y, const char *s, u32 color)
{
	return textn(c, font, x, y, s, (int)strlen(s), color);
}

int text_wn(int font, const char *s, int bytes)
{
	const char *end = s + bytes;
	int w = 32 * S, last = 0;
	for (int cp; s < end && (cp = utf8_next(&s)); last = cp)
		w += find(font, (u32)cp)->adv + nearer(font, (u32)last, (u32)cp);
	return w / (64 * S);
}

int text_w(int font, const char *s) { return text_wn(font, s, (int)strlen(s)); }
int text_h(int font) { return font_of(font)->height / S; }

void text_fit(struct canvas *c, int font, int x, int y, int w, const char *s, u32 color)
{
	if (text_w(font, s) <= w) {
		text(c, font, x, y, s, color);
		return;
	}
	int n = 0, dots = text_w(font, "…");
	for (int k; s[n] && text_wn(font, s, k = utf8_forward(s, n)) + dots <= w;)
		n = k;
	text(c, font, textn(c, font, x, y, s, n, color), y, "…", color);
}

void icon(struct canvas *c, enum icon k, float x, float y, float s, u32 col)
{
#define T_(ax, ay, bx, by) line(c, x + (ax) * s, y + (ay) * s, x + (bx) * s, y + (by) * s, t, col)
	float t = MAX(1.4f, s * 0.08f);
	switch (k) {
	case I_TERMINAL:
		T_(.22f, .3f, .44f, .5f); T_(.44f, .5f, .22f, .7f); T_(.54f, .72f, .8f, .72f);
		break;
	case I_FILES: case I_FOLDER:
		T_(.14f, .24f, .4f, .24f); T_(.4f, .24f, .5f, .35f); T_(.5f, .35f, .86f, .35f); T_(.86f, .35f, .86f, .78f);
		T_(.86f, .78f, .14f, .78f); T_(.14f, .78f, .14f, .24f);
		break;
	case I_NOTE: case I_FILE:
		T_(.25f, .14f, .6f, .14f); T_(.6f, .14f, .77f, .31f); T_(.77f, .31f, .77f, .86f); T_(.77f, .86f, .25f, .86f);
		T_(.25f, .86f, .25f, .14f); T_(.38f, .46f, .64f, .46f); T_(.38f, .64f, .58f, .64f);
		break;
	case I_TASKS:
		T_(.12f, .55f, .3f, .55f); T_(.3f, .55f, .42f, .24f); T_(.42f, .24f, .56f, .78f); T_(.56f, .78f, .68f, .48f);
		T_(.68f, .48f, .88f, .48f);
		break;
	case I_CALC:
		T_(.18f, .32f, .42f, .32f); T_(.3f, .2f, .3f, .44f); T_(.58f, .32f, .82f, .32f); T_(.2f, .6f, .4f, .8f);
		T_(.4f, .6f, .2f, .8f); T_(.58f, .64f, .82f, .64f); T_(.58f, .77f, .82f, .77f);
		break;
	case I_SNAKE:
		T_(.2f, .28f, .74f, .28f); T_(.74f, .28f, .74f, .5f); T_(.74f, .5f, .28f, .5f); T_(.28f, .5f, .28f, .72f);
		T_(.28f, .72f, .6f, .72f); circle(c, x + .8f * s, y + .72f * s, s * .06f, col);
		break;
	case I_PAINT:
		T_(.8f, .16f, .42f, .56f); circle(c, x + .3f * s, y + .7f * s, s * .13f, col); T_(.18f, .84f, .3f, .74f);
		break;
	case I_CALENDAR:
		T_(.18f, .26f, .82f, .26f); T_(.82f, .26f, .82f, .82f); T_(.82f, .82f, .18f, .82f); T_(.18f, .82f, .18f, .26f);
		T_(.18f, .44f, .82f, .44f); T_(.36f, .14f, .36f, .28f); T_(.64f, .14f, .64f, .28f);
		circle(c, x + .62f * s, y + .63f * s, s * .07f, col);
		break;
	case I_GEAR:
		for (int i = 0; i < 3; i++)
			T_(.16f, .27f + .23f * (float)i, .84f, .27f + .23f * (float)i);
		circle(c, x + .36f * s, y + .27f * s, s * .09f, col), circle(c, x + .64f * s, y + .5f * s, s * .09f, col);
		circle(c, x + .44f * s, y + .73f * s, s * .09f, col);
		break;
	case I_CHAT:
		T_(.16f, .22f, .84f, .22f); T_(.84f, .22f, .84f, .66f); T_(.84f, .66f, .46f, .66f); T_(.46f, .66f, .28f, .84f);
		T_(.28f, .84f, .28f, .66f); T_(.28f, .66f, .16f, .66f); T_(.16f, .66f, .16f, .22f);
		break;
	case I_STUDIO: {  // A star with four points, and a small one.
		for (int k = 0; k < 2; k++) {
			float cx = k ? .77f : .43f, cy = k ? .25f : .56f, r = k ? .15f : .34f, in = r * .2f;
			for (int q = 0; q < 4; q++) {
				float dx = q == 0 ? 1 : q == 2 ? -1 : 0, dy = q == 1 ? 1 : q == 3 ? -1 : 0;
				T_(cx + dx * in - dy * in, cy + dy * in + dx * in, cx + dx * r, cy + dy * r);
				T_(cx + dx * in + dy * in, cy + dy * in - dx * in, cx + dx * r, cy + dy * r);
				T_(cx, cy, cx + dx * r * .6f, cy + dy * r * .6f);
			}
		}
		break;
	}
	case I_GLOBE:
		arc(c, x + .5f * s, y + .5f * s, s * .34f, t, 1, 0, -1, col);
		T_(.16f, .5f, .84f, .5f);
		arc(c, x + .86f * s, y + .5f * s, s * .5f, t, -1, 0, .74f, col), arc(c, x + .14f * s, y + .5f * s, s * .5f, t, 1, 0, .74f, col);
		break;
	case I_SUN:
		circle(c, x + .5f * s, y + .5f * s, s * .18f, col);
		T_(.5f, .1f, .5f, .16f); T_(.5f, .84f, .5f, .9f); T_(.1f, .5f, .16f, .5f); T_(.84f, .5f, .9f, .5f);
		T_(.22f, .22f, .26f, .26f); T_(.74f, .74f, .78f, .78f); T_(.22f, .78f, .26f, .74f); T_(.74f, .26f, .78f, .22f);
		break;
	case I_MOON:
		arc(c, x + .5f * s, y + .5f * s, s * .3f, t, -.7071f, .7071f, -.34f, col);
		arc(c, x + .66f * s, y + .34f * s, s * .25f, t, -.7071f, .7071f, .1f, col);
		break;
	case I_POWER:
		arc(c, x + .5f * s, y + .54f * s, s * .3f, t, 0, 1, -.72f, col);
		T_(.5f, .14f, .5f, .48f);
		break;
	case I_SEARCH:
		arc(c, x + .44f * s, y + .44f * s, s * .25f, t, 1, 0, -1, col);
		T_(.63f, .63f, .84f, .84f);
		break;
	}
#undef T_
}

void app_icon(struct canvas *c, enum icon i, int x, int y, int s)
{
	static const u32 tint[][2] = {{0xFF4A5566, 0xFF1C232E}, {0xFF56B4F5, 0xFF1D6FD1}, {0xFFFFC65C, 0xFFF08A1D}, {0xFF3FD6C2, 0xFF0A8F86},
		{0xFFA3AEBD, 0xFF5F6B7C}, {0xFF8BDB6E, 0xFF379A45}, {0xFFC492F0, 0xFF7C4CC4}, {0xFFFF8A78, 0xFFD63B3B}, {0xFF8A97A8, 0xFF47525F},
		{0xFFF58AC1, 0xFFC03A86}, {0xFF7E9CF7, 0xFF3E55CF}, {0xFF9B8CFF, 0xFF5B35D5}};
	grad(c, x, y, s, s, (float)s * 0.235f, tint[i][0], tint[i][1]);
	rframe(c, x, y, s, s, (float)s * 0.235f, .5f, 0x30FFFFFF);
	icon(c, i, (float)x + (float)s * .15f, (float)y + (float)s * .15f, (float)s * .7f, 0xFFFFFFFF);
}

int app_open(struct app *a, const char *title, int w, int h)
{
	memset(a, 0, sizeof *a);
	a->win = (int)SYS(SYS_WIN_CREATE, w * S, h * S, L(title));
	a->title = title;
	if (a->win < 0) {
		eprint(L("pencere açılamadı: %s\n"), error_text(a->win));
		return 0;
	}
	a->t = THEMES[settings_load().dark];
	u32 *own = malloc((u64)w * (u64)h * 4 * S * S);
	if (!own) {
		eprint("%s\n", L("Bellek yetmedi"));
		return 0;
	}
	a->shared = (u32 *)SYS(SYS_WIN_UPDATE, a->win, 1);
	a->c = canvas_of(own, w, h);
	fill(&a->c, 0, 0, w, h, a->t.bg);
	a->again = 1;
	return 1;
}

void app_show(struct app *a)
{
	// While more keys wait, only some of the pictures in between are shown.
	u64 now = now_us();
	if (now - a->shown < 60000 && SYS(SYS_WIN_UPDATE, a->win, 2) > 0)
		return;
	a->shown = now;
	memcpy(a->shared, a->c.px, (u64)a->c.w * (u64)a->c.h * 4 * S * S);
	SYS(SYS_WIN_UPDATE, a->win);
}

void app_about(struct app *a, const char *path)
{
	if (!path)
		path = "";
	if (!strcmp(a->about, path))
		return;
	strlcpy(a->about, path, sizeof a->about);
	SYS(SYS_WIN_ABOUT, a->win, a->about);
}

int app_size(struct app *a, int w, int h)
{
	if (w < 1 || h < 1 || w > 4096 / S || h > 4096 / S)
		return 0;
	u32 *own = malloc((u64)w * (u64)h * 4 * S * S);
	if (!own || SYS(SYS_WIN_RESIZE, a->win, w * S, h * S) < 0) {
		free(own);
		return 0;
	}
	free(a->c.px);
	a->c = canvas_of(own, w, h);
	return 1;
}

int app_next(struct app *a, int wait_ms)
{
	a->clicked = a->menu = 0;
	a->ev.type = EV_NONE;
	i64 r = SYS(SYS_WIN_EVENT, a->win, &a->ev, a->again ? 0 : wait_ms);
	a->again = 0;
	if (r < 0 || a->closed)
		return 0;
	struct sz_event *e = &a->ev;
	switch (e->type) {
	case EV_RESIZE: {
		app_size(a, e->x, e->y);
		break;
	}
	case EV_THEME:
		a->t = THEMES[e->key & 1];
		lang_set((int)(e->key >> 1 & 1));
		if (a->title)
			SYS(SYS_WIN_TITLE, a->win, L(a->title));
		break;
	case EV_MOVE: case EV_DOWN: case EV_UP: case EV_WHEEL:
		a->mx = e->x, a->my = e->y;
		if (e->type == EV_DOWN && e->key == 1)
			a->menu = 1;
		else if (e->type == EV_DOWN)
			a->down = 1, a->px = e->x, a->py = e->y;
		else if (e->type == EV_UP && e->key != 1)
			a->down = 0, a->clicked = 1;
		break;
	case EV_FOCUS: a->focused = 1; break;
	case EV_BLUR: a->focused = 0; break;
	case EV_CLOSE: return 0;
	}
	return 1;
}

static int in(int px, int py, int x, int y, int w, int h) { return px >= x && py >= y && px < x + w && py < y + h; }

int over(struct app *a, int x, int y, int w, int h) { return in(a->mx, a->my, x, y, w, h); }

int hit(struct app *a, int x, int y, int w, int h)
{
	int r = a->clicked && over(a, x, y, w, h) && in(a->px, a->py, x, y, w, h);
	if (r)
		a->again = 1;
	return r;
}

int button(struct app *a, int x, int y, int w, int h, const char *label, int style)
{
	const struct theme *t = &a->t;
	int o = style != B_OFF && over(a, x, y, w, h), press = o && a->down && in(a->px, a->py, x, y, w, h);
	u32 bg = style == B_MAIN ? t->accent : style == B_FLAT || style == B_OFF ? t->bg : t->panel;
	int font = style == B_MAIN ? F_BOLD : F_UI;
	u32 fg = style == B_MAIN ? t->on_accent : style == B_DANGER ? t->danger : style == B_OFF ? t->muted : t->text;
	if (style != B_FLAT || o)
		rrect(&a->c, x, y, w, h, 8, o && style != B_MAIN ? t->hover : bg);
	if (style != B_MAIN && style != B_FLAT)
		rframe(&a->c, x, y, w, h, 8, 1, t->line);
	if (press || (o && style == B_MAIN))
		rrect(&a->c, x, y, w, h, 8, press ? 0x30000000 : 0x18FFFFFF);
	text(&a->c, font, x + (w - text_w(font, label)) / 2, y + (h - text_h(font)) / 2, label, fg);
	return style != B_OFF && hit(a, x, y, w, h);
}

int button_w(const char *label) { return MAX(80, text_w(F_BOLD, label) + 2 * PAD); }

int button_left(struct app *a, int *x, int y, const char *label, int style)
{
	int w = button_w(label), at = *x;
	*x += w + GAP;
	return button(a, at, y, w, CTL, label, style);
}

int button_right(struct app *a, int *x, int y, const char *label, int style)
{
	int w = button_w(label), at = *x - w;
	*x = at - GAP;
	return button(a, at, y, w, CTL, label, style);
}

int footer(struct app *a)
{
	fill(&a->c, 0, a->c.h - FOOT, a->c.w, 1, a->t.line);
	return a->c.h - FOOT + (FOOT - CTL) / 2;
}

#define MENU_W 232
#define MENU_LINE 9  // The height of a line between groups.

void menu_open(struct app *a, struct menu *m, int x, int y) { *m = (struct menu){1, x, y, -1, 0, 0, 0}, a->again = 1; }

void menu_begin(struct app *a, struct menu *m)
{
	if (!m->open)
		return;
	m->mx = a->mx, m->my = a->my, m->clicked = a->clicked;
	a->mx = a->my = -1, a->clicked = 0;
}

int menu_end(struct app *a, struct menu *m, const struct choice *list, int n)
{
	if (m->open < 2) {  // It opened in this pass, so the click is not one in the menu.
		m->open *= 2;
		return 0;
	}
	const struct theme *t = &a->t;
	int h = 8, chosen = 0, y, step = 0;
	a->mx = m->mx, a->my = m->my, a->clicked = m->clicked;
	for (int i = 0; i < n; i++)
		h += list[i].label ? LINE : MENU_LINE;
	int x = MAX(4, MIN(m->x, a->c.w - MENU_W - 4));
	y = MAX(4, MIN(m->y, a->c.h - h - 4));
	if (a->ev.type == EV_KEY) {
		step = a->ev.key == 108 ? 1 : a->ev.key == 103 ? -1 : 0;
		if (a->ev.key == 1)
			m->open = 0;
	}
	for (int i = m->at + step, left = n; step && left--; i += step) {
		i = (i + n) % n;
		if (list[i].label && list[i].style != B_OFF) {
			m->at = i;
			break;
		}
	}
	shadow(&a->c, x, y, MENU_W, h, 12, 20, 70);
	rrect(&a->c, x, y, MENU_W, h, 12, t->bg);
	rframe(&a->c, x, y, MENU_W, h, 12, 1, t->line);
	int inside = over(a, x, y, MENU_W, h);
	y += 4;
	for (int i = 0; i < n; i++) {
		const struct choice *it = &list[i];
		if (!it->label) {
			fill(&a->c, x + PAD, y + MENU_LINE / 2, MENU_W - 2 * PAD, 1, t->line);
			y += MENU_LINE;
			continue;
		}
		int on = over(a, x + 4, y, MENU_W - 8, LINE);
		if (on && a->ev.type == EV_MOVE)
			m->at = i;
		if (it->style != B_OFF) {
			if (m->at == i)
				rrect(&a->c, x + 4, y, MENU_W - 8, LINE, 8, t->hover);
			if ((on && a->clicked) || (m->at == i && a->ev.type == EV_KEY && a->ev.ch == '\n'))
				chosen = it->id;
		}
		text(&a->c, F_UI, x + PAD, y + (LINE - text_h(F_UI)) / 2, L(it->label), it->style == B_OFF ? t->muted : it->style == B_DANGER ? t->danger : t->text);
		if (it->key)
			text(&a->c, F_SMALL, x + MENU_W - PAD - text_w(F_SMALL, L(it->key)), y + (LINE - text_h(F_SMALL)) / 2, L(it->key), t->muted);
		y += LINE;
	}
	if (chosen || (!inside && a->ev.type == EV_DOWN))
		m->open = 0, a->again = 1;
	a->clicked = 0;
	return chosen;
}

enum { K_BACK = 14, K_DEL = 111, K_LEFT = 105, K_RIGHT = 106, K_HOME = 102, K_END = 107, K_A = 30, K_V = 47, K_C = 46 };

int field_key(struct field *f, const struct sz_event *e)
{
	if (e->type != EV_KEY)
		return 0;
	int n = (int)strlen(f->s);
	if (e->mods & MOD_CTRL) {
		char b[128];
		if (e->key == K_C)
			SYS(SYS_CLIP_SET, f->s, n);
		if (e->key != K_V)
			return 0;
		i64 k = SYS(SYS_CLIP_GET, b, sizeof b);
		for (int i = 0; i < k; i++)
			if ((u8)b[i] < 32)
				k = i;
		if (k <= 0 || n + k >= (int)sizeof f->s)
			return 0;
		memmove(f->s + f->at + k, f->s + f->at, (u64)(n - f->at + 1));
		memcpy(f->s + f->at, b, (u64)k);
		f->at += (int)k;
		return 1;
	}
	switch (e->key) {
	case K_LEFT: f->at = utf8_back(f->s, f->at); return 0;
	case K_RIGHT: f->at = utf8_forward(f->s, f->at); return 0;
	case K_HOME: f->at = 0; return 0;
	case K_END: f->at = n; return 0;
	case K_BACK: case K_DEL: {
		int from = e->key == K_BACK ? utf8_back(f->s, f->at) : f->at;
		int to = e->key == K_BACK ? f->at : utf8_forward(f->s, f->at);
		memmove(f->s + from, f->s + to, (u64)(n - to + 1));
		f->at = from;
		return from != to;
	}
	}
	char b[4];
	int k = e->ch >= 32 ? utf8_put(b, e->ch) : 0;
	if (!k || n + k >= (int)sizeof f->s)
		return 0;
	memmove(f->s + f->at + k, f->s + f->at, (u64)(n - f->at + 1));
	memcpy(f->s + f->at, b, (u64)k);
	f->at += k;
	return 1;
}

void field_draw(struct canvas *c, const struct theme *t, const struct field *f, int x, int y, int w, int h,
		const char *hint, int focused)
{
	rrect(c, x, y, w, h, 8, t->field);
	rframe(c, x, y, w, h, 8, focused ? 1.6f : 1, focused ? t->accent : t->line);
	struct canvas in = clip(*c, x + 12, y, w - 24, h);
	int ty = y + (h - text_h(F_UI)) / 2, caret = text_wn(F_UI, f->s, f->at), shift = MAX(0, caret - (w - 28));
	if (!f->s[0])
		text(&in, F_UI, x + 15, ty, hint, t->muted);  // Beside the caret.
	text(&in, F_UI, x + 12 - shift, ty, f->s, t->text);
	if (focused)
		fill(&in, x + 12 + caret - shift, ty, 1, text_h(F_UI), t->accent);
}
