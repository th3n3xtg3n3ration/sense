#include "gfx.h"

asm(".section .rodata\n.balign 16\nfonts_bin: .incbin \"assets/fonts.bin\"\n.text\n");
extern const u8 fonts_bin[];

struct fhead { short ascent, height; u32 first, count; };
struct glyph { u32 cp; short x, y; u8 w, h; u16 adv; u32 off; };

const struct theme THEMES[2] = {
	{0xFFF7F9FB, 0xFFEBF0F4, 0xFF17212E, 0xFF5D6C7C, 0xFF0B7F75, 0xFFFFFFFF, 0xFFD5DDE4, 0xFFFFFFFF, 0xFFDDE6EB, 0xFFC0392B},
	{0xFF151D28, 0xFF1D2734, 0xFFE7EDF3, 0xFF93A2B2, 0xFF35C4B5, 0xFF0B1A1E, 0xFF2D3A49, 0xFF101720, 0xFF283545, 0xFFE8695C},
};

struct canvas canvas_of(u32 *px, int w, int h) { return (struct canvas){px, w, h, w, 0, 0, w, h}; }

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
	u32 d = *p, ia = 255 - a;
	u32 rb = ((color & 0xFF00FF) * a + (d & 0xFF00FF) * ia + 0x800080) >> 8 & 0xFF00FF;
	u32 g = ((color & 0xFF00) * a + (d & 0xFF00) * ia + 0x8000) >> 8 & 0xFF00;
	*p = 0xFF000000 | rb | g;
}

