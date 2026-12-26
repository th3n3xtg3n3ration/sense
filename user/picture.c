// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Shows one picture. A picture may come from anybody, and its bytes are taken apart here: in a program
// that can see nothing but the file that it was opened with, and can reach nobody.
#include "gfx.h"
#include "image.h"

static struct app a;
static struct image im;
static char path[PATH_MAX], trouble[160];
static u64 bytes;
static int real;             // One dot of the picture on one dot of the screen. Else all of it fits.
static float at_x, at_y;     // Then what is in the middle, from 0 to 1.

// The room for the picture, in dots of the screen, and the picture in it.
static void show(int w, int h)
{
	int s = a.c.s;
	float fit = MIN((float)w / (float)im.w, (float)h / (float)im.h), scale = real ? (float)im.full_w / (float)im.w : MIN(fit, (float)s);
	int pw = MAX(1, (int)((float)im.w * scale)), ph = MAX(1, (int)((float)im.h * scale));
	int left = pw <= w ? (w - pw) / 2 : -(int)(at_x * (float)(pw - w)), top = ph <= h ? (h - ph) / 2 : -(int)(at_y * (float)(ph - h));
	for (int y = MAX(top, 0); y < MIN(top + ph, h); y++) {
		u32 *q = a.c.px + (y + PAD * s) * a.c.stride + PAD * s;
		for (int x = MAX(left, 0); x < MIN(left + pw, w); x++)
			q[x] = image_dot(&im, a.t.bg, x - left, y - top, scale);
	}
}

static int number(const char *s)
{
	int n = 0;
	for (; *s >= '0' && *s <= '9' && n < 1 << 24; s++)
		n = n * 10 + *s - '0';
	return n;
}

// For the browser: a page of "fetch" comes in, and out come the width and the height to show, and the dots. So a
// picture of the internet is taken apart by a program that has no network, no file and no window.
static int dots(int w, int h, int most, u32 bg)
{
	u64 n = 0, cap = 1 << 16, at = 0;
	u8 *b = malloc(cap);
	for (i64 k; b && (k = read(0, b + n, cap - n)) > 0;)
		if ((n += (u64)k) == cap) {
			u8 *more = cap < 24u << 20 ? realloc(b, cap *= 2) : NULL;
			if (!more)
				return 0;  // Nothing comes out, and the browser shows the words instead.
			b = more;
		}
	int lines = 0;
	while (b && at < n && lines < 3)
		lines += b[at++] == '\n';
	if (lines < 3 || b[0] != '2' || image_open(&im, b + at, n - at))
		return 0;
	free(b);
	if (!w)
		w = h ? MAX(1, (int)((float)im.full_w * (float)h / (float)im.full_h)) : im.full_w;
	w = MAX(1, MIN(w, most)), h = MAX(1, (int)((float)w * (float)im.full_h / (float)im.full_w));
	if (h > PICTURE_TALL)
		w = MAX(1, w * PICTURE_TALL / h), h = PICTURE_TALL;
	u32 *row = malloc((u64)w * S * 4);
	int size[2] = {w, h};
	if (!row || write(1, size, sizeof size) != sizeof size)
		return 0;
	for (int y = 0; y < h * S; y++) {
		for (int x = 0; x < w * S; x++)
			row[x] = image_dot(&im, bg, x, y, (float)(w * S) / (float)im.w);
		for (u64 k = 0, all = (u64)w * S * 4; k < all;) {
			i64 r = write(1, (u8 *)row + k, all - k);
			if (r <= 0)
				return 0;
			k += (u64)r;
		}
	}
	return 0;
}

int main(int c, char **v)
{
	u8 *f = NULL;
	if (c == 6 && !strcmp(v[1], "--dots"))
		return dots(number(v[2]), number(v[3]), MIN(number(v[4]), 4000), 0xFF000000 | (u32)number(v[5]));
	if (c < 2)
		return eprint("%s\n", L("picture DOSYA, bir PNG ya da JPEG resmi")), 1;
	strlcpy(path, v[1], sizeof path);
	const char *name = path;
	for (const char *p = path; *p; p++)
		if (*p == '/')
			name = p + 1;
	int e = E_NOENT;
	if ((f = (u8 *)read_file(path, &bytes)))
		e = image_open(&im, f, bytes);
	free(f);
	if (e)
		strlcpy(trouble, e == E_INVAL ? L("Bu, açabildiğim bir PNG ya da JPEG değil") : error_text(e), sizeof trouble);
	// The window is as large as the picture, up to most of the screen.
	int w = 420, h = 220;
	if (!e) {
		float k = MIN(1.f, MIN(900.f * 2 / (float)im.full_w, 500.f * 2 / (float)im.full_h));
		w = MAX(360, (int)((float)im.full_w * k / 2) + 2 * PAD), h = MAX(240, (int)((float)im.full_h * k / 2) + 2 * PAD + FOOT);
	}
	if (!app_open(&a, N("Resim"), w, h))
		return 1;
	a.title = NULL, at_x = at_y = .5f;
	SYS(SYS_WIN_TITLE, a.win, name);
	int lx = 0, ly = 0, held = 0;
	while (app_next(&a, -1)) {
		int rw = (a.c.w - 2 * PAD) * a.c.s, rh = (a.c.h - FOOT - 2 * PAD) * a.c.s;
		if (a.ev.type == EV_DOWN)
			held = a.my < a.c.h - FOOT, lx = a.mx, ly = a.my;
		if (a.ev.type == EV_UP)
			held = 0;
		if (real && held && a.ev.type == EV_MOVE) {
			at_x = MAX(0, MIN(1, at_x - (float)((a.mx - lx) * a.c.s) / (float)MAX(1, im.full_w - rw)));
			at_y = MAX(0, MIN(1, at_y - (float)((a.my - ly) * a.c.s) / (float)MAX(1, im.full_h - rh)));
			lx = a.mx, ly = a.my;
		}
		fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
		int y = footer(&a), right = a.c.w - PAD, ty = y + (CTL - text_h(F_UI)) / 2;
		if (e) {
			text_fit(&a.c, F_UI, PAD, ty, a.c.w - 2 * PAD, trouble, a.t.muted);
		} else {
			char s[80], z[32];
			int larger = im.full_w > rw || im.full_h > rh;
			if ((larger || real) && button_right(&a, &right, y, real ? L("Sığdır") : L("Gerçek boyut"), B_PLAIN))
				real = !real, a.again = 1;
			size_text(z, sizeof z, bytes);
			fmt(s, sizeof s, "%d x %d, %s", im.full_w, im.full_h, z);
			text_fit(&a.c, F_UI, PAD, ty, right - PAD - GAP, s, a.t.muted);
			if (rw > 0 && rh > 0)
				show(rw, rh);
		}
		app_about(&a, path);
		app_show(&a);
	}
	return 0;
}
