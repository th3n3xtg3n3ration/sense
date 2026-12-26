// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// How a ready view looks in the chat. The measures are in ARCHITECTURE.md, "How it looks".
#include "viewcard.h"

#define CELL 28   // The height of a line in a comparison.
#define FOLD 24
#define BAR 12

static int row_h(const struct view *v, int k) { return v->kind != VIEW_COMPARE ? LINE : v->row[k].how == ROW_FOLD ? FOLD : CELL + 4; }
static int has_total(const struct view *v) { return v->kind == VIEW_TABLE && v->lines > 1 && v->one_unit; }

int view_height(const struct view *v)
{
	char s[160];
	int h = 0;
	if (v->error[0])
		return 0;
	for (int k = 0; k < v->nrows; k++)
		h += row_h(v, k);
	view_note(v, s, sizeof s);
	return h + (v->kind == VIEW_COMPARE ? FOLD : 0) + (has_total(v) ? LINE : 0) + (s[0] ? LINE : 0);
}

// A color over the panel, so that the text on it stays easy to read.
static u32 tint(u32 over, u32 under)
{
	u32 o = 0;
	for (int i = 0; i < 24; i += 8)
		o |= ((over >> i & 255) * 46 + (under >> i & 255) * 210) / 256 << i;
	return 0xFF000000 | o;
}

static const char *base(const char *p)
{
	const char *n = p;
	for (; *p; p++)
		if (*p == '/')
			n = p + 1;
	return n;
}

static void cell(struct app *a, struct canvas *c, int x, int y, int w, const char *s, u32 back)
{
	if (back)
		rrect(c, x, y, w, CELL, 6, tint(back, a->t.panel));
	text_fit(c, F_UI, x + GAP, y + (CELL - text_h(F_UI)) / 2, w - 2 * GAP, s, back ? a->t.text : a->t.muted);
}

static void compare_draw(struct app *a, struct canvas *c, const struct view *v, int x, int y, int w)
{
	int half = (w - GAP) / 2, right = x + half + GAP;
	char s[64];
	text_fit(c, F_SMALL, x + GAP, y, half - 2 * GAP, base(v->file[0]), a->t.muted);
	text_fit(c, F_SMALL, right + GAP, y, half - 2 * GAP, base(v->file[1]), a->t.muted);
	y += FOLD;
	for (int k = 0; k < v->nrows; k++) {
		int how = v->row[k].how;
		if (how == ROW_FOLD) {
			fmt(s, sizeof s, L("%d aynı satır"), v->row[k].n);
			int tw = text_w(F_SMALL, s), mid = x + (w - tw) / 2;
			text(c, F_SMALL, mid, y + (FOLD - text_h(F_SMALL)) / 2, s, a->t.muted);
			fill(c, x, y + FOLD / 2, mid - GAP - x, 1, a->t.line);
			fill(c, mid + tw + GAP, y + FOLD / 2, x + w - mid - tw - GAP, 1, a->t.line);
		} else {
			if (how != ROW_ADDED)
				cell(a, c, x, y, half, v->row[k].a, how == ROW_SAME ? 0 : a->t.danger);
			if (how != ROW_REMOVED)
				cell(a, c, right, y, half, v->row[k].b, how == ROW_SAME ? 0 : a->t.accent);
		}
		y += row_h(v, k);
	}
}

static void number_right(struct canvas *c, int font, int right, int y, const char *s, u32 color)
{
	text(c, font, right - text_w(font, s), y + (LINE - text_h(font)) / 2, s, color);
}

void view_draw(struct app *a, struct canvas *c, const struct view *v, int x, int y, int w)
{
	int ty = (LINE - text_h(F_UI)) / 2, names = 0, values = 0, bottom = y + view_height(v);
	char s[160];
	if (v->error[0])
		return;
	for (int k = 0; k < v->nrows; k++)
		names = MAX(names, text_w(F_UI, v->row[k].a)), values = MAX(values, text_w(F_UI, v->row[k].b));
	if (v->kind == VIEW_COMPARE)
		compare_draw(a, c, v, x, y, w);
	names = MIN(names, w / 3);
	for (int k = 0; k < v->nrows && v->kind != VIEW_COMPARE; k++, y += LINE) {
		number_right(c, F_UI, x + w, y, v->row[k].b, a->t.text);
		if (v->kind == VIEW_TABLE) {
			text_fit(c, F_UI, x, y + ty, w - values - PAD, v->row[k].a, a->t.text);
			if (k + 1 < v->nrows || has_total(v))
				fill(c, x, y + LINE - 1, w, 1, a->t.line);
			continue;
		}
		// All bars begin at the same place and at zero, so their lengths can be compared.
		int bx = x + names + MSG_GAP, room = x + w - values - MSG_GAP - bx;
		int len = v->most > 0 && room > 0 ? (int)((float)v->row[k].v / (float)v->most * (float)room + 0.5f) : 0;
		text_fit(c, F_UI, x, y + ty, names, v->row[k].a, a->t.text);
		if (v->row[k].v > 0)
			rrect(c, bx, y + (LINE - BAR) / 2, MAX(len, 2), BAR, len < 8 ? 1 : 4, a->t.accent);
	}
	if (has_total(v)) {
		text(c, F_BOLD, x, y + (LINE - text_h(F_BOLD)) / 2, L("Toplam"), a->t.text);
		number_right(c, F_BOLD, x + w, y, v->total, a->t.text);
	}
	view_note(v, s, sizeof s);
	if (s[0])
		text_fit(c, F_SMALL, x, bottom - LINE + (LINE - text_h(F_SMALL)) / 2, w, s, a->t.muted);
}
