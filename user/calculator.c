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
		int w = a.c.w, g = 8, top = 116, bw = (w - 5 * g) / 4, bh = (a.c.h - top - 5 * g) / 5;
		for (int pass = 0; pass < 2; pass++) {
			fill(&a.c, 0, 0, w, a.c.h, a.t.bg);
			for (int i = 0; i < 20; i++)
				if (button(&a, g + i % 4 * (bw + g), top + i / 5 * 0 + i / 4 * (bh + g), bw, bh, K[i],
					   i == 19 ? B_MAIN : B_PLAIN))
					press(K[i]);
			a.clicked = 0;  // The second pass only draws what the first one changed.
		}
		int ew = text_w(F_TITLE, in.s);
		text(&a.c, F_TITLE, ew > w - 32 ? w - 16 - ew : w - 16 - ew, 18, in.s, a.t.muted);
		if (calc(in.s, &v))
			number_text(out, sizeof out, v);
		else if (!in.s[0])
			strlcpy(out, "0", sizeof out);
		int f = text_w(F_BIG, out) > w - 32 ? F_TITLE : F_BIG;
		text(&a.c, f, w - 16 - text_w(f, out), 54, out, a.t.text);
		app_show(&a);
	}
	return 0;
}
