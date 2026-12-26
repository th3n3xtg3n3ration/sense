// The cards of the settings. The settings window and the chat draw them with this code,
// and a click in either one changes the same file.
#include "cards.h"

#define SWITCH 176  // The two parts of a switch, each half of it.
#define PREVIEW_H 72
#define METER 32  // The height of one meter of the system card.
#define METER_NAME 104  // The width of the name of a meter, before its bar.
#define METER_VALUE 160  // The width of the figure at the right of a meter.

// The names that a sentence or "show NAME" can use, in the order that the chat looks for them.
static const struct {
	const char *name;
	const char *strong[5];  // Folded words that name the card. They count when the sentence is short or asks for something.
	const char *weak[5];    // Folded words that only count with a verb such as "change", or a question.
} MATCH[CARDS] = {
	[CARD_THEME] = {"theme", {"tema", "theme", "gorunum", "appearance"}, {"koyu", "dark", "light", "karanlik", "gozum"}},
	[CARD_WALLPAPER] = {"wallpaper", {"duvar", "wallpaper", "background"}, {}},
	[CARD_LANGUAGE] = {"language", {"language"}, {"dil", "english", "ingilizce", "turkce"}},
	[CARD_KEYBOARD] = {"keyboard", {"klavye", "keyboard"}, {}},
	[CARD_SUGGEST] = {"suggest", {"suggest"}, {"oneri"}},
	[CARD_SYSTEM] = {"system", {"bellek", "memory", "islemci", "processor", "cpu"}, {"disk"}},
};
static const char *const TITLE[CARDS] = {N("Görünüm"), N("Duvar kâğıdı"), N("Dil"), N("Klavye"), N("Yazı önerisi"), N("Sistem")};
static const char *const SAY[CARDS] = {N("Görünümü buradan değiştirebilirsin:"), N("Duvar kâğıdını buradan seçebilirsin:"),
					N("Dili buradan değiştirebilirsin:"), N("Klavyeyi buradan değiştirebilirsin:"),
					N("Yazı önerisini buradan açıp kapatabilirsin:"), N("Sistemin durumu şu an:")};
static const u32 WALLS[4][3] = {
	{0xB6E3E4, 0x46AEB8, 0x145C73}, {0xE3D4F2, 0x9A78C6, 0x4A3277},
	{0xD5EBC9, 0x6FAE77, 0x23543F}, {0xFFD3A6, 0xEC7560, 0x6F2E55},
};

// The Turkish letters and their plain forms, in UTF-8. Two bytes each.
static const struct { const char *from; char to; } FOLD[] = {
	{"ı", 'i'}, {"İ", 'i'}, {"ş", 's'}, {"Ş", 's'}, {"ğ", 'g'}, {"Ğ", 'g'}, {"ü", 'u'}, {"Ü", 'u'}, {"ö", 'o'}, {"Ö", 'o'},
	{"ç", 'c'}, {"Ç", 'c'}, {"â", 'a'}, {"Â", 'a'}, {"î", 'i'}, {"Î", 'i'}, {"û", 'u'}, {"Û", 'u'},
};

// Words that show the sentence is about something else: the person wants to change a
// file or a folder, or to ask about one. Such a sentence never opens a card.
static const char *const STOP[] = {"sil", "silin", "sildi", "delete", "remove", "kaldir", "yaz", "write",
	"append", "ekle", "tasi", "move", "rename", "kopyala", "copy", "kill",
	// These ask for an answer or an explanation, which a card is not.
	"which", "hangi", "why", "neden", "niye", "who", "kim", "nedir", "explain", "anlat", "best", "a", "an", "does", "do", "should", "buy"};
static const char *const STOP_START[] = {"dosya", "klasor", "belge", "file", "folder", "document", "txt", "learn", "ogren", "program", "uygulama", "app"};
// Words that ask for something, so that a weak word of a card is enough.
static const char *const INTENT[] = {"degistir", "goster", "change", "switch", "show", "ayar", "setting", "durum",
	"nasil", "istiyor", "isterim", "want", "kapat"};
