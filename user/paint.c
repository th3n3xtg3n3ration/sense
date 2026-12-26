// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The paint program. Pictures are kept as BMP files.
#include "gfx.h"

#define PW 800
#define PH 500
#define UNDO 6
#define CX PAD  // Where the picture begins in the window, below the toolbar.
#define CY (GAP + CTL + PAD)
static struct app a;
static u32 *pic, *undo[UNDO];
static int nundo, size = 6, color, saved = 1;
static char path[PATH_MAX], msg[160];
static const u32 INK[10] = {0xFF17212E, 0xFFFFFFFF, 0xFF8A97A5, 0xFFD64541, 0xFFF2A541, 0xFFF7D154, 0xFF4E9A4A, 0xFF35C4B5, 0xFF2F7BBF, 0xFF8A5BB5};

struct __attribute__((packed)) bmp {
	u16 magic; u32 bytes, zero, offset, head; i32 w, h; u16 planes, bits; u32 packing, size; i32 dx, dy; u32 used, important;
};

static void keep(void)
{
	u32 *last = undo[UNDO - 1];
	memmove(undo + 1, undo, sizeof undo - sizeof *undo);
	undo[0] = last ? last : malloc(PW * PH * 4);
	if (undo[0])
		memcpy(undo[0], pic, PW * PH * 4), nundo = MIN(nundo + 1, UNDO);
	saved = 0;
}

static void go_back(void)
{
	if (!nundo)
		return;
	u32 *u = undo[0];
	memcpy(pic, u, PW * PH * 4);
	memmove(undo, undo + 1, sizeof undo - sizeof *undo);
	undo[UNDO - 1] = u, nundo--;
}

static int load(void)
{
	u64 n;
	u8 *d = (u8 *)read_file(path, &n);
	struct bmp *b = (void *)d;
	int ok = d && n >= sizeof *b && b->magic == 0x4D42 && b->bits == 24 && !b->packing && b->w > 0 && b->h > 0 &&
		 b->w <= 4096 && b->h <= 4096 && b->offset <= n && ((u64)b->w * 3 + 3) / 4 * 4 * (u64)b->h <= n - b->offset;
	if (ok) {
		int row = (b->w * 3 + 3) / 4 * 4;
		for (int y = 0; y < MIN(PH, b->h); y++)
			for (int x = 0; x < MIN(PW, b->w); x++) {
				u8 *p = d + b->offset + (b->h - 1 - y) * row + x * 3;
				pic[y * PW + x] = 0xFF000000 | (u32)p[2] << 16 | (u32)p[1] << 8 | p[0];
			}
	}
	free(d);
	return ok;
}

static void save(void)
{
	struct sz_stat st;
	u64 n = sizeof(struct bmp) + PW * PH * 3;
	u8 *d = malloc(n);
	for (int i = 1; !path[0] || (i > 1 && stat(path, &st) >= 0); i++)
		fmt(path, sizeof path, "/documents/%s-%d.bmp", L("çizim"), i);
	if (!d) {
		strlcpy(msg, L("Bellek yetmedi"), sizeof msg);
		return;
	}
	*(struct bmp *)d = (struct bmp){0x4D42, (u32)n, 0, sizeof(struct bmp), 40, PW, PH, 1, 24, 0, PW * PH * 3, 2835, 2835, 0, 0};
	u8 *p = d + sizeof(struct bmp);
	for (int y = PH; y--;)
		for (int x = 0; x < PW; x++, p += 3) {
			u32 v = pic[y * PW + x];
			p[0] = (u8)v, p[1] = (u8)(v >> 8), p[2] = (u8)(v >> 16);
		}
	int e = write_file(path, d, n);
	free(d);
	saved |= e >= 0;
	fmt(msg, sizeof msg, e < 0 ? L("Kaydedilemedi: %s") : L("Kaydedildi: %s"), e < 0 ? error_text(e) : path);
}

