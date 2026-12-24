// The settings. The desktop notices when they are saved.
#include "gfx.h"

static struct app a;
static struct settings s;

static int choice(int x, int y, const char *label, int on)
{
	int w = 150, r = button(&a, x, y, w, 38, label, B_PLAIN);
	if (on)
		rframe(&a.c, x, y, w, 38, 7, 2, a.t.accent);
	return r && !on;
}

int main(void)
{
	static const u32 walls[4][3] = {{0xB6E3E4, 0x46AEB8, 0x145C73}, {0xE3D4F2, 0x9A78C6, 0x4A3277}, {0xD5EBC9, 0x6FAE77, 0x23543F}, {0xFFD3A6, 0xEC7560, 0x6F2E55}};
	struct field try = {{0}, 0};
	struct sz_info i;
	char b[96], m[32];
	if (!app_open(&a, N("Ayarlar"), 540, 480))
		return 1;
	SYS(SYS_INFO, &i);
	while (app_next(&a, 500)) {
		struct settings old = s = settings_load();
		field_key(&try, &a.ev);
		fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
		int y = 24, x = 170;
		text(&a.c, F_BOLD, 24, y + 10, L("Dil"), a.t.text);
		if (choice(x, y, "Türkçe", !s.lang))
			s.lang = 0;
		if (choice(x + 162, y, "English", s.lang))
			s.lang = 1;
		y += 62;
		text(&a.c, F_BOLD, 24, y + 10, L("Klavye"), a.t.text);
		if (choice(x, y, L("Türkçe Q"), !s.us_keys))
			s.us_keys = 0;
		if (choice(x + 162, y, L("İngilizce (ABD)"), s.us_keys))
			s.us_keys = 1;
		field_draw(&a.c, &a.t, &try, x, y + 48, 312, 34, L("Yazmayı dene"), a.focused);
		y += 106;
		text(&a.c, F_BOLD, 24, y + 10, L("Görünüm"), a.t.text);
		if (choice(x, y, L("Koyu"), s.dark))
			s.dark = 1;
		if (choice(x + 162, y, L("Açık"), !s.dark))
			s.dark = 0;
		y += 62;
		text(&a.c, F_BOLD, 24, y + 18, L("Duvar kâğıdı"), a.t.text);
		for (int k = 0; k < 4; k++) {
			int wx = x + k * 80;
			grad(&a.c, wx, y, 72, 54, 8, 0xFF000000 | walls[k][0], 0xFF000000 | walls[k][1]);
			grad(&a.c, wx, y + 30, 72, 24, 8, 0xFF000000 | walls[k][1], 0xFF000000 | walls[k][2]);
			if (s.wall == k)
				rframe(&a.c, wx - 3, y - 3, 78, 60, 10, 2, a.t.accent);
			if (hit(&a, wx, y, 72, 54))
				s.wall = k;
		}
		y += 82;
		text(&a.c, F_BOLD, 24, y + 10, L("Yazı önerisi"), a.t.text);
		if (choice(x, y, L("Göster"), s.suggest))
			s.suggest = 1;
		if (choice(x + 162, y, L("Gösterme"), !s.suggest))
			s.suggest = 0;
		size_text(m, sizeof m, i.mem_total);
		fmt(b, sizeof b, L("Sense 0.8, %s bellek, %ux%u ekran"), m, i.screen_w, i.screen_h);
		text(&a.c, F_SMALL, 24, a.c.h - 30, b, a.t.muted);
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