void fill(struct canvas *c, int x, int y, int w, int h, u32 color)
{
	int x0 = MAX(x, c->x0), x1 = MIN(x + w, c->x1), y1 = MIN(y + h, c->y1);
	for (int j = MAX(y, c->y0); j < y1; j++) {
		u32 *p = c->px + j * c->stride;
		if (color >> 24 == 255)
			for (int i = x0; i < x1; i++)
				p[i] = color;
		else
			for (int i = x0; i < x1; i++)
				blend(p + i, color, 255);
	}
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

void rrect(struct canvas *c, int x, int y, int w, int h, float r, u32 color)
{
	int R = (int)r + 1;
	r = MIN(r, (float)MIN(w, h) / 2);
	fill(c, x, y + R, w, h - 2 * R, color);
	fill(c, x + R, y, w - 2 * R, MIN(R, h), color);
	if (h > R)
		fill(c, x + R, MAX(y + h - R, y + R), w - 2 * R, MIN(R, h - R), color);
	for (int j = MAX(y, c->y0); j < MIN(y + h, c->y1); j++) {
		if (j - y >= R && y + h - 1 - j >= R)
			continue;
		for (int k = 0; k < 2; k++) {
			int from = k ? MAX(x + w - R, x + R) : x, to = k ? x + w : MIN(x + R, x + w);
			for (int i = MAX(from, c->x0); i < MIN(to, c->x1); i++) {
				float d = box((float)i + 0.5f - (float)x - (float)w / 2, (float)j + 0.5f - (float)y - (float)h / 2,
					      (float)w / 2, (float)h / 2, r);
				u32 a = cover(d);
				if (a)
					blend(c->px + j * c->stride + i, color, a);
			}
		}
	}
}

void rframe(struct canvas *c, int x, int y, int w, int h, float r, float t, u32 color)
{
	int R = (int)MAX(r, t) + 1;
	for (int j = MAX(y, c->y0); j < MIN(y + h, c->y1); j++) {
		int mid = j - y >= R && y + h - 1 - j >= R;
		for (int i = MAX(x, c->x0); i < MIN(x + w, c->x1); i++) {
			if (mid && i - x >= R && x + w - 1 - i >= R)
				i = x + w - R;
			float d = box((float)i + 0.5f - (float)x - (float)w / 2, (float)j + 0.5f - (float)y - (float)h / 2,
				      (float)w / 2, (float)h / 2, r);
			u32 a = cover(fabs_(d + t / 2) - t / 2);
			if (a)
				blend(c->px + j * c->stride + i, color, a);
		}
	}
}

#define AREA(ax, ay, bx, by) \
	for (int j = MAX((int)(ay), c->y0); j < MIN((int)(by) + 1, c->y1); j++) \
		for (int i = MAX((int)(ax), c->x0); i < MIN((int)(bx) + 1, c->x1); i++)

void line(struct canvas *c, float ax, float ay, float bx, float by, float t, u32 color)
{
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

// The mark of Sezgi: an S made of two arcs that hold a spark each. The same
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

static const struct fhead *font_of(int f) { return (const struct fhead *)(fonts_bin + 12) + f; }

static const struct glyph *find(int f, u32 cp)
{
	const struct fhead *h = font_of(f);
	const struct glyph *g = (const struct glyph *)(fonts_bin + ((const u32 *)fonts_bin)[1]) + h->first;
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

int textn(struct canvas *c, int font, int x, int y, const char *s, int bytes, u32 color)
{
	const u8 *bits = fonts_bin + ((const u32 *)fonts_bin)[2];
	const char *end = s + bytes;
	int pen = x * 64;
	for (int cp; s < end && (cp = utf8_next(&s));) {
		const struct glyph *g = find(font, (u32)cp);
		int gx = (pen + 32) / 64 + g->x, gy = y + g->y;
		if (gx < c->x1 && gx + g->w > c->x0)
			for (int j = MAX(0, c->y0 - gy); j < g->h && gy + j < c->y1; j++) {
				const u8 *b = bits + g->off + j * g->w;
				u32 *p = c->px + (gy + j) * c->stride + gx;
				for (int i = MAX(0, c->x0 - gx); i < g->w && gx + i < c->x1; i++)
					if (b[i])
						blend(p + i, color, b[i]);
			}
		pen += g->adv;
	}
	return (pen + 32) / 64;
}

int text(struct canvas *c, int font, int x, int y, const char *s, u32 color)
{
	return textn(c, font, x, y, s, (int)strlen(s), color);
}

int text_wn(int font, const char *s, int bytes)
{
	const char *end = s + bytes;
	int w = 32;
	for (int cp; s < end && (cp = utf8_next(&s));)
		w += find(font, (u32)cp)->adv;
	return w / 64;
}

int text_w(int font, const char *s) { return text_wn(font, s, (int)strlen(s)); }
int text_h(int font) { return font_of(font)->height; }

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
#define S_(ax, ay, bx, by) line(c, x + (ax) * s, y + (ay) * s, x + (bx) * s, y + (by) * s, t, col)
	float t = MAX(1.4f, s * 0.08f);
	switch (k) {
	case I_TERMINAL:
		S_(.22f, .3f, .44f, .5f); S_(.44f, .5f, .22f, .7f); S_(.54f, .72f, .8f, .72f);
		break;
	case I_FILES: case I_FOLDER:
		S_(.14f, .24f, .4f, .24f); S_(.4f, .24f, .5f, .35f); S_(.5f, .35f, .86f, .35f); S_(.86f, .35f, .86f, .78f);
		S_(.86f, .78f, .14f, .78f); S_(.14f, .78f, .14f, .24f);
		break;
	case I_NOTE: case I_FILE:
		S_(.25f, .14f, .6f, .14f); S_(.6f, .14f, .77f, .31f); S_(.77f, .31f, .77f, .86f); S_(.77f, .86f, .25f, .86f);
		S_(.25f, .86f, .25f, .14f); S_(.38f, .46f, .64f, .46f); S_(.38f, .64f, .58f, .64f);
		break;
	case I_TASKS:
		S_(.12f, .55f, .3f, .55f); S_(.3f, .55f, .42f, .24f); S_(.42f, .24f, .56f, .78f); S_(.56f, .78f, .68f, .48f);
		S_(.68f, .48f, .88f, .48f);
		break;
	case I_CALC:
		S_(.18f, .32f, .42f, .32f); S_(.3f, .2f, .3f, .44f); S_(.58f, .32f, .82f, .32f); S_(.2f, .6f, .4f, .8f);
		S_(.4f, .6f, .2f, .8f); S_(.58f, .64f, .82f, .64f); S_(.58f, .77f, .82f, .77f);
		break;
	case I_SNAKE:
		S_(.2f, .28f, .74f, .28f); S_(.74f, .28f, .74f, .5f); S_(.74f, .5f, .28f, .5f); S_(.28f, .5f, .28f, .72f);
		S_(.28f, .72f, .6f, .72f); circle(c, x + .8f * s, y + .72f * s, s * .06f, col);
		break;
	case I_PAINT:
		S_(.8f, .16f, .42f, .56f); circle(c, x + .3f * s, y + .7f * s, s * .13f, col); S_(.18f, .84f, .3f, .74f);
		break;
	case I_CALENDAR:
		S_(.18f, .26f, .82f, .26f); S_(.82f, .26f, .82f, .82f); S_(.82f, .82f, .18f, .82f); S_(.18f, .82f, .18f, .26f);
		S_(.18f, .44f, .82f, .44f); S_(.36f, .14f, .36f, .28f); S_(.64f, .14f, .64f, .28f);
		circle(c, x + .62f * s, y + .63f * s, s * .07f, col);
		break;
	case I_GEAR:
		for (int i = 0; i < 3; i++)
			S_(.16f, .27f + .23f * (float)i, .84f, .27f + .23f * (float)i);
		circle(c, x + .36f * s, y + .27f * s, s * .09f, col), circle(c, x + .64f * s, y + .5f * s, s * .09f, col);
		circle(c, x + .44f * s, y + .73f * s, s * .09f, col);
		break;
	case I_CHAT:
		S_(.16f, .22f, .84f, .22f); S_(.84f, .22f, .84f, .66f); S_(.84f, .66f, .46f, .66f); S_(.46f, .66f, .28f, .84f);
		S_(.28f, .84f, .28f, .66f); S_(.28f, .66f, .16f, .66f); S_(.16f, .66f, .16f, .22f);
		break;
	case I_GLOBE:
		arc(c, x + .5f * s, y + .5f * s, s * .34f, t, 1, 0, -1, col);
		S_(.16f, .5f, .84f, .5f);
		arc(c, x + .86f * s, y + .5f * s, s * .5f, t, -1, 0, .74f, col), arc(c, x + .14f * s, y + .5f * s, s * .5f, t, 1, 0, .74f, col);
		break;
	case I_SUN:
		circle(c, x + .5f * s, y + .5f * s, s * .18f, col);
		S_(.5f, .1f, .5f, .16f); S_(.5f, .84f, .5f, .9f); S_(.1f, .5f, .16f, .5f); S_(.84f, .5f, .9f, .5f);
		S_(.22f, .22f, .26f, .26f); S_(.74f, .74f, .78f, .78f); S_(.22f, .78f, .26f, .74f); S_(.74f, .26f, .78f, .22f);
		break;
	case I_MOON:
		arc(c, x + .5f * s, y + .5f * s, s * .3f, t, -.7071f, .7071f, -.34f, col);
		arc(c, x + .66f * s, y + .34f * s, s * .25f, t, -.7071f, .7071f, .1f, col);
		break;
	case I_POWER:
		arc(c, x + .5f * s, y + .54f * s, s * .3f, t, 0, 1, -.72f, col);
		S_(.5f, .14f, .5f, .48f);
		break;
	case I_SEARCH:
		arc(c, x + .44f * s, y + .44f * s, s * .25f, t, 1, 0, -1, col);
		S_(.63f, .63f, .84f, .84f);
		break;
	}
#undef S_
}

void app_icon(struct canvas *c, enum icon i, int x, int y, int s)
{
	static const u32 tint[] = {0xFF22303F, 0xFF2F7BBF, 0xFFD98E2B, 0xFF0E8F83, 0xFF6B7A8A, 0xFF4E9A4A, 0xFF8A5BB5, 0xFFC4524A, 0xFF4A5868, 0xFFB8478A, 0xFF3B62C4};
	rrect(c, x, y, s, s, (float)s * 0.24f, tint[i]);
	icon(c, i, (float)x + (float)s * .14f, (float)y + (float)s * .14f, (float)s * .72f, 0xFFFFFFFF);
}

int app_open(struct app *a, const char *title, int w, int h)
{
	memset(a, 0, sizeof *a);
	a->win = (int)SYS(SYS_WIN_CREATE, w, h, L(title));
	a->title = title;
	if (a->win < 0) {
		eprint(L("pencere açılamadı: %s\n"), error_text(a->win));
		return 0;
	}
	a->t = THEMES[settings_load().dark];
	u32 *own = malloc((u64)w * (u64)h * 4);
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
	memcpy(a->shared, a->c.px, (u64)a->c.w * (u64)a->c.h * 4);
	SYS(SYS_WIN_UPDATE, a->win);
}

int app_next(struct app *a, int wait_ms)
{
	a->clicked = 0;
	a->ev.type = EV_NONE;
	i64 r = SYS(SYS_WIN_EVENT, a->win, &a->ev, a->again ? 0 : wait_ms);
	a->again = 0;
	if (r < 0 || a->closed)
		return 0;
	struct sz_event *e = &a->ev;
	switch (e->type) {
	case EV_RESIZE: {
		if (e->x < 1 || e->y < 1 || e->x > 4096 || e->y > 4096)
			break;
		u32 *own = malloc((u64)e->x * (u64)e->y * 4);
		if (own && SYS(SYS_WIN_RESIZE, a->win, e->x, e->y) >= 0) {
			free(a->c.px);
			a->c = canvas_of(own, e->x, e->y);
		} else {
			free(own);
		}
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
		if (e->type == EV_DOWN)
			a->down = 1, a->px = e->x, a->py = e->y;
		else if (e->type == EV_UP)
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
	u32 bg = style == B_MAIN ? t->accent : style == B_FLAT ? t->bg : t->panel;
	u32 fg = style == B_MAIN ? t->on_accent : style == B_DANGER ? t->danger : style == B_OFF ? t->muted : t->text;
	if (style != B_FLAT || o)
		rrect(&a->c, x, y, w, h, 7, o && style != B_MAIN ? t->hover : bg);
	if (style != B_MAIN && style != B_FLAT)
		rframe(&a->c, x, y, w, h, 7, 1, t->line);
	if (press || (o && style == B_MAIN))
		rrect(&a->c, x, y, w, h, 7, press ? 0x30000000 : 0x18FFFFFF);
	text(&a->c, F_UI, x + (w - text_w(F_UI, label)) / 2, y + (h - text_h(F_UI)) / 2, label, fg);
	return style != B_OFF && hit(a, x, y, w, h);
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
	rrect(c, x, y, w, h, 7, t->field);
	rframe(c, x, y, w, h, 7, focused ? 1.6f : 1, focused ? t->accent : t->line);
	struct canvas in = clip(*c, x + 10, y, w - 20, h);
	int ty = y + (h - text_h(F_UI)) / 2, caret = text_wn(F_UI, f->s, f->at), shift = MAX(0, caret - (w - 24));
	if (!f->s[0])
		text(&in, F_UI, x + 12, ty, hint, t->muted);
	text(&in, F_UI, x + 10 - shift, ty, f->s, t->text);
	if (focused)
		fill(&in, x + 10 + caret - shift, ty, 1, text_h(F_UI), t->accent);
}
