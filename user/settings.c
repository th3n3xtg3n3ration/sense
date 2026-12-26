// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The settings. The desktop notices when they are saved. Each setting is a card, and the
// same cards are shown in the chat.
#include "cards.h"

static struct app a;

// Draws a card at y, with a hairline above it unless it is the first. It returns the height of the card.
static int place(int card, int y, int first)
{
	int w = a.c.w;
	if (!first)
		fill(&a.c, PAD, y, w - 2 * PAD, 1, a.t.line);
	card_draw(&a, &a.c, card, 0, y, w);
	return card_height(card, w);
}

// The settings program, with a window. With "--save" and six digits, the chat asks it to save
// the settings for it: the chat may not write them, and this program may.
int main(int c, char **v)
{
	struct field try = {{0}, 0};
	struct sz_info i;
	char b[96], m[32];
	if (c == 8 && !strcmp(v[1], "--save")) {
		struct settings s = {0};
		int *values[6] = {&s.lang, &s.dark, &s.us_keys, &s.wall, &s.suggest, &s.sound}, max[6] = {1, 1, 1, 3, 1, SOUND_STEPS};
		for (int k = 0; k < 6; k++) {
			int d = v[k + 2][0] - '0';
			if (v[k + 2][1] || d < 0 || d > max[k])
				return 1;
			*values[k] = d;
		}
		return settings_save(s) < 0;
	}
	if (!app_open(&a, N("Ayarlar"), 540, 576))
		return 1;
	SYS(SYS_INFO, &i);
	while (app_next(&a, 500)) {
		int w = a.c.w, y = 0;
		field_key(&try, &a.ev);
		fill(&a.c, 0, 0, w, a.c.h, a.t.bg);
		y += place(CARD_LANGUAGE, y, 1);
		y += place(CARD_KEYBOARD, y, 0);
		field_draw(&a.c, &a.t, &try, PAD, y + (ROW - CTL) / 2, w - 2 * PAD, CTL, L("Yazmayı dene"), a.focused);
		y += ROW;
		y += place(CARD_THEME, y, 0);
		y += place(CARD_WALLPAPER, y, 0);
		y += place(CARD_SOUND, y, 0);
		place(CARD_SUGGEST, y, 0);
		// The bar at the bottom says what the machine is.
		int ty = footer(&a) + (CTL - text_h(F_UI)) / 2;
		size_text(m, sizeof m, i.mem_total);
		fmt(b, sizeof b, L("Sense 0.9, %s bellek, %ux%u ekran"), m, i.screen_w, i.screen_h);
		text_fit(&a.c, F_UI, PAD, ty, w - 2 * PAD, b, a.t.muted);
		app_show(&a);
	}
	return 0;
}
