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
		fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
		if (button(&a, 14, 14, 36, 34, "←", B_PLAIN))
			step = -1;
		if (button(&a, 56, 14, 36, 34, "→", B_PLAIN))
			step = 1;
		if (button(&a, a.c.w - 94, 14, 80, 34, L("Bugün"), B_PLAIN))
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
		text(&a.c, F_TITLE, 106, 18, b, a.t.text);
		int cw = (a.c.w - 28) / 7, ch = (a.c.h - 100) / 6, at = first_day(year, month), n = days_in(year, month);
		for (int i = 0; i < 7; i++)
			text(&a.c, F_UI, 14 + i * cw + (cw - text_w(F_UI, L(W[i]))) / 2, 64, L(W[i]), a.t.muted);
		for (int d = 1; d <= n; d++, at++) {
			int x = 14 + at % 7 * cw, y = 88 + at / 7 * ch;
			int is = d == now.day && month == now.month && year == now.year;
			if (is)
				rrect(&a.c, x + 3, y + 2, cw - 6, ch - 4, 9, a.t.accent);
			fmt(b, sizeof b, "%d", d);
			text(&a.c, is ? F_BOLD : F_UI, x + (cw - text_w(is ? F_BOLD : F_UI, b)) / 2, y + (ch - text_h(F_UI)) / 2, b,
			     is ? a.t.on_accent : at % 7 > 4 ? a.t.accent : a.t.text);
		}
		app_show(&a);
	}
	return 0;
}
