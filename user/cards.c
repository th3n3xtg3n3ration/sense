// The cards of the settings. The settings window and the chat draw them with this code,
// and a click in either one changes the same file.
#include "cards.h"
#include "ask.h"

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
	[CARD_PROGRAMS] = {"programs", {}, {}}, [CARD_REMINDERS] = {"reminders", {}, {}}, [CARD_KERNEL] = {"kernel", {}, {}}, [CARD_FILES] = {"files", {}, {}}, [CARD_TRAIL] = {"trail", {}, {}}, [CARD_SENT] = {"sent", {}, {}}, [CARD_HABITS] = {"habits", {}, {}}, [CARD_HOME] = {"home", {}, {}}, [CARD_SOUND] = {"sound", {}, {}},  // By PHRASE, see card_find.
};
static const char *const TITLE[CARDS] = {N("Görünüm"), N("Duvar kâğıdı"), N("Dil"), N("Klavye"), N("Yazı önerisi"), N("Sistem"), N("Çalışan programlar"), N("Hatırlatıcılar"), N("Çekirdek"), N("Belgeler"), N("İz"), N("Dışarı giden"), N("Alışkanlıklar"), N("Evdeki bilgisayarlar"), N("Ses")};
static const char *const SAY[CARDS] = {N("Görünümü buradan değiştirebilirsin:"), N("Duvar kâğıdını buradan seçebilirsin:"),
					N("Dili buradan değiştirebilirsin:"), N("Klavyeyi buradan değiştirebilirsin:"),
					N("Yazı önerisini buradan açıp kapatabilirsin:"), N("Sistemin durumu şu an:"),
					N("Şu an çalışan programlar:"), N("Bekleyen hatırlatıcılar:"), N("Çekirdeğin yapay zekânın yazdığı parçası:"), N("Belgelerin:"), N("En son okunan ve değişenler, altında başlatan cümle:"), N("İnternete en son gidenler, altında başlatan cümle:"), N("Sık açtıkların. Yalnız boş çubukta sana hazır dururlar:"), N("Evindeki bilgisayarlar. Belgelerin hepsinde aynı kalır:"), N("Sesi buradan ayarlayabilirsin:")};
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