static const char *const INTENT_WHOLE[] = {"kadar", "much", "see", "how", "yoruyor", "ac"};

static int is_letter(int c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0x80; }

// Makes a sentence easy to compare: small letters, and the Turkish letters without their marks.
static void fold(const char *s, char *out, int max)
{
	int n = 0;
	for (const char *p = s; *p && n < max - 1;) {
		char c = *p;
		int k = 1;
		for (int i = 0; i < LEN(FOLD); i++)
			if (!strncmp(p, FOLD[i].from, 2)) {
				c = FOLD[i].to, k = 2;
				break;
			}
		if (c >= 'A' && c <= 'Z')
			c += 'a' - 'A';
		out[n++] = c;
		p += k;
	}
	out[n] = 0;
}

// Is there a word of the folded sentence that is w, or that begins with w when not exact?
static int has(const char *f, const char *w, int exact)
{
	int m = (int)strlen(w);
	for (const char *p = f; *p;) {
		while (*p && !is_letter((unsigned char)*p))
			p++;
		const char *s = p;
		while (is_letter((unsigned char)*p))
			p++;
		int n = (int)(p - s);
		if (n && n >= m && !strncmp(s, w, (u64)m) && (!exact || n == m))
			return 1;
	}
	return 0;
}

static int has_any(const char *f, const char *const *list, int n, int exact)
{
	for (int i = 0; i < n; i++)
		if (has(f, list[i], exact))
			return 1;
	return 0;
}

int card_named(const char *name)
{
	for (int i = 0; i < CARDS; i++)
		if (!strcmp(name, MATCH[i].name))
			return i;
	return -1;
}

int card_find(const char *words)
{
	char f[96];
	int few = 0, intent = strchr(words, '?') != NULL;
	if (strlen(words) > 70)  // A long sentence is a question about something else.
		return -1;
	fold(words, f, sizeof f);
	if (strchr(f, '/'))
		return -1;
	for (const char *p = f; (p = strchr(p, '.')); p++)  // "theme.txt" is a file, "theme." is the end of a sentence.
		if (is_letter((unsigned char)p[1]))
			return -1;
	if (has_any(f, STOP, LEN(STOP), 1) || has_any(f, STOP_START, LEN(STOP_START), 0))
		return -1;
	for (const char *p = f; *p;) {  // Counts the words.
		while (*p && !is_letter((unsigned char)*p))
			p++;
		if (*p)
			few++;
		while (is_letter((unsigned char)*p))
			p++;
	}
	if (few > 8)
		return -1;
	intent |= has_any(f, INTENT, LEN(INTENT), 0) || has_any(f, INTENT_WHOLE, LEN(INTENT_WHOLE), 1);
	for (int i = 0; i < CARDS; i++)  // A strong word counts when the sentence asks, or is short.
		for (int k = 0; k < LEN(MATCH[i].strong) && MATCH[i].strong[k]; k++)
			if (has(f, MATCH[i].strong[k], 0) && (intent || few <= 3))
				return i;
	for (int i = 0; i < CARDS; i++)
		for (int k = 0; k < LEN(MATCH[i].weak) && MATCH[i].weak[k]; k++)
			if (has(f, MATCH[i].weak[k], 0) && intent)
				return i;
	return -1;
}

const char *card_name(int card) { return MATCH[card].name; }
const char *card_title(int card) { return L(TITLE[card]); }
const char *card_say(int card) { return L(SAY[card]); }

int card_height(int card, int w)
{
	(void)w;
	if (card == CARD_WALLPAPER)  // The previews come under the row, and the gap is part of the card.
		return ROW + GAP + PREVIEW_H + GAP;
	return card == CARD_SYSTEM ? 3 * METER : ROW;
}

