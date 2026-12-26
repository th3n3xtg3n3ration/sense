// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Runs a small program in JavaScript in a window of its own. It has no rights
// but the one file that it was opened with, so an app that a language model has
// written, or a stranger, can do nothing but draw and keep its own data there.
// To whoever started it, it tells how it went: "OK", or
// "LOOK: " and what is wrong with the picture, or the error that ended it.
#include "tone.h"
#include "gfx.h"
#include "js.h"

#define DATA "\n//data: "
static struct app a;
static struct js *j;
static char path[PATH_MAX], error[400];
static char *source, *data;   // The text of the program, and what it has saved.
static int changed;
static int trying;               // While the program is tried out, nothing is drawn or saved.
static u32 luck = 1;
static int chance(int n) { return (int)((luck = luck * 1103515245 + 12345) >> 16) % n; }
static u64 saved_at;

static struct { char name[32]; struct field f; } inputs[8];
static int ninputs, chosen = -1;
static struct { u32 key; char name[16]; } held[8];

static const struct { const char *name; u32 rgb; } COLORS[] = {
	{"white", 0xFFFFFF}, {"black", 0x000000}, {"red", 0xE5484D}, {"green", 0x30A46C}, {"blue", 0x3B82F6}, {"yellow", 0xF5D90A},
	{"orange", 0xF76B15}, {"purple", 0x8E4EC6}, {"pink", 0xE93D82}, {"gray", 0x8B8D98}, {"grey", 0x8B8D98}, {"brown", 0xAD7F58},
	{"cyan", 0x00A2C7}, {"teal", 0x12A594}, {"lime", 0xBDEE63}, {"gold", 0xF2B41C}, {"navy", 0x1C2B4A}, {"silver", 0xC0C4CC},
	{"lightgray", 0xD9DBE0}, {"darkgray", 0x4A4D55}, {"lightblue", 0x9ED0FF}, {"darkblue", 0x1B3A8A}, {"lightgreen", 0xA8E6B4}, {"darkgreen", 0x1C6B45},
};

static double part(const char **s)
{
	double v = 0, f = 1;
	while (**s && **s != ')' && (**s < '0' || **s > '9'))
		++*s;
	for (; **s >= '0' && **s <= '9'; ++*s)
		v = v * 10 + **s - '0';
	if (**s == '.')
		for (++*s; **s >= '0' && **s <= '9'; ++*s)
			v += (**s - '0') * (f /= 10);
	return v;
}

static double tone(double n, double h, double s, double l)
{
	double k = n + h / 30, m = s * (l < 1 - l ? l : 1 - l);
	k -= 12 * (int)(k / 12);
	double t = k - 3 < 9 - k ? k - 3 : 9 - k;
	return l - m * MAX(-1, MIN(1, t));
}

static u32 byte(double v) { return v <= 0 ? 0 : v >= 255 ? 255 : (u32)(v + .5); }

// "#1a2b3c", "#abc", "rgb(1, 2, 3)", "hsl(200, 80%, 50%)" or a name.
static u32 color_of(const char *s)
{
	u32 v = 0;
	int n = 0;
	if (*s == '#') {
		for (s++; *s && n < 8; s++, n++) {
			int c = *s | 32;
			v = v << 4 | (u32)(c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 0);
		}
		if (n == 3)
			v = (v >> 8 & 15) * 0x110000 | (v >> 4 & 15) * 0x1100 | (v & 15) * 0x11;
		return n == 8 ? v >> 8 | v << 24 : 0xFF000000 | v;
	}
	if (!strncmp(s, "rgb", 3) || !strncmp(s, "hsl", 3)) {
		int hsl = *s == 'h';
		double x = part(&s), y = part(&s), z = part(&s);
		while (*s == '%' || *s == ' ')
			s++;
		double alpha = *s == ',' || *s == '/' ? part(&s) : 1;
		if (hsl) {
			double l = MIN(z, 100) / 100, q = MIN(y, 100) / 100;
			x -= 360 * (int)(x / 360);
			y = tone(8, x, q, l) * 255, z = tone(4, x, q, l) * 255, x = tone(0, x, q, l) * 255;
		}
		return byte(alpha * 255) << 24 | byte(x) << 16 | byte(y) << 8 | byte(z);
	}
	for (int i = 0; i < LEN(COLORS); i++)
		if (!strcmp(COLORS[i].name, s))
			return 0xFF000000 | COLORS[i].rgb;
	return !strcmp(s, "transparent") ? 0 : a.t.text;
}

