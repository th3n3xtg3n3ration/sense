// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The calendar.
#include "gfx.h"

static struct app a;

static int days_in(int year, int month)
{
	static const int n[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	return n[month - 1] + (month == 2 && ((year % 4 == 0 && year % 100) || year % 400 == 0));
}

// The day of the week on which a month begins. Monday is 0.
static int first_day(int year, int month)
{
	static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
	int y = year - (month < 3);
	return (y + y / 4 - y / 100 + y / 400 + t[month - 1] + 1 + 6) % 7;
}

int main(void)
{
	static const char *const W[7] = {N("Pt"), N("Sa"), N("Ça"), N("Pe"), N("Cu"), N("Ct"), N("Pz")};
	struct date now = today();
	int year = now.year, month = now.month;
	if (!app_open(&a, N("Takvim"), 420, 420))
		return 1;
	while (app_next(&a, 1000)) {
		int step = 0;
		char b[64];
		now = today();
		if (a.ev.type == EV_KEY)
			step = a.ev.key == 105 ? -1 : a.ev.key == 106 ? 1 : 0;
		if (a.ev.type == EV_WHEEL)
			step = -(int)a.ev.key;
		int w = a.c.w, h = a.c.h, x = w - PAD;
		fill(&a.c, 0, 0, w, h, a.t.bg);
		// The heading: the month and the year at the left, and the buttons at the right.
		if (button(&a, x - CTL, GAP, CTL, CTL, "→", B_PLAIN))
			step = 1;
		x -= CTL + GAP;
		if (button(&a, x - CTL, GAP, CTL, CTL, "←", B_PLAIN))
			step = -1;
		x -= CTL + GAP;
		if (button_right(&a, &x, GAP, L("Bugün"), B_PLAIN))
			year = now.year, month = now.month;
		if (step) {
			month += step;
			if (month < 1)
				month = 12, year--;
			if (month > 12)
				month = 1, year++;
			year = MAX(1900, MIN(2200, year));
			a.again = 1;
		}
		fmt(b, sizeof b, "%s %d", L(MONTHS[month - 1]), year);
		text_fit(&a.c, F_TITLE, PAD, GAP + (CTL - text_h(F_TITLE)) / 2, x - GAP - PAD, b, a.t.text);
		// The names of the days, then the days in a grid of 7 by 6 cells.
		int cw = (w - 2 * PAD - 6 * GAP) / 7, top = GAP + CTL + GAP + LINE + GAP, ch = (h - PAD - top - 5 * GAP) / 6;
		for (int i = 0; i < 7; i++) {
			int tw = text_w(F_SMALL, L(W[i]));
			text(&a.c, F_SMALL, PAD + i * (cw + GAP) + (cw - tw) / 2, GAP + CTL + GAP + (LINE - text_h(F_SMALL)) / 2, L(W[i]), a.t.muted);
		}
		int at = first_day(year, month), n = days_in(year, month);
		for (int d = 1; d <= n; d++, at++) {
			int cx = PAD + at % 7 * (cw + GAP), cy = top + at / 7 * (ch + GAP);
			int is = d == now.day && month == now.month && year == now.year, weekend = at % 7 > 4;
			if (is)
				rrect(&a.c, cx, cy, cw, ch, 8, a.t.accent);
			fmt(b, sizeof b, "%d", d);
			int font = is ? F_BOLD : F_UI;
			text(&a.c, font, cx + (cw - text_w(font, b)) / 2, cy + (ch - text_h(font)) / 2, b,
			     is ? a.t.on_accent : weekend ? a.t.muted : a.t.text);
		}
		app_show(&a);
	}
	return 0;
}