// A row of a setting: its name and explanation, at the left of the card.
static void row(struct app *a, struct canvas *c, int x, int y, int w, const char *name, const char *note)
{
	int block = text_h(F_UI) + 4 + text_h(F_SMALL), top = y + (ROW - block) / 2, width = w - 2 * PAD - SWITCH - GAP;
	text_fit(c, F_UI, x + PAD, top, width, name, a->t.text);
	text_fit(c, F_SMALL, x + PAD, top + text_h(F_UI) + 4, width, note, a->t.muted);
}

// Two parts side by side. The chosen one is filled with the accent, and the other one can be clicked.
// It returns 1 or 2 for the part that was clicked, or 0.
static int pair(struct app *a, struct canvas *c, int x, int y, const char *first, const char *second, int on)
{
	const char *label[2] = {first, second};
	int clicked = 0;
	rrect(c, x, y, SWITCH, CTL, 8, a->t.panel);
	for (int k = 0; k < 2; k++) {
		int hx = x + k * SWITCH / 2, chosen = k == on;
		if (chosen) {
			struct canvas part = clip(*c, hx, y, SWITCH / 2, CTL);
			rrect(&part, x, y, SWITCH, CTL, 8, a->t.accent);
		} else if (over(a, hx, y, SWITCH / 2, CTL)) {
			struct canvas part = clip(*c, hx, y, SWITCH / 2, CTL);
			rrect(&part, x, y, SWITCH, CTL, 8, a->t.hover);
		}
		int font = chosen ? F_BOLD : F_UI;
		text(c, font, hx + (SWITCH / 2 - text_w(font, label[k])) / 2, y + (CTL - text_h(font)) / 2, label[k],
		     chosen ? a->t.on_accent : a->t.text);
		if (!chosen && hit(a, hx, y, SWITCH / 2, CTL))
			clicked = k + 1;
	}
	rframe(c, x, y, SWITCH, CTL, 8, 1, a->t.line);
	return clicked;
}

static int direct = 1;  // The settings window writes the settings itself.

void card_direct(int yes) { direct = yes; }

// Saves the settings. Without the right to write them, the settings program saves for us,
// and we wait for it, so that the next drawing shows the new value.
static void save(struct settings s)
{
	int e;
	if (direct) {
		e = settings_save(s);
		if (e < 0)
			eprint("%s: %s\n", L("Ayarlar"), error_text(e));
		return;
	}
	char v[5][2] = {{'0' + s.lang, 0}, {'0' + s.dark, 0}, {'0' + s.us_keys, 0}, {'0' + s.wall, 0}, {'0' + s.suggest, 0}};
	const char *argv[] = {"settings", "--save", v[0], v[1], v[2], v[3], v[4], NULL};
	int child = spawn("/programs/settings", argv, (int[]){-1, -1, -1}, 0);
	if (child > 0 && (e = (int)SYS(SYS_WAIT, child, 1000)) == E_AGAIN)
		SYS(SYS_KILL, child), SYS(SYS_WAIT, child, 200);
}

// The share of the time that the processors were busy, since the last look. A look less than a second
// after the last one keeps the old share, so that the figure does not jump.
static u64 busy_share(const struct sz_info *i)
{
	static u64 up, idle, share;
	u64 du = i->uptime_us - up, di = i->idle_us - idle;
	if (du >= 1000000) {
		share = di > du ? 0 : 100 - 100 * di / du;
		up = i->uptime_us, idle = i->idle_us;
	}
	return share;
}

// One meter of the system card: its name, a bar, and the figure at the right.
static void meter(struct app *a, struct canvas *c, int x, int y, int w, const char *name, u64 part, u64 whole, const char *figure)
{
	int ty = y + (METER - text_h(F_UI)) / 2, bar = x + PAD + METER_NAME, bar_w = w - 2 * PAD - METER_NAME - METER_VALUE - GAP, by = y + (METER - 8) / 2;
	text(c, F_UI, x + PAD, ty, name, a->t.text);
	rrect(c, bar, by, bar_w, 8, 4, a->t.line);
	if (whole && part)
		rrect(c, bar, by, MAX(8, (int)((u64)bar_w * MIN(part, whole) / whole)), 8, 4, a->t.accent);
	text(c, F_UI, x + w - PAD - text_w(F_UI, figure), ty, figure, a->t.muted);
}