int main(int c, char **v)
{
	pic = malloc(PW * PH * 4);
	if (!pic || !app_open(&a, N("Çizim"), PW + 2 * PAD, CY + PH + PAD))
		return 1;
	struct canvas p = picture_of(pic, PW, PH);
	fill(&p, 0, 0, PW, PH, 0xFFFFFFFF);
	if (c > 1) {
		strlcpy(path, v[1], sizeof path);
		if (!load())
			fmt(msg, sizeof msg, L("%s açılamadı"), path), path[0] = 0;
	}
	int lx = 0, ly = 0, drawing = 0;
	while (app_next(&a, -1)) {
		int x = a.mx - CX, y = a.my - CY;
		if (a.ev.type == EV_DOWN && x >= 0 && y >= 0 && x < PW && y < PH) {
			keep();
			drawing = 1, lx = x, ly = y, msg[0] = 0;
		}
		if (drawing && (a.ev.type == EV_MOVE || a.ev.type == EV_DOWN)) {
			line(&p, (float)lx, (float)ly, (float)x, (float)y, (float)size, INK[color]);
			lx = x, ly = y;
		}
		if (a.ev.type == EV_UP)
			drawing = 0;
		if (a.ev.type == EV_KEY && (a.ev.mods & MOD_CTRL)) {
			if (a.ev.key == 31)
				save();
			else if (a.ev.key == 44)
				go_back();
		}
		int w = a.c.w, mid = GAP + CTL / 2;  // The toolbar has one centre line: the colours, the sizes and the buttons.
		fill(&a.c, 0, 0, w, a.c.h, a.t.bg);
		for (int i = 0; i < 10; i++) {
			int cx = PAD + 11 + i * 30;
			if (i == color)  // A ring around it, with a little space between.
				circle(&a.c, (float)cx, (float)mid, 14, a.t.accent), circle(&a.c, (float)cx, (float)mid, 12, a.t.bg);
			else  // An edge, so that white is seen on white, and black on black.
				circle(&a.c, (float)cx, (float)mid, 11, a.t.muted);
			circle(&a.c, (float)cx, (float)mid, 10, INK[i]);
			if (hit(&a, cx - 15, GAP, 30, CTL))
				color = i;
		}
		for (int i = 0; i < 4; i++) {
			static const int SIZES[4] = {3, 6, 14, 30};
			int x0 = PAD + 10 * 30 + 8 + i * 36, cx = x0 + 16;
			if (SIZES[i] == size || over(&a, x0, GAP, CTL, CTL))
				rrect(&a.c, x0, GAP, CTL, CTL, 8, a.t.hover);
			circle(&a.c, (float)cx, (float)mid, (float)MIN(SIZES[i], 24) / 2, a.t.text);
			if (hit(&a, x0, GAP, CTL, CTL))
				size = SIZES[i];
		}
		// The buttons at the right. "Kaydet" is the last one, and the main one while there is something to save.
		int bx = w - PAD;
		if (button_right(&a, &bx, GAP, L("Kaydet"), saved ? B_OFF : B_MAIN))
			save();
		if (button_right(&a, &bx, GAP, L("Temizle"), B_PLAIN))
			keep(), fill(&p, 0, 0, PW, PH, 0xFFFFFFFF);
		if (button_right(&a, &bx, GAP, L("Geri al"), nundo ? B_PLAIN : B_OFF))
			go_back();
		struct canvas area = clip(a.c, CX, CY, PW, PH);
		picture(&area, CX, CY, &p);
		rframe(&a.c, CX - 1, CY - 1, PW + 2, PH + 2, 8, 1, a.t.line);
		// What has just happened is said at the bottom of the picture, in a small label.
		if (msg[0]) {
			int lw = MIN(text_w(F_UI, msg) + 2 * PAD, PW), ly = CY + PH - PAD - CTL;
			rrect(&a.c, CX + GAP, ly, lw, CTL, 8, a.t.panel);
			text_fit(&a.c, F_UI, CX + GAP + PAD, ly + (CTL - text_h(F_UI)) / 2, lw - 2 * PAD, msg, a.t.text);
		}
		app_about(&a, path);
		app_show(&a);
	}
	return 0;
}
