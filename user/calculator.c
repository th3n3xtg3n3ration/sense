// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The calculator.
#include "gfx.h"

static struct app a;
static struct field in;
static char out[48];

static void add(const char *s)
{
	int n = (int)strlen(in.s), k = (int)strlen(s);
	if (n + k < (int)sizeof in.s)
		memcpy(in.s + n, s, (u64)k + 1), in.at = n + k;
}

static void press(const char *k)
{
	double v;
	if (!strcmp(k, "C")) {
		in.s[0] = 0, in.at = 0;
	} else if (!strcmp(k, "←")) {
		in.at = utf8_back(in.s, (int)strlen(in.s)), in.s[in.at] = 0;
	} else if (!strcmp(k, "=")) {
		if (calc(in.s, &v))
			number_text(in.s, sizeof in.s, v), in.at = (int)strlen(in.s);
	} else {
		add(k);
	}
}

// One key. Its fill is given, and it shows a hover and a press like a button does.
static int key(int x, int y, int w, int h, const char *label, u32 fill_color, u32 text_color)
{
	int o = over(&a, x, y, w, h), press = o && a.down && a.px >= x && a.py >= y && a.px < x + w && a.py < y + h;
	rrect(&a.c, x, y, w, h, 8, fill_color);
	if (press)
		rrect(&a.c, x, y, w, h, 8, 0x30000000);
	else if (o)
		rrect(&a.c, x, y, w, h, 8, 0x18808080);
	text(&a.c, F_TITLE, x + (w - text_w(F_TITLE, label)) / 2, y + (h - text_h(F_TITLE)) / 2, label, text_color);
	return hit(&a, x, y, w, h);
}

// A key is a digit, an operator or the equals sign. Each has its own colour.
static u32 key_fill(const char *k)
{
	if (!strcmp(k, "="))
		return a.t.accent;
	if (strlen(k) == 1 && k[0] >= '0' && k[0] <= '9')
		return a.t.panel;
	if (!strcmp(k, ","))
		return a.t.panel;
	return a.t.hover;
}

int main(void)
{
	static const char *const K[20] = {"C", "(", ")", "÷", "7", "8", "9", "×", "4", "5", "6", "-", "1", "2", "3", "+", "0", ",", "←", "="};
	if (!app_open(&a, N("Hesap Makinesi"), 300, 420))
		return 1;
	while (app_next(&a, -1)) {
		double v;
		if (a.ev.type == EV_KEY && a.ev.ch == '\n')
			press("=");
		else if (a.ev.type == EV_KEY && a.ev.key == 1)
			press("C");
		else
			field_key(&in, &a.ev);
		int w = a.c.w, g = GAP, top = PAD + text_h(F_TITLE) + GAP + text_h(F_BIG) + PAD;
		int bw = (w - 2 * PAD - 3 * g) / 4, bh = (a.c.h - top - PAD - 4 * g) / 5;
		for (int pass = 0; pass < 2; pass++) {
			fill(&a.c, 0, 0, w, a.c.h, a.t.bg);
			for (int i = 0; i < 20; i++) {
				int x = PAD + i % 4 * (bw + g), y = top + i / 4 * (bh + g);
				if (key(x, y, bw, bh, K[i], key_fill(K[i]), !strcmp(K[i], "=") ? a.t.on_accent : a.t.text))
					press(K[i]);
			}
			a.clicked = 0;  // The second pass only draws what the first one changed.
		}
		// The expression is at the top, and it shows its end when it is too long.
		int ew = text_w(F_TITLE, in.s);
		struct canvas line = clip(a.c, PAD, PAD, w - 2 * PAD, text_h(F_TITLE));
		text(&line, F_TITLE, w - PAD - ew, PAD, in.s, a.t.muted);
		if (calc(in.s, &v))
			number_text(out, sizeof out, v);
		else if (!in.s[0])
			strlcpy(out, "0", sizeof out);
		int f = text_w(F_BIG, out) > w - 2 * PAD ? F_TITLE : F_BIG;
		text(&a.c, f, w - PAD - text_w(f, out), PAD + text_h(F_TITLE) + GAP, out, a.t.text);
		app_show(&a);
	}
	return 0;
}