static int any_in(const char *t, const char *const *list, int n)
{
	for (int i = 0; i < n; i++)
		if (strstr(t, list[i]))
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
	static const char *const PART[] = {"cekirdek parca", "cekirdegin parca", "cekirdekte ne", "kernel part", "part of the kernel", "in the kernel"};
	static const char *const DOCS[] = {"belgelerimde ne", "belgelerimi g", "belgelerim", "dosyalarim", "dosyalarimi g", "in my documents", "my files", "my documents"};
	static const char *const REMIND[] = {"hatirlatici", "hatirlatmalar", "reminders"};
	static const char *const NEW[] = {"kur", "ekle", "add", "set", "yeni", "new", "nedir", "hangi", "which", "why", "neden", "en"};
	static const char *const READ_[] = {"kim okudu", "ne okudu", "neler okundu", "ne okundu", "kim degistirdi", "who read", "what was read", "who changed", "izi goster", "show the trail"};
	static const char *const SENT[] = {"internete ne g", "nereye ne g", "disari ne g", "disariya ne g", "ne gonderildi", "neler gonderildi", "what was sent", "what went out", "sent to the internet"};
	for (int i = 0; i < LEN(READ_); i++)
		if (strstr(f, READ_[i]))
			return CARD_TRAIL;
	for (int i = 0; i < LEN(SENT); i++)
		if (strstr(f, SENT[i]))
			return CARD_SENT;
	if ((strstr(f, "aliskanlik") || strstr(f, "habits")) && !strstr(f, " sil") && !strstr(f, "kapat") && !strstr(f, "delete") && !strstr(f, "clear") && !strstr(f, " off") && !strstr(f, "nedir") && !strstr(f, "why") && !strstr(f, "neden"))
		return CARD_HABITS;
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
		for (int i = 0; i < LEN(PART); i++)
			if (strstr(f, PART[i]))
				return CARD_KERNEL;
		int spaces = 0;
		for (const char *p = f; *p; p++)
			spaces += *p == ' ';
		for (int i = 0; i < LEN(DOCS) && spaces < 6 && !has_any(f, STOP, LEN(STOP), 1); i++)
			if (strstr(f, DOCS[i]))
				return CARD_FILES;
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

const char *card_more(int card) { return card == CARD_REMINDERS || card == CARD_KERNEL || card == CARD_TRAIL || card == CARD_SENT || card == CARD_HABITS || card == CARD_HOME ? NULL : card == CARD_PROGRAMS ? "tasks" : card == CARD_FILES ? "files" : "settings"; }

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
	int ty = (LINE - text_h(F_UI)) / 2, right = x + w - PAD;
	char s[120], size[32];
	read_runs();
	if (now_us() > sure_end)
		sure = 0;
	for (int i = 0; i < nruns; i++, y += LINE) {
		struct run *r = &runs[i];
		size_text(size, sizeof size, r->pages * 4096);
		fmt(s, sizeof s, L("%%%d"), r->share);
		text_fit(c, F_UI, x + PAD, y + ty, w - 2 * PAD - 270, r->name, a->t.text);
		text(c, F_UI, right - 210 - text_w(F_UI, s), y + ty, s, a->t.muted);
		text(c, F_UI, right - 120 - text_w(F_UI, size), y + ty, size, a->t.muted);
		// What is not saved is lost, and there is no way back. So the first click only asks.
		if (word_right(a, c, right + GAP, y, sure == r->pid ? L("Emin misin?") : L("Durdur"), sure == r->pid ? a->t.danger : a->t.accent)) {
			if (sure != r->pid)
				sure = r->pid, sure_end = now_us() + 8000000;  // Long enough to read the question slowly.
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
		int other = d.day != now.day || d.month != now.month || d.year != now.year, ty = y + (LINE - text_h(F_UI)) / 2;
		figure_at(&p);
		if (other)
			fmt(s, sizeof s, "%d %s %02d:%02d  %s", d.day, L(MONTHS[d.month - 1]), d.hour, d.minute, p);
		else
			fmt(s, sizeof s, "%02d:%02d  %s", d.hour, d.minute, p);
		text_fit(c, F_UI, x + PAD, ty, w - 2 * PAD - 60, s, a->t.text);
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

// The files in a folder. A click opens a file, or goes into a folder.
#define DOCS_DIR "/documents"
static struct doc { u32 kind; u64 size, when; char name[NAME_MAX]; } docs[ROWS];
static int ndocs, more_docs;
static u64 docs_at;
static char docs_dir[PATH_MAX] = DOCS_DIR;

static int inside(void) { return strcmp(docs_dir, DOCS_DIR) != 0; }  // In a folder below: one row leads back.

static void read_docs(void)
{
	static char t[8192];
	if (docs_at && now_us() - docs_at < 2000000)
		return;
	printed((const char *[]){"ls", "--raw", docs_dir, NULL}, t, sizeof t);
	ndocs = more_docs = 0;
	for (int kind = KIND_DIR; kind; kind = kind == KIND_DIR ? KIND_FILE : 0)  // Folders first.
		for (const char *l = t, *e; (e = strchr(l, '\n')); l = e + 1) {
			const char *p = l;
			struct doc d = {0};
			d.kind = (u32)figure_at(&p), d.size = figure_at(&p), d.when = figure_at(&p);
			strlcpy(d.name, p, MIN((u64)(e - p) + 1, sizeof d.name));
			if ((int)d.kind == kind && ndocs < ROWS - inside())
				docs[ndocs++] = d;
			else
				more_docs += (int)d.kind == kind;
		}
	docs_at = now_us();
}

static void open_doc(const struct doc *d)
{
	char path[PATH_MAX];
	u64 n = strlen(d->name);
	if (fmt(path, sizeof path, "%s/%s", docs_dir, d->name) >= (int)sizeof path)
		return;
	if (d->kind == KIND_DIR) {
		strlcpy(docs_dir, path, sizeof docs_dir), docs_at = 0;
		return;
	}
	int app = n > 3 && !strcmp(d->name + n - 3, ".js"), pic = n > 4 && !strcmp(d->name + n - 4, ".bmp");
	const char *with = app ? "app" : pic ? "paint" : "editor";
	char program[40];
	fmt(program, sizeof program, "/programs/%s", with);
	spawn(program, (const char *[]){with, path, NULL}, (int[]){-1, -1, -1}, SPAWN_DETACH);
}

static void files_draw(struct app *a, struct canvas *c, int x, int y, int w)
{
	char s[120], size[32];
	struct date now = today();
	int right = x + w - PAD, ty = (LINE - text_h(F_UI)) / 2, sy = (LINE - text_h(F_SMALL)) / 2;
	read_docs();
	for (int i = -inside(); i < ndocs; i++, y += LINE) {
		const struct doc *d = i < 0 ? NULL : &docs[i];
		if (over(a, x + PAD - GAP, y, w - 2 * PAD + 2 * GAP, LINE))
			rrect(c, x + PAD - GAP, y, w - 2 * PAD + 2 * GAP, LINE, 8, a->t.hover);
		icon(c, d && d->kind == KIND_FILE ? I_FILE : I_FOLDER, (float)(x + PAD), (float)(y + (LINE - 16) / 2), 16, d && d->kind == KIND_FILE ? a->t.muted : a->t.accent);
		text_fit(c, F_UI, x + PAD + 28, y + ty, w - 2 * PAD - 220, d ? d->name : L("Geri"), a->t.text);
		if (d && d->kind == KIND_FILE) {
			struct date t = date_of(d->when);
			if (t.day == now.day && t.month == now.month && t.year == now.year)
				fmt(s, sizeof s, "%02d:%02d", t.hour, t.minute);
			else
				fmt(s, sizeof s, "%d %s", t.day, L(MONTHS[t.month - 1]));
			size_text(size, sizeof size, d->size);
			text(c, F_SMALL, right - text_w(F_SMALL, s), y + sy, s, a->t.muted);
			text(c, F_SMALL, right - 84 - text_w(F_SMALL, size), y + sy, size, a->t.muted);
		}
		if (hit(a, x + PAD - GAP, y, w - 2 * PAD + 2 * GAP, LINE)) {
			if (d) {
				struct doc chosen = *d;
				open_doc(&chosen);
			} else {
				u64 k = strlen(docs_dir);
				while (k && docs_dir[k] != '/')
					k--;
				docs_dir[k] = 0, docs_at = 0;
			}
			a->again = 1;
			return;
		}
	}
	if (ndocs && !more_docs)
		return;
	fmt(s, sizeof s, ndocs ? L("%d dosya daha var") : L("Burada dosya yok"), more_docs);
	text_fit(c, F_SMALL, x + PAD, y + sy, w - 2 * PAD, s, a->t.muted);
}

// The part of the kernel that the model writes. Its program tells what it does, piece by
// piece, and the card shows the newest code and what the kernel makes of it.
#define CODE_ROWS 20
static struct {
	int pid, from, n, tries, ended, taken;
	char raw[8000], *code, *why;
	u64 placed, looked;
	u32 there, state, paces, without_us, with_us;
	char fault[80];
} kn;

void card_kernel(const char *wish)
{
	int p[2];
	if (kn.pid)
		SYS(SYS_KILL, kn.pid), SYS(SYS_WAIT, kn.pid, 200), close(kn.from);
	memset(&kn, 0, sizeof kn);
	if (SYS(SYS_PIPE, p) < 0)
		return;
	kn.pid = spawn("/programs/kernel", (const char *[]){"kernel", "write", "--raw", wish, NULL}, (int[]){-1, p[1], -1}, 0);
	close(p[1]);
	kn.from = p[0];
	if (kn.pid <= 0)
		close(p[0]), kn.pid = 0, kn.ended = 'F';
}

static void kernel_read(void)
{
	char t[200];
	while (kn.pid) {
		i64 k = read_wait(kn.from, kn.raw + kn.n, sizeof kn.raw - 1 - (u64)kn.n, 1);
		if (k == E_TIMEOUT)
			break;
		if (k <= 0) {
			close(kn.from), SYS(SYS_WAIT, kn.pid, 200), kn.pid = 0;
			if (!kn.ended)
				kn.ended = 'F';
			break;
		}
		// The pieces are cut with zeros, so what was read before is not looked at again.
		char *p = kn.raw + kn.n;
		for (kn.n += (int)k; p < kn.raw + kn.n; p++) {
			if (p > kn.raw && p[-1] == 1) {
				if (*p == 'W')
					kn.tries++;
				else if (*p == 'C')
					kn.code = p + 1;
				else if (*p == 'E')
					kn.why = p + 1;
				else if (*p == 'K' || *p == 'F')
					kn.ended = *p, kn.placed = now_us();
				p[-1] = 0;
			}
		}
		kn.raw[kn.n] = 0;
	}
	if (kn.pid || now_us() - kn.looked < 1000000)
		return;
	kn.looked = now_us();
	printed((const char *[]){"kernel", "--raw", NULL}, t, sizeof t);
	const char *p = t;
	kn.there = figure_at(&p), kn.state = figure_at(&p), kn.paces = figure_at(&p), kn.without_us = figure_at(&p), kn.with_us = figure_at(&p);
	strlcpy(kn.fault, p, sizeof kn.fault);
	for (char *e = kn.fault; *e; e++)
		if (*e == '\n')
			*e = 0;
}

static int code_rows(void)
{
	int n = 0;
	for (const char *p = kn.code; p && *p && *p != 1; p++)
		n += *p == '\n' && p[1] && p[1] != 1 && p[1] != '\n';
	return kn.code ? MIN(n + 1, CODE_ROWS) : 0;
}

static int code_h(void) { return code_rows() ? code_rows() * (text_h(F_MONO) + 4) + 2 * GAP + GAP : 0; }

// Is there a small line under the state: the last mistake, or the waits that were measured?
static int kernel_more(void)
{
	return kn.pid || kn.ended == 'F' ? kn.why && (kn.tries > 1 || !kn.pid) : kn.there && kn.with_us + kn.without_us >= 200;
}

static void kernel_draw(struct app *a, struct canvas *c, int x, int y, int w)
{
	char s[200] = "", more[200] = "";
	int bad = 0, in = kn.there && kn.ended != 'F' && !kn.taken && (kn.state == RULE_TRIAL || kn.state == RULE_KEPT), lh = text_h(F_MONO) + 4;
	kernel_read();
	u64 on = (now_us() - kn.placed) / 1000000;
	if (kn.pid)
		fmt(s, sizeof s, kn.tries < 2 ? L("Zekâ yazıyor") : L("Zekâ düzeltiyor, %d. deneme"), kn.tries), strlcpy(more, kn.why && kn.tries > 1 ? kn.why : "", sizeof more);
	else if (kn.ended == 'F')
		strlcpy(s, L("Bunu yazamadım. Daha kısa ve açık söyle."), sizeof s), strlcpy(more, kn.why ? kn.why : "", sizeof more), bad = 1;
	else if (kn.taken)
		strlcpy(s, L("Çekirdekten çıkarıldı"), sizeof s);
	else if (!kn.there)
		strlcpy(s, L("Çekirdekte sonradan yazılmış parça yok"), sizeof s);
	else if (kn.state == RULE_TRIAL)
		fmt(s, sizeof s, on < 8 ? L("Çekirdekte deneniyor, %d saniye kaldı") : L("Çekirdekte deneniyor"), (int)(8 - on));
	else if (kn.state == RULE_KEPT)
		strlcpy(s, kn.paces ? L("Parça yerinde, internet hızını ayarlıyor") : L("Parça yerinde kaldı, kimseyi bekletmedi"), sizeof s);
	else
		fmt(s, sizeof s, L("Çekirdek parçayı attı: %s"), kn.fault[0] ? kn.fault : L("öbür programları bekletti")), bad = 1;
	if (!more[0] && kn.with_us + kn.without_us >= 200)
		fmt(more, sizeof more, L("Programlar parçasız %u.%u ms, parçayla %u.%u ms bekledi\n"), kn.without_us / 1000, kn.without_us / 100 % 10, kn.with_us / 1000, kn.with_us / 100 % 10);
	if (code_rows()) {
		int h = code_h() - GAP, ty = y + GAP;
		const char *p = kn.code;
		rrect(c, x + PAD, y, w - 2 * PAD, h, 8, a->t.bg);
		for (int i = 0; i < code_rows(); i++, ty += lh) {
			char l[120];
			int k = 0;
			while (*p == '\n')
				p++;
			for (; *p && *p != '\n' && *p != 1; p++)
				if (k < (int)sizeof l - 1)
					l[k++] = *p;
			l[k] = 0;
			text_fit(c, F_MONO, x + PAD + GAP, ty, w - 2 * PAD - 2 * GAP, l, a->t.text);
		}
		y += code_h();
	}
	text_fit(c, F_UI, x + PAD, y + (LINE - text_h(F_UI)) / 2, w - 2 * PAD - 80, s, bad ? a->t.danger : a->t.text);
	if (in && !kn.pid && word_right(a, c, x + w - PAD + GAP, y, L("Çıkar"), a->t.accent)) {
		printed((const char *[]){"kernel", "off", NULL}, s, sizeof s);
		kn.taken = 1, kn.looked = 0, a->again = 1;
	}
	for (char *e = more; *e; e++)
		if (*e == '\n' || *e == 1)
			*e = 0;
	if (kernel_more())
		text_fit(c, F_SMALL, x + PAD, y + LINE, w - 2 * PAD, more, a->t.muted);
}

// The trail: what a program did, and under it the sentence of the person that began it.
#define TRACE_H 48
static struct trace_list { struct sz_trace t[5]; int n, more; u64 at; } traces[2];

static struct trace_list *read_traces(int sent)
{
	static char t[4096];
	struct trace_list *r = &traces[sent];
	if (r->at && now_us() - r->at < 2000000)
		return r;
	printed((const char *[]){"trail", sent ? "--sent" : "--raw", NULL}, t, sizeof t);
	r->n = r->more = 0;
	for (char *l = t, *e; (e = strchr(l, '\n')); l = e + 1) {
		const char *p = l + (*l == '+');
		*e = 0;
		if (*l == '+') {
			r->more = (int)figure_at(&p);
			continue;
		}
		if (r->n == LEN(r->t))
			continue;
		struct sz_trace *o = &r->t[r->n];
		memset(o, 0, sizeof *o);
		o->unix_s = figure_at(&p), o->kind = (u32)figure_at(&p), o->out = figure_at(&p), o->in = figure_at(&p), o->ip = (u32)figure_at(&p), o->cause = (u32)figure_at(&p);
		char *f[3] = {strchr(l, '\t')};
		for (int i = 1; i < 3 && f[i - 1]; i++)
			f[i] = strchr(f[i - 1] + 1, '\t');
		if (!f[0] || !f[1] || !f[2])
			continue;
		*f[1] = *f[2] = 0;
		strlcpy(o->name, f[0] + 1, sizeof o->name), strlcpy(o->text, f[1] + 1, sizeof o->text), strlcpy(o->why, f[2] + 1, sizeof o->why);
		r->n++;
	}
	r->at = now_us();
	return r;
}

static void trail_draw(struct app *a, struct canvas *c, int x, int y, int w, int sent)
{
	struct trace_list *r = read_traces(sent);
	char s[400], what[300], where[PATH_MAX];
	for (int i = 0; i < r->n; i++, y += TRACE_H) {
		const struct sz_trace *t = &r->t[i];
		struct date d = date_of(t->unix_s);
		int top = y + (TRACE_H - text_h(F_UI) - text_h(F_SMALL) - 2) / 2;
		trail_words(t, where, what, sizeof what);
		fmt(s, sizeof s, "%02d:%02d", d.hour, d.minute);
		text(c, F_SMALL, x + w - PAD - text_w(F_SMALL, s), top + 2, s, a->t.muted);
		fmt(s, sizeof s, "%s  %s", t->name, what);
		text_fit(c, F_UI, x + PAD, top, w - 2 * PAD - 56, s, a->t.text);
		if (t->why[0])
			fmt(s, sizeof s, L("“%s”"), t->why);
		else
			strlcpy(s, t->cause ? L("çok eski bir cümle") : L("bir cümleyle başlamadı"), sizeof s);
		text_fit(c, F_SMALL, x + PAD, top + text_h(F_UI) + 2, w - 2 * PAD, s, a->t.muted);
	}
	if (r->n && !r->more)
		return;
	fmt(s, sizeof s, r->n ? L("%d kayıt daha var. Hepsi terminalde: trail") : L("Kayıt yok"), r->more);
	text_fit(c, F_SMALL, x + PAD, y + (LINE - text_h(F_SMALL)) / 2, w - 2 * PAD, s, a->t.muted);
}

// What the person opens often, how many times, and the two ways to be rid of the list.
static struct { char what[6][PATH_MAX]; int times[6], n, off; u64 at; } ha;

static void read_habits(void)
{
	static char t[2048];
	if (ha.at && now_us() - ha.at < 2000000)
		return;
	printed((const char *[]){"habits", "--raw", NULL}, t, sizeof t);
	ha.off = !strncmp(t, "off", 3), ha.n = 0, ha.at = now_us();
	for (char *l = strchr(t, '\n'), *e; l && (e = strchr(l + 1, '\n')) && ha.n < LEN(ha.what); l = e) {
		const char *p = l + 1;
		*e = 0;
		ha.times[ha.n] = (int)figure_at(&p);
		while (*p == ' ')
			p++;
		strlcpy(ha.what[ha.n++], p, PATH_MAX);
	}
}

static void habits_draw(struct app *a, struct canvas *c, int x, int y, int w)
{
	char s[80];
	read_habits();
	for (int i = 0; i < ha.n; i++, y += LINE) {
		const char *name = ha.what[i];
		for (int k = 0; k < LEN(APPS); k++)
			if (!strcmp(APPS[k].name, name))
				name = L(APPS[k].title);
		name += !strncmp(name, "/documents/", 11) ? 11 : 0;
		fmt(s, sizeof s, L("%d kez"), ha.times[i]);
		text(c, F_SMALL, x + w - PAD - text_w(F_SMALL, s), y + (LINE - text_h(F_SMALL)) / 2, s, a->t.muted);
		text_fit(c, F_UI, x + PAD, y + (LINE - text_h(F_UI)) / 2, w - 2 * PAD - 70, name, a->t.text);
	}
	const char *turn = ha.off ? L("Listeyi aç") : L("Sil ve kapat"), *what = NULL;
	if (!ha.n)
		text_fit(c, F_SMALL, x + PAD, y + (LINE - text_h(F_SMALL)) / 2, w - 2 * PAD - 120, ha.off ? L("Liste kapalı, hiçbir şey yazılmıyor") : L("Liste boş"), a->t.muted);
	else if (word_right(a, c, x + PAD + text_w(F_SMALL, L("Listeyi sil")) + GAP, y, L("Listeyi sil"), a->t.accent))
		what = "clear";
	if (word_right(a, c, x + w - PAD + GAP, y, turn, a->t.accent))
		what = ha.off ? "on" : "off";
	if (what) {
		printed((const char *[]){"habits", what, NULL}, s, sizeof s);
		ha.at = 0, a->again = 1;
	}
}

// The machines at home. Adding one is a program of its own (home.c), which tells how it goes and
// waits for the answer of the person. Only a click here gives it one.
#define HOME_ROWS 8
static struct {
	int pid, to, from, n, state;  // The state is the letter that the program sent last, or 'Y' after the click.
	char in[300], word[200];
	struct { char name[40]; u64 ago; } peer[HOME_ROWS];
	int npeers;
	u64 at, sync_end;
} hm;

static int an_address(const char *s)
{
	int dots = 0, n = 0;
	for (; *s; s++, n++)
		if (*s == '.')
			dots++;
		else if (*s < '0' || *s > '9')
			return 0;
	return dots == 3 && n >= 7 && n <= 15;
}

int card_home_wish(const char *words)
{
	static const char *const WHAT[] = {"bilgisayar", "computer", "machine"}, *const WHERE[] = {"evde", "evim", "obur", "baska", "home", "other", "second", "ikinci"};
	static const char *const ADD[] = {" ekle", " bagla", " tanit", " add", " connect", " pair"}, *const SAME[] = {" esitle", " sync"};
	static const char *const OTHER[] = {"?", "/", ".txt", "why", "neden", "nasil", " how", "nedir", "what is"};
	char f[100], t[101];
	if (an_address(words))
		return hm.state == 'W' || hm.state == 'F' ? HOME_ADD : 0;
	if (strlen(words) > 70)
		return 0;
	fold(words, f, sizeof f);
	fmt(t, sizeof t, " %s", f);
#define ANY(list) any_in(t, list, LEN(list))
	if (!ANY(WHAT) || !ANY(WHERE) || ANY(OTHER))
		return 0;
	int few = 0;
	for (const char *p = t; *p; p++)
		few += *p == ' ';
	return ANY(ADD) ? HOME_ADD : ANY(SAME) ? HOME_SYNC : few <= 6 && (strstr(t, "evdeki bilgisayar") || strstr(t, "computers at home") || strstr(t, "machines at home") || strstr(t, "home computers")) ? HOME_LIST : 0;
#undef ANY
}

static void home_end(void)
{
	if (!hm.pid)
		return;
	SYS(SYS_KILL, hm.pid), SYS(SYS_WAIT, hm.pid, 200);
	close(hm.to), close(hm.from);
	hm.pid = 0;
}

void card_home(int wish, const char *words)
{
	int in[2], out[2];
	const char *address = words && an_address(words) ? words : NULL;
	hm.at = 0;
	if (wish == HOME_SYNC) {
		spawn("/programs/home", (const char *[]){"home", "sync", NULL}, (int[]){-1, -1, -1}, SPAWN_DETACH);
		hm.sync_end = now_us() + 4000000;
	}
	if (wish != HOME_ADD)
		return;
	home_end();
	hm.state = hm.n = 0;
	if (SYS(SYS_PIPE, in) < 0)
		return;
	if (SYS(SYS_PIPE, out) < 0) {
		close(in[0]), close(in[1]);
		return;
	}
	hm.pid = spawn("/programs/home", address ? (const char *[]){"home", "add", address, "--raw", NULL} : (const char *[]){"home", "add", "--raw", NULL}, (int[]){in[0], out[1], -1}, 0);
	close(in[0]), close(out[1]);
	hm.to = in[1], hm.from = out[0], hm.state = 'S';
	if (hm.pid <= 0)
		close(hm.to), close(hm.from), hm.pid = 0, hm.state = 'F', strlcpy(hm.word, "home", sizeof hm.word);
}

static void home_read(void)
{
	static char t[1024];
	while (hm.pid) {
		i64 k = read_wait(hm.from, hm.in + hm.n, sizeof hm.in - 1 - (u64)hm.n, 0);
		if (k == E_TIMEOUT)
			break;
		if (k <= 0) {
			home_end();
			if (hm.state != 'T' && hm.state != 'F')
				hm.state = 'F', strlcpy(hm.word, L("Eklenmedi"), sizeof hm.word);
			hm.at = 0;
			break;
		}
		hm.n += (int)k, hm.in[hm.n] = 0;
		for (char *e; (e = strchr(hm.in, '\n'));) {
			*e = 0;
			if (hm.in[0])
				hm.state = hm.in[0], strlcpy(hm.word, hm.in + 1, sizeof hm.word);
			hm.n -= (int)(e + 1 - hm.in);
			memmove(hm.in, e + 1, (u64)hm.n + 1);
		}
		if (hm.n == (int)sizeof hm.in - 1)
			hm.n = 0;
	}
	if (hm.at && now_us() - hm.at < 3000000)
		return;
	hm.at = now_us(), hm.npeers = 0;
	printed((const char *[]){"home", "--raw", NULL}, t, sizeof t);
	for (char *l = t, *e; (e = strchr(l, '\n')) && hm.npeers < HOME_ROWS; l = e + 1) {
		const char *p = l + 1;
		*e = 0;
		if (*l != 'P')
			continue;
		hm.peer[hm.npeers].ago = figure_at(&p);
		strlcpy(hm.peer[hm.npeers++].name, p, sizeof hm.peer->name);
	}
}

static int home_busy(void) { return hm.state && hm.state != 'T'; }

static int home_height(void)
{
	if (!hm.at)
		home_read();
	int rows = hm.state == 'C' ? 3 : home_busy() ? 1 + (hm.state == 'W') * 2 : MAX(1, hm.npeers);
	return rows * LINE + GAP + CTL;
}

static void home_draw(struct app *a, struct canvas *c, int x, int y, int w)
{
	char s[200];
	int right = x + w - PAD, ty = (LINE - text_h(F_UI)) / 2, foot;
	home_read();
	foot = y + home_height() - CTL;
	struct canvas whole = a->c;  // The buttons draw into the part of the window that the card is in.
	a->c = *c;
	if (hm.state == 'C') {
		fmt(s, sizeof s, "%c%c%c %c%c%c", hm.word[0], hm.word[1], hm.word[2], hm.word[3], hm.word[4], hm.word[5]);
		text(c, F_BIG, x + (w - text_w(F_BIG, s)) / 2, y + (2 * LINE - text_h(F_BIG)) / 2, s, a->t.text);
		text_fit(c, F_UI, x + PAD, y + 2 * LINE + ty, w - 2 * PAD, L("Öbür ekranda da bu rakamlar mı var? Değilse Farklı de."), a->t.muted);
		if (button_right(a, &right, foot, L("Aynı"), B_MAIN))
			write(hm.to, "y\n", 2), hm.state = 'Y';
		else if (button_right(a, &right, foot, L("Farklı"), B_DANGER))
			write(hm.to, "n\n", 2);
	} else if (home_busy()) {
		if (hm.state == 'W') {
			text(c, F_UI, x + PAD, y + ty, L("Bu bilgisayarın adresi"), a->t.text);
			text(c, F_BOLD, right - text_w(F_BOLD, hm.word), y + ty, hm.word, a->t.text);
			text_fit(c, F_UI, x + PAD, y + LINE + ty, w - 2 * PAD, L("Öbür bilgisayarın sohbetine “öbür bilgisayarı ekle” yaz."), a->t.muted);
			text_fit(c, F_UI, x + PAD, y + 2 * LINE + ty, w - 2 * PAD, L("Sonra birinin sohbetine ötekinin adresini yaz."), a->t.muted);
		} else {
			text_fit(c, F_UI, x + PAD, y + ty, w - 2 * PAD, hm.state == 'F' ? hm.word : hm.state == 'Y' ? L("Öbür ekrandaki cevap bekleniyor") : L("Öbür bilgisayar aranıyor"), hm.state == 'F' ? a->t.danger : a->t.text);
		}
		if (hm.state == 'F' && button_right(a, &right, foot, L("Yeniden dene"), B_MAIN))
			card_home(HOME_ADD, NULL);
		else if (button_right(a, &right, foot, hm.state == 'F' ? L("Kapat") : L("Vazgeç"), B_PLAIN))
			home_end(), hm.state = 0;
	} else {
		if (!hm.npeers)
			text(c, F_UI, x + PAD, y + ty, L("Henüz başka bilgisayar yok"), a->t.muted);
		for (int i = 0; i < hm.npeers; i++) {
			u64 ago = hm.peer[i].ago;
			if (now_us() < hm.sync_end)
				strlcpy(s, L("eşitleniyor"), sizeof s);
			else if (!ago)
				strlcpy(s, L("henüz eşitlenmedi"), sizeof s);
			else if (ago < 120)
				strlcpy(s, L("şimdi eşitlendi"), sizeof s);
			else if (ago < 7200)
				fmt(s, sizeof s, L("%d dakika önce eşitlendi"), (int)(ago / 60));
			else
				fmt(s, sizeof s, L("%d saat önce eşitlendi"), (int)(ago / 3600));
			int sw = text_w(F_UI, s);
			text_fit(c, F_UI, x + PAD, y + i * LINE + ty, w - 2 * PAD - sw - PAD, hm.peer[i].name, a->t.text);
			text(c, F_UI, right - sw, y + i * LINE + ty, s, a->t.muted);
		}
		if (hm.npeers && button_right(a, &right, foot, L("Şimdi eşitle"), B_MAIN))
			card_home(HOME_SYNC, NULL);
		else if (button_right(a, &right, foot, L("Bilgisayar ekle"), hm.npeers ? B_PLAIN : B_MAIN))
			card_home(HOME_ADD, NULL);
	}
	a->c = whole;
	a->again |= hm.pid != 0 && hm.state == 'S';
}

int card_height(int card, int w)
{
	(void)w;
	if (card == CARD_HOME)
		return home_height();
	if (card == CARD_HABITS) {
		if (!ha.at)
			read_habits();
		return (ha.n + 1) * LINE;
	}
	if (card == CARD_TRAIL || card == CARD_SENT) {
		struct trace_list *r = &traces[card == CARD_SENT];
		if (!r->at)
			read_traces(card == CARD_SENT);
		return r->n * TRACE_H + (!r->n || r->more) * LINE;
	}
	if (card == CARD_FILES) {
		if (!docs_at)
			read_docs();
		return (inside() + ndocs + (!ndocs || more_docs)) * LINE;
	}
	if (card == CARD_KERNEL) {
		kernel_read();
		return code_h() + LINE + (kernel_more() ? text_h(F_SMALL) : 0);
	}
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
	char v[6][2] = {{'0' + s.lang, 0}, {'0' + s.dark, 0}, {'0' + s.us_keys, 0}, {'0' + s.wall, 0}, {'0' + s.suggest, 0}, {'0' + s.sound, 0}};
	const char *argv[] = {"settings", "--save", v[0], v[1], v[2], v[3], v[4], v[5], NULL};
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

const char *card_sound_wish(const char *words)
{
	static const char *const ABOUT[] = {" ses ", " sesi ", " sesini ", " volume", " sound ", " mute", " sessize ", " sustur "};
	static const char *const NOT[] = {"dosya", "file", " cal ", " play", " kaydet", " record", " why", " neden", " nedir", " what is", " uygulama", " app", ".", "/"};
	static const char *const LESS[] = {" kis ", " kisar", " azalt", " dusur", " down", " lower", " quieter", " softer"};
	static const char *const MORE[] = {" yukselt", " artir", " up ", " raise", " louder", " higher"};
	static const char *const NONE_[] = {" kapat", " sustur", " sessize", " mute", " off"}, *const AGAIN[] = {" unmute", " ac ", " acar ", " on "};
	static const char *const SEE[] = {" ayar", " goster", " setting", " show", " change", " degistir", " kac "};
	static char number[2];
	char f[80], t[84];
	if (strlen(words) > 60)
		return NULL;
	fold(words, f, sizeof f);
	int n = -1, few = 0;
	for (char *p = f; *p; p++) {
		if (*p == '?' || *p == '!' || *p == ',' || *p == '%' || *p == '\'' || (*p == '.' && !p[1]))
			*p = ' ';
		if (*p >= '0' && *p <= '9')
			n = MIN(MAX(n, 0) * 10 + *p - '0', 1000);
		few += *p != ' ' && (p == f || p[-1] == ' ');
	}
	fmt(t, sizeof t, " %s ", f);
	if (!any_in(t, ABOUT, LEN(ABOUT)) || any_in(t, NOT, LEN(NOT)) || few > 7)
		return NULL;
	if (n >= 0) {  // Up to 8 it is a step, and above that a part of a hundred.
		number[0] = (char)('0' + (n <= SOUND_STEPS ? n : MIN((n * SOUND_STEPS + 50) / 100, SOUND_STEPS)));
		return number;
	}
	return any_in(t, AGAIN, 1) ? "on" : any_in(t, NONE_, LEN(NONE_)) ? "off" : any_in(t, LESS, LEN(LESS)) ? "down" : any_in(t, MORE, LEN(MORE)) ? "up" : any_in(t, AGAIN, LEN(AGAIN)) ? "on" :
	       any_in(t, SEE, LEN(SEE)) || few == 1 ? "show" : NULL;
}

const char *card_sound(const char *wish)
{
	struct settings s = settings_load();
	int was = s.sound;
	if (!strcmp(wish, "show"))
		return card_say(CARD_SOUND);
	s.sound = !strcmp(wish, "up") ? MIN(was + 1, SOUND_STEPS) : !strcmp(wish, "down") ? MAX(was - 1, 0) : !strcmp(wish, "off") ? 0 : !strcmp(wish, "on") ? was ? MIN(was + 1, SOUND_STEPS) : 6 : *wish - '0';
	if (s.sound == was)
		return was ? L("Ses zaten böyle:") : L("Ses zaten kapalı:");
	save(s);
	return !s.sound ? L("Ses kapatıldı:") : !was ? L("Ses açıldı:") : s.sound > was ? L("Ses yükseltildi:") : L("Ses kısıldı:");
}

// Eight steps, each a little higher than the last. A click on one chooses it.
static void sound_draw(struct app *a, struct canvas *c, int x, int y, int w, struct settings s)
{
	char note[60];
	int none = SYS(SYS_SOUND, SOUND_LEFT) == E_NOENT, sx = x + w - PAD - SWITCH, sy = y + (ROW - CTL) / 2, one = SWITCH / SOUND_STEPS;
	fmt(note, sizeof note, "%s", none ? L("Bu bilgisayarda ses aygıtı yok") : L("Kapalı"));
	if (!none && s.sound)
		fmt(note, sizeof note, L("8 üzerinden %d"), s.sound);
	row(a, c, x, y, w, L("Ses"), note);
	if (none)
		return;
	for (int i = 0; i < SOUND_STEPS; i++) {
		int h = 8 + 3 * i, bx = sx + i * one;
		rrect(c, bx, sy + CTL - h, one - 4, h, 3, i < s.sound ? a->t.accent : over(a, bx, sy, one, CTL) ? a->t.muted : a->t.hover);
		if (hit(a, bx, sy, one, CTL))
			s.sound = i + 1, save(s), a->again = 1;
	}
	struct canvas whole = a->c;
	int right = sx - GAP;
	a->c = *c;
	if (button_right(a, &right, sy, s.sound ? L("Sustur") : L("Aç"), B_PLAIN))
		s.sound = s.sound ? 0 : 6, save(s), a->again = 1;
	a->c = whole;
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
	case CARD_SOUND: sound_draw(a, c, x, y, w, s); break;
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
	case CARD_KERNEL: kernel_draw(a, c, x, y, w); break;
	case CARD_FILES: files_draw(a, c, x, y, w); break;
	case CARD_HOME: home_draw(a, c, x, y, w); break;
	case CARD_HABITS: habits_draw(a, c, x, y, w); break;
	case CARD_TRAIL: case CARD_SENT: trail_draw(a, c, x, y, w, card == CARD_SENT); break;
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
