// The settings. The desktop notices when they are saved.
#include "gfx.h"

#define ROW 56  // The height of one setting: its name and explanation, and the switch at the right.
#define SWITCH 176  // The two parts of a switch, each half of it.
#define PREVIEW_H 72

static struct app a;
static struct settings s;

// A row of a setting. A hairline goes above it, except for the first.
static void row(int y, int first, const char *name, const char *note)
{
	int w = a.c.w, block = text_h(F_UI) + 4 + text_h(F_SMALL), top = y + (ROW - block) / 2, width = w - 2 * PAD - SWITCH - GAP;
	if (!first)
		fill(&a.c, PAD, y, w - 2 * PAD, 1, a.t.line);
	text_fit(&a.c, F_UI, PAD, top, width, name, a.t.text);
	text_fit(&a.c, F_SMALL, PAD, top + text_h(F_UI) + 4, width, note, a.t.muted);
}

// Two parts side by side. The chosen one is filled with the accent, and the other one can be clicked.
// It returns 1 or 2 for the part that was clicked, or 0.
static int pair(int x, int y, const char *first, const char *second, int on)
{
	const char *label[2] = {first, second};
	int clicked = 0;
	rrect(&a.c, x, y, SWITCH, CTL, 8, a.t.panel);
	for (int k = 0; k < 2; k++) {
		int hx = x + k * SWITCH / 2, chosen = k == on;
		if (chosen) {
			struct canvas c = clip(a.c, hx, y, SWITCH / 2, CTL);
			rrect(&c, x, y, SWITCH, CTL, 8, a.t.accent);
		} else if (over(&a, hx, y, SWITCH / 2, CTL)) {
			struct canvas c = clip(a.c, hx, y, SWITCH / 2, CTL);
			rrect(&c, x, y, SWITCH, CTL, 8, a.t.hover);
		}
		int font = chosen ? F_BOLD : F_UI;
		text(&a.c, font, hx + (SWITCH / 2 - text_w(font, label[k])) / 2, y + (CTL - text_h(font)) / 2, label[k],
		     chosen ? a.t.on_accent : a.t.text);
		if (!chosen && hit(&a, hx, y, SWITCH / 2, CTL))
			clicked = k + 1;
	}
	rframe(&a.c, x, y, SWITCH, CTL, 8, 1, a.t.line);
	return clicked;
}

int main(void)
{
	static const u32 walls[4][3] = {{0xB6E3E4, 0x46AEB8, 0x145C73}, {0xE3D4F2, 0x9A78C6, 0x4A3277}, {0xD5EBC9, 0x6FAE77, 0x23543F}, {0xFFD3A6, 0xEC7560, 0x6F2E55}};
	struct field try = {{0}, 0};
	struct sz_info i;
	char b[96], m[32];
	if (!app_open(&a, N("Ayarlar"), 540, 520))
		return 1;
	SYS(SYS_INFO, &i);
	while (app_next(&a, 500)) {
		struct settings old = s = settings_load();
		field_key(&try, &a.ev);
		int w = a.c.w, h = a.c.h, x = w - PAD - SWITCH, y = PAD, k;
		fill(&a.c, 0, 0, w, h, a.t.bg);
		k = pair(x, y + (ROW - CTL) / 2, "Türkçe", "English", s.lang);
		row(y, 1, L("Dil"), L("Yazılar bu dilde görünür"));
		if (k)
			s.lang = k - 1;
		y += ROW;
		k = pair(x, y + (ROW - CTL) / 2, L("Türkçe Q"), L("ABD"), s.us_keys);
		row(y, 0, L("Klavye"), L("Yazarken hangi klavye düzeni kullanılır"));
		if (k)
			s.us_keys = k - 1;
		y += ROW;
		field_draw(&a.c, &a.t, &try, PAD, y + (ROW - CTL) / 2, w - 2 * PAD, CTL, L("Yazmayı dene"), a.focused);
		y += ROW;
		k = pair(x, y + (ROW - CTL) / 2, L("Koyu"), L("Açık"), s.dark ? 0 : 1);
		row(y, 0, L("Görünüm"), L("Açık ya da koyu renkler"));
		if (k)
			s.dark = k == 1;
		y += ROW;
		row(y, 0, L("Duvar kâğıdı"), L("Masaüstünün arka planı"));
		// The four wallpapers, in a row that has the same edges as the text.
		int pw = (w - 2 * PAD - 3 * GAP) / 4, py = y + ROW + GAP;
		for (int j = 0; j < 4; j++) {
			int wx = PAD + j * (pw + GAP);
			grad(&a.c, wx, py, pw, PREVIEW_H, 8, 0xFF000000 | walls[j][0], 0xFF000000 | walls[j][1]);
			grad(&a.c, wx, py + PREVIEW_H / 2, pw, PREVIEW_H - PREVIEW_H / 2, 8, 0xFF000000 | walls[j][1], 0xFF000000 | walls[j][2]);
			if (s.wall == j)
				rframe(&a.c, wx - 3, py - 3, pw + 6, PREVIEW_H + 6, 10, 2, a.t.accent);
			if (hit(&a, wx, py, pw, PREVIEW_H))
				s.wall = j;
		}
		y = py + PREVIEW_H + GAP;
		k = pair(x, y + (ROW - CTL) / 2, L("Göster"), L("Gösterme"), s.suggest ? 0 : 1);
		row(y, 0, L("Yazı önerisi"), L("Editör, yazarken devamını önerir"));
		if (k)
			s.suggest = k == 1;
		// The bar at the bottom says what the machine is.
		int ty = footer(&a) + (CTL - text_h(F_UI)) / 2;
		size_text(m, sizeof m, i.mem_total);
		fmt(b, sizeof b, L("Sense 0.8, %s bellek, %ux%u ekran"), m, i.screen_w, i.screen_h);
		text_fit(&a.c, F_UI, PAD, ty, w - 2 * PAD, b, a.t.muted);
		if (memcmp(&old, &s, sizeof s)) {
			int e = settings_save(s);
			if (e < 0)
				eprint("%s: %s\n", L("Ayarlar"), error_text(e));
			a.again = 1;
		}
		app_show(&a);
	}
	return 0;
}