// Looks at one picture as a person would: what is cut off, covered or cannot be
// read. Whoever wrote the program hears of it.
static struct box { int x, y, w, h, text, top; char s[28]; } boxes[160];
static int nboxes, looking, nflaws, farx, fary;  // How far to the right and down the picture goes.
static char flaws[360];
static void flaw(const char *f, const struct box *b, const char *other)
{
	char t[180];
	fmt(t, sizeof t, f, b->s, b->x, b->top, other);
	if (nflaws < 4 && strlen(flaws) + strlen(t) + 3 < sizeof flaws && !strstr(flaws, t))
		strlcpy(flaws + strlen(flaws), nflaws++ ? "; " : "", 3), strlcpy(flaws + strlen(flaws), t, sizeof t);
}
static int shared(const struct box *a_, const struct box *b)  // How many dots lie in both.
{
	int w = MIN(a_->x + a_->w, b->x + b->w) - MAX(a_->x, b->x), h = MIN(a_->y + a_->h, b->y + b->h) - MAX(a_->y, b->y);
	return w > 0 && h > 0 ? w * h : 0;
}
// Where the controls of this picture are, so that a row of buttons can find a free place.
static struct { short x, y, w, h; } taken[200];
static int ntaken, wanted;
static void take(int x, int y, int w, int h)
{
	if (ntaken < LEN(taken) && !trying && x < 5000 && y < 5000 && x > -5000 && y > -5000 && w < 5000 && h < 5000)
		taken[ntaken].x = (short)x, taken[ntaken].y = (short)y, taken[ntaken].w = (short)w, taken[ntaken++].h = (short)h;
}
static void reach(int x, int y, int w, int h)
{
	if (looking && x >= 0 && y >= 0 && x < a.c.w && w < 1200 && h < 640)
		farx = MAX(farx, x + w), fary = MAX(fary, y + h);
}
static void covers(int x, int y, int w, int h, u32 c)  // A shape hides the texts that were there before.
{
	struct box b = {x, y, w, h, 0, y, ""};
	reach(x, y, w, h);
	for (int i = 0; looking && c >> 24 > 0xC0 && i < nboxes; i++)
		if (boxes[i].text && shared(&boxes[i], &b) * 10 > boxes[i].w * boxes[i].h * 3)
			flaw("\"%s\" at (%d, %d) is covered by a shape that is drawn after it", &boxes[i], "");
}
static void look(int x, int y, int w, int h, const char *s, int is_text)
{
	if (!looking || !*s || nboxes == LEN(boxes))
		return;
	struct box *b = &boxes[nboxes];
	reach(x, y, w, h);
	*b = (struct box){x, y, w, h, is_text, is_text ? y - h / 4 : y, ""};  // Of a text it is the middle part.
	strlcpy(b->s, s, sizeof b->s);
	for (int n = (int)strlen(b->s); n && strlen(s) >= sizeof b->s && (b->s[n - 1] & 0x80); n--)
		b->s[n - 1] = 0;  // No half of a letter.
	if (x < -3 || x + w > a.c.w + 3)
		flaw("\"%s\" at (%d, %d) is cut off at the side of the window", b, "");
	else if (y < -5 || y + h > a.c.h + 5)
		flaw("\"%s\" at (%d, %d) is cut off at the top or bottom of the window", b, "");
	for (int i = 0; i < nboxes; i++)
		if (strcmp(boxes[i].s, b->s) && shared(&boxes[i], b) * 100 > MIN(boxes[i].w * boxes[i].h, w * h) * 18)
			flaw("\"%s\" at (%d, %d) is on top of \"%s\"", b, boxes[i].s);
	nboxes++;
}
// A text that is another one in each picture, by chance, only flickers.
static struct { u32 sum; int changes; } texts[40];
static int ntexts, chances, watching;
static void watch(const char *s, int x, int y)
{
	u32 sum = 2166136261u;
	for (const char *p = s; *p; p++)
		sum = (sum ^ (u8)*p) * 16777619u;
	if (!watching || ntexts == LEN(texts))
		return;
	texts[ntexts].changes += texts[ntexts].sum != sum;
	texts[ntexts++].sum = sum;
	if (watching == 5 && chances >= 5 && texts[ntexts - 1].changes >= 4) {
		struct box b = {x, y, 0, 0, 1, y, ""};
		strlcpy(b.s, s, 20);
		flaw("\"%s\" at (%d, %d) flickers: draw() takes a new random value for it 30 times a second. Take it once, in the button or tap, and keep it in a variable", &b, "");
	}
}
static int bright(u32 c) { return (int)((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10; }

#define HOST(name) static struct val h_##name(struct js *J, struct val self, struct val *v, int n)
#define NONE ((struct val){.t = V_UNDEF})
#define ARG(i) ((i) < n ? v[i] : NONE)
static double num(struct val *v, int n, int i, double other)
{
	double d = i < n && v[i].t != V_UNDEF ? js_to_num(j, v[i]) : other;
	return d != d ? other : d > 1e6 ? 1e6 : d < -1e6 ? -1e6 : d;
}
static u32 color(struct val *v, int n, int i, u32 other) { return i < n && v[i].t == V_STR ? color_of(js_to_str(j, v[i])) : other; }
#define X(i) num(v, n, i, 0)
#define I(i) ((int)num(v, n, i, 0))

HOST(app)
{
	(void)J, (void)self;
	SYS(SYS_WIN_TITLE, a.win, js_to_str(j, ARG(0)));
	return NONE;
}
HOST(clear) { (void)J, (void)self; if (!trying) fill(&a.c, 0, 0, a.c.w, a.c.h, color(v, n, 0, a.t.bg)); return NONE; }
HOST(rect)
{
	(void)J, (void)self;
	int x = I(0), y = I(1), w = I(2), h = I(3);
	double r = num(v, n, 5, 0), most = MIN(w, h) / 2.0;
	if (w > 0 && h > 0 && !trying) {
		covers(x, y, w, h, color(v, n, 4, a.t.accent));
		if (r > 0)
			rrect(&a.c, x, y, w, h, (float)MIN(r, most), color(v, n, 4, a.t.accent));
		else
			fill(&a.c, x, y, w, h, color(v, n, 4, a.t.accent));
	}
	return NONE;
}
HOST(circle)
{
	(void)J, (void)self;
	double r = X(2);
	if (trying && r > a.c.w * 2 && !strstr(flaws, "a circle")) {
		struct box b = {(int)X(0), (int)X(1), 0, 0, 0, (int)X(1), "a circle"};
		flaw("%s at (%d, %d) grows until it fills the window: work out its size from the time in each draw, do not add to it", &b, "");
	}
	if (trying)
		return NONE;
	int in = (int)(r * .8);
	covers((int)X(0) - in, (int)X(1) - in, in * 2, in * 2, color(v, n, 3, a.t.accent));
	if (r > 0 && r < 4000)
		circle(&a.c, (float)X(0), (float)X(1), (float)r, color(v, n, 3, a.t.accent));
	return NONE;
}
HOST(line)
{
	(void)J, (void)self;
	double x0 = X(0), y0 = X(1), x1 = X(2), y1 = X(3), t = trying ? 0 : num(v, n, 5, 2);
	if (MIN(x0, x1) < 5000 && MAX(x0, x1) > -1000 && t > 0 && t < 500 && x0 > -9000 && x1 > -9000 && x0 < 9000 && x1 < 9000 &&
	    y0 > -9000 && y1 > -9000 && y0 < 9000 && y1 < 9000)
		line(&a.c, (float)x0, (float)y0, (float)x1, (float)y1, (float)t, color(v, n, 4, a.t.text));
	return NONE;
}

static int font_for(double size)  // The nearest one that there is.
{
	static const int F[] = {F_SMALL, F_UI, F_TITLE, F_BIG};
	int best = F_UI;
	double off = 1e9;
	for (int i = 0; i < LEN(F); i++) {
		double d = text_h(F[i]) - size * 1.2;
		d = d < 0 ? -d : d;
		if (d < off)
			off = d, best = F[i];
	}
	return best;
}
HOST(text)
{
	(void)J, (void)self;
	const char *s = js_to_str(j, ARG(0));
	int f = font_for(num(v, n, 3, 14)), w = text_w(f, s), x = I(1);
	if (trying)
		return js_num(w);
	const char *how = n > 5 && v[5].t == V_STR ? js_to_str(j, v[5]) : "";
	int at = I(1), inside = at >= 0 && at <= a.c.w;
	int by = !strcmp(how, "center") ? 2 : !strcmp(how, "right") ? 1 : 0;
	// A text that is too wide becomes smaller, and one that stands by its middle
	// or its end moves back into the window.
	while (inside && f != F_SMALL && (by ? w > a.c.w - 16 : at + w > a.c.w - 4))
		f = f == F_BIG ? F_TITLE : f == F_TITLE ? F_UI : F_SMALL, w = text_w(f, s);
	x = by ? at - w / (by == 2 ? 2 : 1) : at;
	if (inside && by && w <= a.c.w - 16)
		x = MAX(8, MIN(x, a.c.w - 8 - w));
	int y = I(2), h = text_h(f);
	watch(s, x, y);
	u32 ink = color(v, n, 4, a.t.text);
	if (looking && *s && ink >> 24 > 0x40) {
		look(x, y + h / 6, w, h / 6 * 4, s, 1);
	}
	int cx = MIN(MAX(x + w / 2, 0), a.c.w - 1), cy = MIN(MAX(y + h / 2, 0), a.c.h - 1);
	int behind = bright(a.c.px[cy * S * a.c.stride + cx * S]), off = bright(ink) - behind;
	if (off < 28 && off > -28 && ink >> 24 > 0x40)  // Nobody could read that.
		ink = behind > 128 ? 0xFF16181D : 0xFFFFFFFF;
	text(&a.c, f, x, y, s, ink);
	return js_num(w);
}
// A shape in the color of what is behind it cannot be seen, so it gets a little lighter or darker.
static u32 apart_from(int x, int y, u32 c)
{
	if (x < 0 || y < 0 || x >= a.c.w || y >= a.c.h || c >> 24 < 0xC0)
		return c;
	u32 b = a.c.px[y * S * a.c.stride + x * S], out = 0xFF000000;
	for (int k = 0; k < 24; k += 8) {
		int d = (int)(c >> k & 255) - (int)(b >> k & 255);
		if (d > 10 || d < -10)
			return c;
	}
	for (int k = 0; k < 24; k += 8)
		out |= (bright(c) > 150 ? (c >> k & 255) * 82 / 100 : 255 - (255 - (c >> k & 255)) * 82 / 100) << k;
	return out;
}

HOST(box)  // A shape with a text in its middle, so that nobody has to work out where that is.
{
	(void)J, (void)self;
	const char *s = js_to_str(j, ARG(0));
	int x = I(1), y = I(2), w = I(3), h = I(4), f = font_for(num(v, n, 7, MAX(14, MIN(40, h * .4))));
	float r = (float)MIN(14, MIN(w, h) / 2);
	u32 c = trying ? 0 : apart_from(x + w / 2, y + h / 2, color(v, n, 5, a.t.panel)), ink = color(v, n, 6, bright(c) > 150 ? 0xFF16181D : 0xFFFFFFFF);
	if (w < 1 || h < 1 || trying)
		return NONE;
	take(x, y, w, h);
	watch(s, x, y), covers(x, y, w, h, c), look(x, y, w, h, s, 0);
	rrect(&a.c, x, y, w, h, r, c);
	while (f != F_SMALL && text_w(f, s) > w - 8)
		f = f == F_BIG ? F_TITLE : f == F_TITLE ? F_UI : F_SMALL;
	struct canvas in = clip(a.c, x, y, w, h);
	text(&in, f, x + (w - text_w(f, s)) / 2, y + (h - text_h(f)) / 2, s, ink);
	return NONE;
}
HOST(place)  // The first free place for a row of buttons, from y down.
{
	(void)J, (void)self;
	int y = I(0), top = y;
	for (int again = !trying; again;) {
		again = 0;
		for (int i = 0; i < ntaken; i++)
			if (taken[i].y < y + 44 && taken[i].y + taken[i].h > y && taken[i].x < a.c.w - 20 && taken[i].x + taken[i].w > 20)
				y = taken[i].y + taken[i].h + 10, again = 1;
	}
	y = y < 600 ? y : top;
	wanted = MAX(wanted, y + 44);
	return js_num(y);
}
HOST(textWidth) { (void)J, (void)self; return js_num(text_w(font_for(num(v, n, 1, 14)), js_to_str(j, ARG(0)))); }
// Where each button of this picture and of the last one is. Programs like to draw a button
// at its place first, and to ask for it by its name alone afterwards, or the other way
// round. The name alone draws nothing when the button is there already.
static struct seat { char s[28]; short x, y, w, h; } seats[2][40];
static int nseats[2];
static const struct seat *seat_of(const char *s, int last)
{
	for (int i = 0; i < nseats[last]; i++)
		if (!strncmp(seats[last][i].s, s, sizeof seats[last][i].s - 1))
			return &seats[last][i];
	return NULL;
}

HOST(button)
{
	(void)J, (void)self;
	int x = I(1), y = I(2), w = (int)num(v, n, 3, 100), h = (int)num(v, n, 4, 36), o;
	const char *s = js_to_str(j, ARG(0));
	if (n < 3 && !trying) {
		const struct seat *at = seat_of(s, 0);
		if (at)
			return (struct val){.t = V_BOOL, .n = hit(&a, at->x, at->y, at->w, at->h)};
		if ((at = seat_of(s, 1)))  // Its place comes later in this picture, as it did in the last one.
			return (struct val){.t = V_BOOL, .n = at->w && hit(&a, at->x, at->y, at->w, at->h)};
		w = MAX(100, text_w(F_UI, s) + 32), x = (a.c.w - w) / 2, y = a.c.h - 60;
	} else if (!trying && nseats[0] < LEN(seats[0])) {
		struct seat *at = &seats[0][nseats[0]++];
		strlcpy(at->s, s, sizeof at->s);
		at->x = (short)x, at->y = (short)y, at->w = (short)w, at->h = (short)h;
	}
	o = over(&a, x, y, w, h);
	u32 c = trying ? 0 : apart_from(x + w / 2, y + h / 2, color(v, n, 5, a.t.panel)), light = (c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255);
	if (trying)
		return (struct val){.t = V_BOOL, .n = chance(12) == 0};
	if (w < 1 || h < 1)
		return (struct val){.t = V_BOOL};
	take(x, y, w, h);
	look(x, y, w, h, s, 0);
	if (looking && text_w(h >= 56 ? F_TITLE : F_UI, s) > w) {
		struct box b = {x, y, w, h, 0, y, ""};
		strlcpy(b.s, s, 20);
		flaw("the button \"%s\" at (%d, %d) is too narrow for its label", &b, "");
	}
	rrect(&a.c, x, y, w, h, (float)MIN(9, MIN(w, h) / 2), c);
	if (n < 6 || v[5].t != V_STR)
		rframe(&a.c, x, y, w, h, (float)MIN(9, MIN(w, h) / 2), 1, a.t.line);
	if (o)
		rrect(&a.c, x, y, w, h, (float)MIN(9, MIN(w, h) / 2), a.down ? 0x30000000 : light > 1500 ? 0x10000000 : 0x20FFFFFF);
	int f = h >= 56 ? F_TITLE : F_UI;
	struct canvas in = clip(a.c, x, y, w, h);
	text(&in, f, x + (w - text_w(f, s)) / 2, y + (h - text_h(f)) / 2, s, light > 1500 ? 0xFF16181D : 0xFFFFFFFF);
	return (struct val){.t = V_BOOL, .n = hit(&a, x, y, w, h)};
}

static int input_of(const char *name)
{
	for (int i = 0; i < ninputs; i++)
		if (!strcmp(inputs[i].name, name))
			return i;
	if (ninputs == LEN(inputs))
		return LEN(inputs) - 1;
	strlcpy(inputs[ninputs].name, name, sizeof inputs[0].name);
	if (chosen < 0)
		chosen = ninputs;
	return ninputs++;
}
HOST(input)
{
	(void)self;
	if (trying)
		return js_str(J, chance(3) ? "12" : "");
	int i = input_of(js_to_str(j, ARG(0))), x = I(1), y = I(2), w = (int)num(v, n, 3, 200), h = (int)num(v, n, 4, 36);
	if (hit(&a, x, y, w, h))
		chosen = i;
	if (w > 30 && h > 10)
		look(x, y, w, h, inputs[i].name, 0);
	if (w > 30 && h > 10)
		field_draw(&a.c, &a.t, &inputs[i].f, x, y, w, h, n > 5 ? js_to_str(j, v[5]) : "", chosen == i && a.focused);
	return js_str(J, inputs[i].f.s);
}
HOST(setInput)
{
	(void)J, (void)self;
	if (trying)
		return NONE;
	struct field *f = &inputs[input_of(js_to_str(j, ARG(0)))].f;
	strlcpy(f->s, n > 1 ? js_to_str(j, v[1]) : "", sizeof f->s);
	f->at = (int)strlen(f->s);
	return NONE;
}
HOST(down)
{
	(void)J, (void)self;
	const char *s = js_to_str(j, ARG(0));
	if (trying)
		return (struct val){.t = V_BOOL, .n = chance(3) == 0};
	for (int i = 0; i < LEN(held); i++)
		if (held[i].key && !strcmp(held[i].name, s))
			return (struct val){.t = V_BOOL, .n = 1};
	return (struct val){.t = V_BOOL};
}
HOST(note)  // note(440, 200): one sound, together with those that still ring. The third number is how loud, up to 100.
{
	(void)J, (void)self;
	if (!trying)
		tone_play(num(v, n, 0, 440), (int)MAX(1, MIN(num(v, n, 1, 200), 1250)), (int)MAX(0, MIN(num(v, n, 2, 60), 100)));
	return NONE;
}
HOST(random)
{
	(void)self;
	double lo = n > 1 ? X(0) : 0, hi = n > 1 ? X(1) : num(v, n, 0, 1);
	static u64 seed;
	(void)J;
	chances += watching > 0;
	if (!seed)
		random_bytes(&seed, sizeof seed), seed |= 1;
	seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
	double part = (double)(seed >> 11) / 9007199254740992.0;
	// Between two whole numbers it is a whole number too, as with a die: random(1, 6).
	if (n > 1 && lo >= -1e9 && lo < hi && hi <= 1e9 && lo == (double)(i64)lo && hi == (double)(i64)hi)
		return js_num(lo + (double)(i64)((hi - lo + 1) * part));
	return js_num(lo + (hi - lo) * part);
}
HOST(store)
{
	(void)J, (void)self;
	const char *s = js_to_str(j, ARG(0));
	u64 k = strlen(s);
	if (k > 200000) {
		js_throw(j, "save: this is too much");
		return NONE;
	}
	if (trying || (data && !strcmp(data, s)))
		return NONE;
	free(data);
	if ((data = malloc(k + 1)))
		memcpy(data, s, k + 1), changed = 1;
	return NONE;
}
HOST(stored) { (void)self, (void)v, (void)n; return data ? js_str(J, data) : (struct val){.t = V_NULL}; }
HOST(print)
{
	(void)J, (void)self;
	for (int i = 0; i < n && !trying; i++)
		eprint("%s%s", js_to_str(j, v[i]), i + 1 < n ? " " : "\n");
	return NONE;
}

static void keep(void)
{
	if (!changed || !data)
		return;
	u64 n = strlen(source), k = strlen(data), m = strlen(DATA);
	char *b = malloc(n + m + k + 2);
	if (!b)
		return;
	memcpy(b, source, n), memcpy(b + n, DATA, m), memcpy(b + n + m, data, k), memcpy(b + n + m + k, "\n", 2);
	write_file(path, b, n + m + k + 1);
	free(b);
	changed = 0, saved_at = now_us();
}

static int reported;           // Whoever started it wants to hear one thing only.
static void tell(const char *s) 
{
	if (!reported)
		write(1, s, strlen(s)), write(1, "\n", 1);
}

static void failed(void)
{
	strlcpy(error, js_error(j), sizeof error);
	tell(error);
}

static void numbers(void)
{
	static u64 start, last;
	u64 now = now_us();
	if (!start)
		start = last = now;
	js_set(j, "dt", js_num(MIN((double)(now - last) / 1e6, .1)));
	js_set(j, "width", js_num(a.c.w)), js_set(j, "height", js_num(a.c.h));
	js_set(j, "mouseX", js_num(a.mx)), js_set(j, "mouseY", js_num(a.my));
	js_set(j, "mouseDown", (struct val){.t = V_BOOL, .n = a.down});
	js_set(j, "time", js_num((double)(now - start) / 1e6));
	last = now;
}

static void key_name(const struct sz_event *e, char *o)
{
	static const struct { u32 key; const char *name; } K[] = {{1, "Escape"}, {14, "Backspace"}, {15, "Tab"}, {28, "Enter"}, {96, "Enter"},
		{103, "ArrowUp"}, {105, "ArrowLeft"}, {106, "ArrowRight"}, {108, "ArrowDown"}, {111, "Delete"}};
	for (int i = 0; i < LEN(K); i++)
		if (K[i].key == e->key) {
			strlcpy(o, K[i].name, 16);
			return;
		}
	o[e->ch >= 32 ? utf8_put(o, e->ch) : 0] = 0;
}

// The size that the program wants is in its first call: app("Name", 400, 300).
static void size_of(const char *s, int *w, int *h)
{
	const char *p = strstr(s, "app(");
	*w = 420, *h = 520;
	if (!p)
		return;
	char q = p[4];
	for (p += 5; *p && *p != q && *p != '\n'; p++)
		;
	int x = (int)part(&p), y = (int)part(&p);
	if (x >= 120 && y >= 100)
		*w = MIN(x, 1240), *h = MIN(y, 640);
}

static void program_name(char *o, u64 n)
{
	const char *b = path;
	for (const char *p = path; *p; p++)
		if (*p == '/')
			b = p + 1;
	strlcpy(o, b, n);
	char *dot = strstr(o, ".js");
	if (dot)
		*dot = 0;
}

static const struct { const char *name; js_fn *f; } GIVEN[] = {
	{"app", h_app}, {"clear", h_clear}, {"rect", h_rect}, {"circle", h_circle}, {"line", h_line}, {"text", h_text}, {"textWidth", h_textWidth},
	{"box", h_box}, {"place", h_place}, {"button", h_button}, {"input", h_input}, {"setInput", h_setInput}, {"down", h_down}, {"random", h_random}, {"store", h_store},
	{"stored", h_stored}, {"print", h_print}, {"note", h_note},
};
static int begin(void)
{
	j = js_new(48 << 20, 6000000);
	if (!j) {
		eprint("%s\n", L("Bellek yetmedi"));
		exit(1);
	}
	for (int i = 0; i < LEN(GIVEN); i++)
		js_give(j, GIVEN[i].name, GIVEN[i].f);
	u64 seed;
	random_bytes(&seed, sizeof seed);
	js_seed(j, seed);
	numbers();
	// What is easier to say in the language itself. It keeps the lines of the program as they are.
	js_run(j, "function save(v) { store(JSON.stringify(v)) } function load(other) { const s = stored(); return s === null ? other === undefined ? null : other : JSON.parse(s) } "
		 "function title(s) { text(s, width / 2, 20, 24, \"white\", \"center\") } "
		 "function buttons(labels, y0, colors) { const y = place(y0), w = (width - 30 - labels.length * 10) / labels.length; let pressed = null; "
		 "labels.forEach((s, i) => { if (button(s, 20 + i * (w + 10), y, w, 44, colors ? colors[i] : i ? \"#3a3f4b\" : \"#3b82f6\")) pressed = s }); return pressed } "
		 "function clock(s) { s = Math.max(0, Math.floor(s)); const two = n => String(n).padStart(2, \"0\"), h = Math.floor(s / 3600); "
		 "return (h ? h + \":\" : \"\") + two(Math.floor(s / 60) % 60) + \":\" + two(s % 60) } "
		 "function shuffle(l) { l = [...l]; for (let i = l.length - 1; i > 0; i--) { const k = random(0, i), t = l[i]; l[i] = l[k]; l[k] = t } return l }");
	return js_run(j, source) && (js_has(j, "draw") || (js_throw(j, "the program has no function draw()"), 0));
}

static int rehearse(void)
{
	static const char *const KEYS[] = {"ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown", " ", "Enter", "a", "1"};
	u64 end = now_us() + 700000;
	trying = 1;
	int ok = begin();
	for (int i = 0; ok && i < 600 && now_us() < end; i++) {
		struct val at[2] = {js_num(chance(a.c.w)), js_num(chance(a.c.h))}, k = js_str(j, KEYS[chance(LEN(KEYS))]);
		js_set(j, "mouseX", at[0]), js_set(j, "mouseY", at[1]);
		js_set(j, "mouseDown", (struct val){.t = V_BOOL, .n = chance(2)});
		js_set(j, "time", js_num(i * .1)), js_set(j, "dt", js_num(.1));
		ok = (i % 3 || js_call(j, "key", &k, 1)) && (i % 2 || js_call(j, "tap", at, 2)) && js_call(j, "draw", NULL, 0);
		if (i % 8 == 0)
			js_gc(j);
	}
	if (!ok)
		strlcpy(error, js_error(j), sizeof error);
	js_free(j);
	trying = 0;
	return ok;
}

int main(int c, char **v)
{

	if (c < 2 || !(source = read_file(v[1], NULL))) {
		eprint("%s\n", L("app DOSYA.js"));
		return 1;
	}
	strlcpy(path, v[1], sizeof path);
	char *end = strstr(source, DATA);
	if (end) {
		data = malloc(strlen(end) + 1);
		if (data) {
			strlcpy(data, end + strlen(DATA), strlen(end) + 1);
			char *l = strchr(data, '\n');
			if (l)
				*l = 0;
		}
		*end = 0;
	}
	int w, h, frames = 0, went = 0, grown = 0;
	char title[NAME_MAX];
	size_of(source, &w, &h);
	program_name(title, sizeof title);
	if (!app_open(&a, title, w, h))
		return 1;
	a.title = NULL;
	// A program from the studio is played with for a moment first, so that a mistake
	// that only comes with a click is found before the person finds it.
	if (c > 2 && !strcmp(v[2], "try") && !rehearse())
		tell(error), reported = 1, error[0] = 0;
	if (!begin())
		failed();
	app_about(&a, path);  // The chat can have it changed.
	int bound = c > 2 && !strcmp(v[2], "try");  // It goes with the Studio that started it, unless that says to stay.
	while (app_next(&a, a.focused || !went ? 16 : 200)) {
		i64 told = bound ? (i64)SYS(SYS_POLL, 0) : 0;
		if (told < 0)
			break;
		bound &= !told;
		if (error[0]) {
			fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
			text(&a.c, F_TITLE, 24, 24, L("Uygulama durdu"), a.t.text);
			text_fit(&a.c, F_MONO, 24, 64, a.c.w - 48, error, a.t.danger);
			app_show(&a);
			a.ev.type = EV_NONE;
			continue;
		}
		int ok = 1;
		numbers();
		if (a.ev.type == EV_KEY) {
			char name[16];
			key_name(&a.ev, name);
			for (int i = 0, there = 0; i < LEN(held) && name[0]; i++) {
				for (int k = 0; k < LEN(held); k++)
					there |= held[k].key == a.ev.key;
				if (!there && !held[i].key) {
					held[i].key = a.ev.key;
					strlcpy(held[i].name, name, sizeof name);
				}
			}
			if (chosen >= 0)
				field_key(&inputs[chosen].f, &a.ev);
			if (name[0]) {
				struct val k = js_str(j, name);
				ok = js_call(j, "key", &k, 1);
			}
		}
		for (int i = 0; i < LEN(held); i++)
			if ((a.ev.type == EV_KEYUP && held[i].key == a.ev.key) || a.ev.type == EV_BLUR)
				held[i].key = 0;
		if (ok && a.clicked) {
			struct val at[2] = {js_num(a.mx), js_num(a.my)};
			ok = js_call(j, "tap", at, 2);
		}
		fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
		looking = frames == 2, watching = frames >= 2 ? frames - 1 : 0, ntexts = ntaken = wanted = 0;
		memcpy(seats[1], seats[0], sizeof seats[0]), nseats[1] = nseats[0], nseats[0] = 0;
		ok = ok && js_call(j, "draw", NULL, 0);
		if (looking && ok && !grown && (farx > a.c.w || fary > a.c.h)) {
			// The program has taken a window that is too small for what it draws.
			grown = 1;
			if (farx < 1240 && fary < 640 && app_size(&a, MAX(a.c.w, farx + 16), MAX(a.c.h, fary + 16)))
				frames = nboxes = nflaws = flaws[0] = 0;
		}
		if (ok && frames > 3 && wanted + 16 > a.c.h && wanted < 640)  // A row of buttons came later.
			app_size(&a, a.c.w, wanted + 16), a.again = 1;
		looking = watching = 0;
		if (!ok) {
			failed();
			a.again = 1;
			continue;
		}
		app_show(&a);
		if (++frames == 7) {
			went = 1;
			if (flaws[0] && !reported)
				write(1, "LOOK: ", 6);
			tell(flaws[0] ? flaws : "OK");
		}
		if (frames % 8 == 0)
			js_gc(j);
		if (changed && now_us() - saved_at > 1500000)
			keep();
	}
	keep();
	return 0;
}