void card_draw(struct app *a, struct canvas *c, int card, int x, int y, int w)
{
	struct settings s = settings_load();
	int sx = x + w - PAD - SWITCH, k;
	switch (card) {
	case CARD_THEME:
		k = pair(a, c, sx, y + (ROW - CTL) / 2, L("Koyu"), L("Açık"), s.dark ? 0 : 1);
		row(a, c, x, y, w, L("Görünüm"), L("Açık ya da koyu renkler"));
		if (k)
			s.dark = k == 1, save(s);
		break;
	case CARD_LANGUAGE:
		k = pair(a, c, sx, y + (ROW - CTL) / 2, "Türkçe", "English", s.lang);
		row(a, c, x, y, w, L("Dil"), L("Yazılar bu dilde görünür"));
		if (k)
			s.lang = k - 1, save(s);
		break;
	case CARD_KEYBOARD:
		k = pair(a, c, sx, y + (ROW - CTL) / 2, L("Türkçe Q"), L("ABD"), s.us_keys);
		row(a, c, x, y, w, L("Klavye"), L("Yazarken hangi klavye düzeni kullanılır"));
		if (k)
			s.us_keys = k - 1, save(s);
		break;
	case CARD_SUGGEST:
		k = pair(a, c, sx, y + (ROW - CTL) / 2, L("Göster"), L("Gösterme"), s.suggest ? 0 : 1);
		row(a, c, x, y, w, L("Yazı önerisi"), L("Editör, yazarken devamını önerir"));
		if (k)
			s.suggest = k == 1, save(s);
		break;
	case CARD_WALLPAPER: {
		// The four wallpapers, in a row that has the same edges as the text.
		int pw = (w - 2 * PAD - 3 * GAP) / 4, py = y + ROW + GAP;
		row(a, c, x, y, w, L("Duvar kâğıdı"), L("Masaüstünün arka planı"));
		for (int j = 0; j < 4; j++) {
			int wx = x + PAD + j * (pw + GAP);
			grad(c, wx, py, pw, PREVIEW_H, 8, 0xFF000000 | WALLS[j][0], 0xFF000000 | WALLS[j][1]);
			grad(c, wx, py + PREVIEW_H / 2, pw, PREVIEW_H - PREVIEW_H / 2, 8, 0xFF000000 | WALLS[j][1], 0xFF000000 | WALLS[j][2]);
			if (s.wall == j)
				rframe(c, wx - 3, py - 3, pw + 6, PREVIEW_H + 6, 10, 2, a->t.accent);
			if (hit(a, wx, py, pw, PREVIEW_H))
				s.wall = j, save(s);
		}
		break;
	}
	case CARD_SYSTEM: {
		struct sz_info i = {0};
		char used[32], total[32], figure[48];
		SYS(SYS_INFO, &i);
		fmt(figure, sizeof figure, "%lu%%", busy_share(&i));
		meter(a, c, x, y, w, L("İşlemci"), busy_share(&i), 100, figure);
		size_text(used, sizeof used, i.mem_total - i.mem_free);
		size_text(total, sizeof total, i.mem_total);
		fmt(figure, sizeof figure, "%s / %s", used, total);
		meter(a, c, x, y + METER, w, L("Bellek"), i.mem_total - i.mem_free, i.mem_total, figure);
		if (i.has_disk) {
			size_text(used, sizeof used, i.disk_used);
			size_text(total, sizeof total, i.disk_total);
			fmt(figure, sizeof figure, "%s / %s", used, total);
			meter(a, c, x, y + 2 * METER, w, L("Disk"), i.disk_used, i.disk_total, figure);
		} else {
			meter(a, c, x, y + 2 * METER, w, L("Disk"), 0, 1, L("Disk takılı değil"));
		}
		break;
	}
	}
}
