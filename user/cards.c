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
	[CARD_PROGRAMS] = {"programs", {}, {}}, [CARD_REMINDERS] = {"reminders", {}, {}},  // By PHRASE, see card_find.
};
static const char *const TITLE[CARDS] = {N("Görünüm"), N("Duvar kâğıdı"), N("Dil"), N("Klavye"), N("Yazı önerisi"), N("Sistem"), N("Çalışan programlar"), N("Hatırlatıcılar")};
static const char *const SAY[CARDS] = {N("Görünümü buradan değiştirebilirsin:"), N("Duvar kâğıdını buradan seçebilirsin:"),
					N("Dili buradan değiştirebilirsin:"), N("Klavyeyi buradan değiştirebilirsin:"),
					N("Yazı önerisini buradan açıp kapatabilirsin:"), N("Sistemin durumu şu an:"),
					N("Şu an çalışan programlar:"), N("Bekleyen hatırlatıcılar:")};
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
	// The two lists are asked for with whole phrases, because "program" alone is in many questions.
	static const char *const RUN[] = {"calisan program", "calisan uygulama", "acik program", "acik uygulama", "neler calisiyor", "ne calisiyor", "running program",
					  "running app", "is running", "open programs", "open apps", "program list"};
	static const char *const REMIND[] = {"hatirlatici", "hatirlatmalar", "reminders"};
	static const char *const NEW[] = {"kur", "ekle", "add", "set", "yeni", "new", "nedir", "hangi", "which", "why", "neden", "en"};
	int digit = 0;
	for (const char *p = f; *p; p++)
		digit |= *p >= '0' && *p <= '9';
	if (!digit && !has_any(f, NEW, LEN(NEW), 1)) {
		for (int i = 0; i < LEN(RUN); i++)
			if (strstr(f, RUN[i]))
				return CARD_PROGRAMS;
		for (int i = 0; i < LEN(REMIND); i++)
			if (strstr(f, REMIND[i]))
				return CARD_REMINDERS;
	}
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

const char *card_more(int card) { return card == CARD_REMINDERS ? NULL : card == CARD_PROGRAMS ? "tasks" : "settings"; }

// Runs a small program and gives what it printed. The chat itself sees neither the programs nor the
// reminders: each of these commands has just the one right that it needs.
static int printed(const char *const *argv, char *out, int max)
{
	char path[PATH_MAX];
	int p[2], n = 0, child;
	out[0] = 0;
	if (SYS(SYS_PIPE, p) < 0)
		return 0;
	fmt(path, sizeof path, "/programs/%s", argv[0]);
	child = spawn(path, argv, (int[]){-1, p[1], -1}, 0);
	close(p[1]);
	for (i64 k; child > 0 && n < max - 1 && (k = read_wait(p[0], out + n, (u64)(max - 1 - n), 400)) > 0;)
		n += (int)k;
	close(p[0]);
	out[n] = 0;
	if (child > 0 && SYS(SYS_WAIT, child, 200) == E_AGAIN)
		SYS(SYS_KILL, child), SYS(SYS_WAIT, child, 200);
	return child > 0;
}

// The rows of the two lists. They are read again every two seconds while a card is in view.
#define ROWS 8
static struct run { int pid; u64 pages, cpu, was; char name[32]; int share; } runs[ROWS];
static struct note { u64 when; char line[200]; } notes[ROWS];
static int nruns, nnotes, more_runs, more_notes, nown;
static u64 own_pages, runs_at, notes_at;

static u64 figure_at(const char **p)
{
	u64 v = 0;
	while (**p >= '0' && **p <= '9')
		v = v * 10 + (u64)(*(*p)++ - '0');
	*p += **p == ' ';
	return v;
}

static void read_runs(void)
{
	static const char *const OWN[] = {"kernel", "desktop", "shell", "model", "chat", "suggest", "index", "ps"};
	static char t[4096];
	struct run old[ROWS];
	int nold = nruns;
	u64 now = now_us(), past = now - runs_at;
	if (runs_at && past < 2000000)
		return;
	memcpy(old, runs, sizeof old);
	printed((const char *[]){"ps", "--raw", NULL}, t, sizeof t);
	nruns = more_runs = nown = 0, own_pages = 0;
	for (const char *l = t, *e; (e = strchr(l, '\n')); l = e + 1) {
		struct run r = {0};
		const char *p = l;
		int own = 0;
		r.pid = (int)figure_at(&p), r.pages = figure_at(&p), r.cpu = figure_at(&p);
		strlcpy(r.name, p, MIN((u64)(e - p) + 1, sizeof r.name));
		for (int i = 0; i < LEN(OWN); i++)
			own |= !strcmp(r.name, OWN[i]);
		if (own) {
			nown++, own_pages += r.pages;
			continue;
		}
		for (int i = 0; i < nold; i++)
			if (old[i].pid == r.pid && past)
				r.share = (int)((r.cpu - old[i].cpu) * 100 / past);
		if (nruns < ROWS)
			runs[nruns++] = r;
		else
			more_runs++;
	}
	runs_at = now;
}

static void read_notes(void)
{
	static char t[4096];
	if (notes_at && now_us() - notes_at < 2000000)
		return;
	printed((const char *[]){"remind", "--raw", NULL}, t, sizeof t);
	nnotes = more_notes = 0;
	for (const char *l = t, *e; (e = strchr(l, '\n')); l = e + 1) {
		if (nnotes == ROWS) {
			more_notes++;
			continue;
		}
		const char *p = l;
		struct note *n = &notes[nnotes++];
		n->when = figure_at(&p);
		strlcpy(n->line, l, MIN((u64)(e - l) + 1, sizeof n->line));
	}
	notes_at = now_us();
}

// A word at the right end of a row that can be clicked.
static int word_right(struct app *a, struct canvas *c, int x, int y, const char *s, u32 color)
{
	int w = text_w(F_SMALL, s) + 2 * GAP, in = over(a, x - w, y + 4, w, 24);
	if (in)
		rrect(c, x - w, y + 4, w, 24, 8, a->t.hover);
	text(c, F_SMALL, x - w + GAP, y + (LINE - text_h(F_SMALL)) / 2, s, color);
	return hit(a, x - w, y + 4, w, 24);
}

static void programs_draw(struct app *a, struct canvas *c, int x, int y, int w)
{
	static int sure;      // The program that was asked about, and until when the answer counts.
	static u64 sure_end;
	int ty = (LINE - text_h(F_MONO)) / 2, right = x + w - PAD;
	char s[120], size[32];
	read_runs();
	if (now_us() > sure_end)
		sure = 0;
	for (int i = 0; i < nruns; i++, y += LINE) {
		struct run *r = &runs[i];
		size_text(size, sizeof size, r->pages * 4096);
		fmt(s, sizeof s, L("%%%d"), r->share);
		text_fit(c, F_MONO, x + PAD, y + ty, w - 2 * PAD - 270, r->name, a->t.text);
		text(c, F_MONO, right - 210 - text_w(F_MONO, s), y + ty, s, a->t.muted);
		text(c, F_MONO, right - 120 - text_w(F_MONO, size), y + ty, size, a->t.muted);
		// What is not saved is lost, and there is no way back. So the first click only asks.
		if (word_right(a, c, right + GAP, y, sure == r->pid ? L("Emin misin?") : L("Durdur"), sure == r->pid ? a->t.danger : a->t.accent)) {
			if (sure != r->pid)
				sure = r->pid, sure_end = now_us() + 4000000;
			else {
				char pid[16];
				fmt(pid, sizeof pid, "%d", r->pid);
				printed((const char *[]){"kill", pid, NULL}, s, sizeof s);
				sure = 0, runs_at = 0;
			}
			a->again = 1;
		}
	}
	size_text(size, sizeof size, own_pages * 4096);
	if (more_runs)
		fmt(s, sizeof s, L("%d program daha, sistemin kendisi %s"), more_runs, size);
	else
		fmt(s, sizeof s, nruns ? L("Sistemin kendisi: %d program, %s") : L("Başka program yok. Sistemin kendisi: %d program, %s"), nown, size);
	text_fit(c, F_SMALL, x + PAD, y + (LINE - text_h(F_SMALL)) / 2, w - 2 * PAD, s, a->t.muted);
}

static void reminders_draw(struct app *a, struct canvas *c, int x, int y, int w)
{
	char s[200];
	struct date now = today();
	read_notes();
	for (int i = 0; i < nnotes; i++, y += LINE) {
		struct date d = date_of(notes[i].when);
		const char *p = notes[i].line;
		int other = d.day != now.day || d.month != now.month || d.year != now.year, ty = y + (LINE - text_h(F_MONO)) / 2;
		figure_at(&p);
		if (other)
			fmt(s, sizeof s, "%d %s %02d:%02d  %s", d.day, L(MONTHS[d.month - 1]), d.hour, d.minute, p);
		else
			fmt(s, sizeof s, "%02d:%02d  %s", d.hour, d.minute, p);
		text_fit(c, F_MONO, x + PAD, ty, w - 2 * PAD - 60, s, a->t.text);
		if (word_right(a, c, x + w - PAD + GAP, y, L("Sil"), a->t.accent)) {
			printed((const char *[]){"remind", "drop", notes[i].line, NULL}, s, sizeof s);
			notes_at = 0, a->again = 1;
		}
	}
	if (nnotes && !more_notes)
		return;
	fmt(s, sizeof s, nnotes ? L("%d hatırlatıcı daha var") : L("Yok. Şöyle yazabilirsin: 10 dakika sonra çayı hatırlat"), more_notes);
	text_fit(c, F_SMALL, x + PAD, y + (LINE - text_h(F_SMALL)) / 2, w - 2 * PAD, s, a->t.muted);
}

int card_height(int card, int w)
{
	(void)w;
	if (card == CARD_PROGRAMS) {
		if (!runs_at)
			read_runs();
		return (nruns + 1) * LINE;
	}
	if (card == CARD_REMINDERS) {
		if (!notes_at)
			read_notes();
		return (nnotes + (!nnotes || more_notes)) * LINE;
	}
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
	case CARD_PROGRAMS: programs_draw(a, c, x, y, w); break;
	case CARD_REMINDERS: reminders_draw(a, c, x, y, w); break;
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
