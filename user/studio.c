// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The studio. A person says what app they would like, the large model writes it
// as a small JavaScript program, and it opens at once. If it stops with an error,
// the model hears of it and tries again. The apps run in the program "app", which
// has no rights, so whatever the model writes can do no harm.
#include "assistant.h"
#include "gfx.h"
#include "mend.h"
#include "../mind/mind.h"

#define DIR_APPS "/documents/apps"
#define SIDE 214
#define ROW 32
#define ROOM 24000

asm(".section .rodata\n"
    "ex_focus: .incbin \"assets/apps/focus.js\"\n.byte 0\nex_bricks: .incbin \"assets/apps/bricks.js\"\n.byte 0\n"
    "ex_todo: .incbin \"assets/apps/todo.js\"\n.byte 0\nex_2048: .incbin \"assets/apps/2048.js\"\n.byte 0\n"
    "ex_galaxy: .incbin \"assets/apps/galaxy.js\"\n.byte 0\nex_tip: .incbin \"assets/apps/tip.js\"\n.byte 0\n.text\n");
extern const char ex_focus[], ex_bricks[], ex_todo[], ex_2048[], ex_galaxy[], ex_tip[];
static const struct { const char *name, *title, *code; } EXAMPLES[] = {
	{"focus", N("Odaklanma sayacı"), ex_focus}, {"bricks", N("Tuğla kırma"), ex_bricks}, {"2048", "2048", ex_2048},
	{"todo", N("Yapılacaklar"), ex_todo}, {"tip", N("Hesabı bölüş"), ex_tip}, {"galaxy", N("Galaksi"), ex_galaxy},
};
static const char *const IDEAS[] = {
	N("İki kişilik XOX oyunu"), N("Nefes egzersizi, büyüyüp küçülen bir daire"), N("Zar atan bir uygulama"), N("Renkli kalemlerle çizim tahtası"),
};

// What the model has to know to write an app.
static const char RULES[] =
	"You write small apps in plain JavaScript for an operating system. There is no browser: no document, window, canvas, HTML, "
	"import, async, setTimeout or regular expressions. Only these functions exist:\n"
	"app(\"Name\", width, height)  the first line of every app\n"
	"function draw() {}  you write this; it runs 30 times a second and draws everything\n"
	"function tap(x, y) {}  function key(k) {}  optional; k is \"a\", \" \", \"Enter\", \"ArrowLeft\", \"Backspace\"...\n"
	"clear(color)  rect(x, y, w, h, color, radius)  circle(x, y, r, color)  line(x1, y1, x2, y2, color, thickness)\n"
	"text(string, x, y, size, color, align)  y is the top, align is \"center\" or \"right\"\n"
	"box(string, x, y, w, h, color, textColor, size)  a rounded box with the text in its middle\n"
	"title(string)  a large text in the middle of the top; use it for the title or a message; keep y from 0 to 60 free for it\n"
	"const pressed = buttons([\"One\", \"Two\"], y)  a row of buttons over the whole width; gives the label that was just clicked, or null, so always keep it in a const; call it once in draw for each row, with y 60 or more apart\n"
	"button(label, x, y, w, h, color)  one button at a place; true in the moment it is clicked\n"
	"input(name, x, y, w, h, hint)  a text box; gives its text   setInput(name, text)\n"
	"down(k)  true while a key is held   save(value)   load(other)  other is for the first time\n"
	"random(1, 6)  is already a whole number from 1 to 6, add nothing to it   random()  a decimal from 0 to 1\n"
	"clock(seconds)  a time as text, like \"01:05\"   shuffle(list)  the same list in a new order\n"
	"note(hz, ms)  plays one tone, like note(880, 120); only in a tap, a key, a pressed button or when something happens, never in every draw\n"
	"Variables: width, height, mouseX, mouseY, mouseDown, dt (seconds since the last draw; to count time, add dt in draw)\n\n"
	"Rules: Keep the state in top-level let variables. draw() only shows them, so take random values in a button, tap or key, never freely in draw(). "
	"Nothing may overlap: things below each other need different y. "
	"Colors are like \"#3b82f6\" or \"white\". Make it complete, short and pretty. Answer with only the program in one ```javascript block.\n\n";

// One good example for each kind of app. The model gets the one that is most like
// the wish, because it is much better at changing a program than at inventing one.
asm(".section .rodata\n"
    "pat_card: .incbin \"assets/patterns/card.js\"\n.byte 0\n"
    "pat_dice: .incbin \"assets/patterns/dice.js\"\n.byte 0\n"
    "pat_timer: .incbin \"assets/patterns/timer.js\"\n.byte 0\n"
    "pat_quiz: .incbin \"assets/patterns/quiz.js\"\n.byte 0\n"
    "pat_board: .incbin \"assets/patterns/board.js\"\n.byte 0\n"
    "pat_motion: .incbin \"assets/patterns/motion.js\"\n.byte 0\n"
    "pat_game: .incbin \"assets/patterns/game.js\"\n.byte 0\n"
    "pat_drawing: .incbin \"assets/patterns/drawing.js\"\n.byte 0\n"
    "pat_list: .incbin \"assets/patterns/list.js\"\n.byte 0\n"
    ".text\n");
extern const char pat_card[], pat_dice[], pat_timer[], pat_quiz[], pat_board[], pat_motion[], pat_game[], pat_drawing[], pat_list[];
static const struct { const char *code, *words; } PATTERNS[] = {  // Beginnings of words, in both languages.
	{pat_dice, "dice die roll zar"},
	{pat_card, "coin guess card lucky random number count para at tahmin kart sans rastgele say"},
	{pat_quiz, "quiz question answer trivia capital learn flash vocabulary soru cevap yaris baskent bilgi ogren kelime"},
	{pat_board, "tic board chess checkers memory match grid player puzzle minesweeper sudoku xox tahta satranc dama hafiza oyuncu bulmaca mayin"},
	{pat_timer, "timer stopwatch clock countdown pomodoro alarm time minute second metronome kronometre sayac saat sure dakika saniye geri"},
	{pat_motion, "breath circle grow shrink animat star rain snow wave particle firework pendulum solar planet nefes daire canlandir yildiz yagmur kar dalga gezegen havai"},
	{pat_game, "game snake pong ball jump catch shoot space race fly bird dodge arrow brick oyun yilan top zipla yakala ucak uzay kus vur"},
	{pat_drawing, "draw paint pen sketch color brush pixel ciz boya kalem renk firca piksel resim"},
	{pat_list, "list todo note habit track expense budget shop book contact water diary calculat convert liste yapilacak not aliskan takip gider butce alisveris kitap gunluk su hesap cevir"},
};
static const char *pattern_for(const char *wish_)
{
	char w[400], t[24];
	int best = 0, most = 0;
	mind_fold(wish_, w, sizeof w);
	for (int i = 0; i < LEN(PATTERNS); i++) {
		int points = 0;
		for (const char *p = PATTERNS[i].words; *p;) {
			int n = 0;
			for (; *p && *p != ' '; p++)
				if (n < (int)sizeof t - 1)
					t[n++] = *p;
			t[n] = 0, p += *p == ' ';
			for (const char *at = w; (at = strstr(at, t)); at++)
				if (at == w || at[-1] == ' ') {
					points += n > 3 ? 3 : 2;
					break;
				}
		}
		if (points > most)
			most = points, best = i;
	}
	return PATTERNS[best].code;
}

static struct app a;
static struct zeka z;
static char code[ROOM], raw[ROOM], path[PATH_MAX], status[300], asked[400];
static int nraw, trouble, tries, mended, scroll, follow = 1, there;
static char good[ROOM];        // A program that ran, but did not look right.
static int polished;
static char before[ROOM];      // The program that a change began with.
enum { NEW, WRONG, UGLY, SAME };
static int child, from_child = -1, to_child = -1;
static char heard[400];
static int nheard;
static struct sz_stat mine[64];
static int nmine;

static void load_list(void)
{
	nmine = 0;
	for (int i = 0; nmine < LEN(mine) && SYS(SYS_LIST, DIR_APPS, i, &mine[nmine]) >= 0; i++) {
		u64 n = strlen(mine[nmine].name);
		nmine += n > 3 && !strcmp(mine[nmine].name + n - 3, ".js");
	}
}

static void say(const char *s, int bad) { strlcpy(status, s, sizeof status), trouble = bad; }

static void stop_child(void)
{
	if (from_child >= 0)
		close(from_child);
	if (to_child >= 0)
		close(to_child);
	if (child > 0)
		SYS(SYS_KILL, child), SYS(SYS_WAIT, child, 500);
	child = 0, from_child = to_child = -1, nheard = 0;
}

static void run_app(void)
{
	int p[2], up[2];
	stop_child();
	if (!path[0] || SYS(SYS_PIPE, p) < 0)
		return;
	if (SYS(SYS_PIPE, up) < 0) {
		close(p[0]), close(p[1]);
		return;
	}
	child = spawn("/programs/app", (const char *[]){"app", path, "try", NULL}, (int[]){up[0], p[1], -1}, 0);
	close(p[1]), close(up[0]);
	from_child = p[0], to_child = up[1];
	if (child < 0)
		say(error_text(child), 1), child = 0;
}

// The name of the file comes from the name of the app: "Tip Calculator" is tip-calculator.js.
static void name_it(void)
{
	char name[40];
	int n = 0;
	const char *p = strstr(code, "app(");
	for (p = p ? p + 5 : "app"; *p && *p != '"' && *p != '\'' && *p != '`' && *p != '\n' && n < 32; p++) {
		char c = *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p;
		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (u8)c >= 128)
			name[n++] = c;
		else if (n && name[n - 1] != '-')
			name[n++] = '-';
	}
	while (n && ((name[n - 1] & 0xC0) == 0xC0 || name[n - 1] == '-'))
		n--;
	name[n] = 0;
	struct sz_stat st;
	for (int i = 1; i < 100; i++) {
		fmt(path, sizeof path, i > 1 ? DIR_APPS "/%s-%d.js" : DIR_APPS "/%s.js", n ? name : "app", i);
		if (stat(path, &st) < 0)
			return;
	}
}

static int save_code(void)
{
	SYS(SYS_MKDIR, DIR_APPS);
	if (!path[0])
		name_it();
	int e = write_file(path, code, strlen(code));
	if (e < 0)
		say(error_text(e), 1);
	load_list();
	return e >= 0;
}

static void open_file(const char *p)
{
	u64 n;
	char *t = read_file(p, &n);
	if (!t)
		return;
	char *data = strstr(t, "\n//data: ");  // What the app has saved is not part of the program.
	if (data)
		data[1] = 0;
	strlcpy(code, t, sizeof code), strlcpy(path, p, sizeof path);
	free(t);
	scroll = 0, follow = 0, status[0] = 0, asked[0] = 0;
}

static void open_example(int i)
{
	struct sz_stat st;
	char p[PATH_MAX];
	fmt(p, sizeof p, DIR_APPS "/%s.js", EXAMPLES[i].name);
	SYS(SYS_MKDIR, DIR_APPS);
	if (stat(p, &st) < 0)
		write_file(p, EXAMPLES[i].code, strlen(EXAMPLES[i].code));
	load_list(), open_file(p), run_app();
}

static int working(void) { return z.busy; }

// The model mixes up some Turkish words: asked for a green background it painted the dice
// purple. So the wish gets the words that matter in English behind it.
static void in_english(const char *wish, char *out, int max)
{
	static const char *const W[][2] = {  // Beginnings of words, without the marks of the letters.
		{"arka plan", "the background, the color in clear()"}, {"kutu", "the box(...), keep it a box with its text"}, {"kirmizi", "red, \"#e5484d\""}, {"yesil", "green, \"#22a55b\""}, {"mavi", "blue, \"#3b82f6\""}, {"sari", "yellow, \"#facc15\""}, {"mor", "purple, \"#8b5cf6\""},
		{"turuncu", "orange, \"#f97316\""}, {"pembe", "pink, \"#ec4899\""}, {"siyah", "black, \"#000000\""}, {"beyaz", "white, \"#ffffff\""}, {"gri", "gray, \"#6b7280\""}, {"lacivert", "navy, \"#1e3a8a\""}, {"kahverengi", "brown, \"#8b5a2b\""},
		{"dugme", "button"}, {"yazi", "the text"}, {"baslik", "the title"}, {"buyut", "make bigger, with larger numbers for its width and height"}, {"buyuk", "big"}, {"kucult", "make smaller, with smaller numbers for its width and height"}, {"kucuk", "small"},
		{"hizlandir", "make faster"}, {"yavaslat", "make slower"}, {"ekle", "add"}, {"kaldir", "remove"}, {"sil", "remove or clear"}, {"puan", "points"},
		{"sayac", "counter"}, {"sure", "time"}, {"zar", "dice"}, {"kare", "square"}, {"daire", "circle"}, {"yuvarlak", "round"}, {"sirala", "sort"}, {"toplam", "total"},
		{"artsin", "has to go up, in the line with ++ or +="}, {"azalsin", "has to go down"}, {"ikiser", "by 2 each time"}, {"ucer", "by 3 each time"}, {"beser", "by 5 each time"}, {"onar", "by 10 each time"},
	};
	char w[400];
	int n = 0;
	mind_fold(wish, w, sizeof w);
	out[0] = 0;
	// In the order of the wish, or "white background, black box" changes places.
	for (const char *at = w; *at; at++)
		for (int i = 0; i < LEN(W) && (at == w || at[-1] == ' '); i++) {
			u64 l = strlen(W[i][0]);
			const char *e = at + l;
			if (strncmp(at, W[i][0], l))
				continue;
			// A short word counts only when it is whole, or has one of the usual endings of a color.
			if (l < 4 && *e && *e != ' ' && strncmp(e, "a ", 2) && strncmp(e, "i ", 2) && strncmp(e, "ye ", 3) && strncmp(e, "yi ", 3) && strncmp(e, "lar", 3))
				continue;
			n = MIN(n + fmt(out + n, (u64)(max - n), "%s%s = %s", n ? "; " : "\nThe wish is in Turkish. In it, in this order: ", W[i][0], W[i][1]), max - 1);
			break;
		}
	// "düğmenin yazısı Başla olsun": the new text stands between the two words.
	const char *from = strstr(wish, "yazısı "), *to = strstr(wish, " olsun");
	int skip = from ? (int)strlen("yazısı ") : 0;
	if (!from && (from = strstr(wish, "yazisi ")))
		skip = 7;
	if (from && to && to > from + skip && to - from < 80) {
		char name[80];
		strlcpy(name, from + skip, MIN((u64)(to - from - skip) + 1, sizeof name));
		fmt(out + n, (u64)(max - n), "%sthe text or label that is meant has to become \"%s\"", n ? "; " : "\nThe wish is in Turkish. In it: ", name);
	}
}

static void ask_model(int why, const char *problem)
{
	static char first[ROOM + 4000], second[1000], said[ROOM], words[600];
	in_english(asked, words, sizeof words);
	if (why == SAME) {
		fmt(second, sizeof second, "That is the same program as before. The change is missing: %s%s\nFirst say in one line which line has to change and how. Then write the whole program with that line changed.", asked, words);
	} else if (why == UGLY) {
		// The first turn and the answer are still in the mind of the model.
		fmt(second, sizeof second, "It runs, but it does not look right: %s.\nMove things so that each has its own place. Write the whole corrected program.", problem);
	} else if (why == WRONG) {
		fmt(second, sizeof second, "It stopped with this error: %s\nWrite the whole corrected program.", problem);
	} else if (code[0]) {
		strlcpy(before, code, sizeof before);
		fmt(first, sizeof first, "%sThis is an app:\n```javascript\n%s\n```\nThe person wants this change: %s%s\nChange the lines that it needs, keep the others, and write the whole changed program.", RULES, code, asked, words);
	} else {
		before[0] = 0;
		fmt(first, sizeof first, "%sThis is an example of a good app:\n```javascript\n%s```\nWork like the example, but write this other app: %s%s", RULES, pattern_for(asked), asked, words);
	}
	strlcpy(said, raw, sizeof said);
	const char *turns[] = {first, why ? said : NULL, second, NULL};
	nraw = 0, raw[0] = 0, scroll = 0, follow = 1;
	if (!zeka_ask(&z, turns, 1500, why ? 50 : 0))
		say(L(z.trouble), 1);
	else
		say(why == SAME ? L("Değişiklik eksik kaldı, yeniden yazıyor") : why == UGLY ? L("Çalışıyor, görünüşünü düzeltiyor") : why ? L("Bir hata çıktı, düzeltiyor") : L("Düşünüyor"), 0);
	if (why != NEW)
		return;
	good[0] = 0, polished = 0;
	if (z.busy)
		stop_child();
}

// Writes a new app, or changes the one that is open.
static void create(const char *wish)
{
	if (!wish[0] || z.busy)
		return;
	if (!there) {
		say(L("Sense zekâ modeli olmadan başlatıldı"), 1);
		return;
	}
	strlcpy(asked, wish, sizeof asked);
	tries = 0;
	ask_model(NEW, NULL);
}

// Only what stands between the two fences is the program.
static void take_code(void)
{
	const char *s = strstr(raw, "```"), *e;
	if (s) {
		s = strchr(s, '\n');
		if (!s)
			return;
		s++;
	} else if (nraw < 12) {
		return;
	} else {
		s = raw;
	}
	e = strstr(s, "```");
	u64 n = e ? (u64)(e - s) : strlen(s);
	memcpy(code, s, n), code[n] = 0;
}

// Are two programs the same, apart from spaces and lines?
static int same_code(const char *x, const char *y)
{
	for (;; x++, y++) {
		while (*x == ' ' || *x == '\n' || *x == ';')
			x++;
		while (*y == ' ' || *y == '\n' || *y == ';')
			y++;
		if (*x != *y || !*x)
			return *x == *y;
	}
}

static void hear_model(void)
{
	char t[66];
	int n = zeka_read(&z, t, 0);
	if (n && nraw + n < ROOM - 1) {
		memcpy(raw + nraw, t, (u64)n), raw[nraw += n] = 0;
		take_code();
		say(L("Yazıyor"), 0);
	} else if (z.busy && !nraw && z.percent) {
		char s[100];
		fmt(s, sizeof s, L("Düşünüyor, %%%d"), MIN(z.percent, 100));
		say(s, 0);
	}
	if (z.busy)
		return;
	mended = 0;
	if (z.trouble) {
		say(L(z.trouble), 1);
	} else if (nraw && before[0] && tries < 2 && same_code(before, code)) {
		tries++;
		ask_model(SAME, NULL);
	} else if (nraw && save_code()) {
		say(L("Deniyor"), 0);
		run_app();
	}
}

static void hear_app(void)
{
	i64 k = read_wait(from_child, heard + nheard, sizeof heard - 1 - (u64)nheard, 0);
	if (k == E_TIMEOUT)
		return;
	if (k <= 0 || nheard >= (int)sizeof heard - 2) {
		close(from_child), from_child = -1;
		if (child > 0)
			SYS(SYS_WAIT, child, 0);
		return;
	}
	heard[nheard += (int)k] = 0;
	char *e = strchr(heard, '\n');
	if (!e)
		return;
	*e = 0;
	print("%s\n", heard);  // For whoever started the studio from a shell.
	int mine_ = asked[0] && there;
	if (!strcmp(heard, "OK")) {
		say(L("Hazır. Uygulaman açıldı."), 0);
	} else if (!strncmp(heard, "LOOK: ", 6)) {
		say(L("Hazır. Uygulaman açıldı."), 0);
		if (mine_ && !polished && strlen(code) < 3000) {
			char problem[400];
			strlcpy(problem, heard + 6, sizeof problem);
			strlcpy(good, code, sizeof good), polished = 1;
			ask_model(UGLY, problem);  // The app stays open meanwhile.
		}
	} else {
		char s[300];
		fmt(s, sizeof s, L("Hata: %s"), heard);
		say(s, 1);
		if (mine_ && mended < 4 && mend(code, sizeof code, heard)) {
			mended++;
			stop_child();
			if (save_code())
				run_app();
		} else if (mine_ && good[0]) {  // The new one is worse than the one before.
			strlcpy(code, good, sizeof code), good[0] = 0;
			stop_child();
			if (save_code())
				run_app();
		} else if (mine_ && tries++ < 2) {
			char problem[300];
			strlcpy(problem, heard, sizeof problem);
			stop_child();
			ask_model(WRONG, problem);
		}
	}
	nheard = 0;
}

// The program, with colors for words, texts, numbers and remarks.
static int word(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '$' || (u8)c >= 128; }
static u32 color_of(const char *s, int n, char next)
{
	static const char *const K[] = {"let", "const", "var", "function", "return", "if", "else", "for", "while", "of", "in", "new", "class", "extends", "this",
		"true", "false", "null", "undefined", "break", "continue", "switch", "case", "default", "typeof", "do", "try", "catch"};
	int dark = a.t.bg == THEMES[1].bg;
	if (*s == '"' || *s == '\'' || *s == '`')
		return dark ? 0xFF9BD28A : 0xFF2F7D32;
	if (*s == '/' && n > 1)
		return a.t.muted;
	if (*s >= '0' && *s <= '9')
		return dark ? 0xFFF2B36B : 0xFFB25A00;
	for (int i = 0; i < LEN(K); i++)
		if ((int)strlen(K[i]) == n && !strncmp(K[i], s, (u64)n))
			return dark ? 0xFFC9A0F5 : 0xFF7A3CC0;
	return next == '(' ? dark ? 0xFF7FB8FF : 0xFF1F5FC4 : a.t.text;
}

static void draw_code(int x, int y, int w, int h)
{
	int lh = text_h(F_MONO) + 3, rows = h / lh, total = 1, n = 0;
	for (const char *p = code; *p; p++)
		total += *p == '\n';
	int most = MAX(0, total - rows + 1);
	scroll = follow ? most : MAX(0, MIN(scroll, most));
	rrect(&a.c, x, y, w, h, 8, a.t.field);
	struct canvas c = clip(a.c, x + 1, y + 6, w - 2, h - 12);
	char b[16];
	int fence = 0;  // Inside a text with several lines.
	for (const char *p = code; *p || p == code; n++) {
		int ty = y + 10 + (n - scroll) * lh, tx = x + 52, seen = ty > y - lh && ty < y + h;
		if (seen) {
			fmt(b, sizeof b, "%d", n + 1);
			text(&c, F_MONO, x + 38 - text_w(F_MONO, b), ty, b, a.t.muted);
		}
		while (*p && *p != '\n') {
			const char *s = p;
			if (*p == '"' || *p == '\'' || *p == '`' || fence) {
				char q = fence ? '`' : *p++;
				for (; *p && *p != '\n' && *p != q; p++)
					if (*p == '\\' && p[1] && p[1] != '\n')
						p++;
				fence = q == '`' && *p != q;
				p += *p == q;
			} else if (*p == '/' && p[1] == '/') {
				while (*p && *p != '\n')
					p++;
			} else if (word(*p)) {
				while (word(*p))
					p++;
			} else {
				p++;
			}
			if (seen)
				tx = textn(&c, F_MONO, tx, ty, s, (int)(p - s), fence && *s != '`' ? color_of("`", 1, 0) : color_of(s, (int)(p - s), *p));
		}
		if (!*p)
			break;
		p++;
	}
}

// The right part has a heading with its buttons in one row at the top. The code,
// the status and the bar at the bottom are below it.
#define TOP (GAP + CTL + GAP)
#define BAR_X (SIDE + 1)  // The right part begins after the line that closes the list.
enum { S_RUN = 1, S_EDIT };  // What the menu of an app can do.
static struct menu menu;
static char pick[PATH_MAX];  // The app that the menu is for.

static int row(int y, const char *name, int on)
{
	int o = over(&a, GAP, y, SIDE - 2 * GAP, LINE);
	if (on || o)
		rrect(&a.c, GAP, y, SIDE - 2 * GAP, LINE, 8, on ? a.t.hover : a.t.field);
	text_fit(&a.c, F_UI, PAD, y + (LINE - text_h(F_UI)) / 2, SIDE - 2 * PAD, name, a.t.text);
	return hit(&a, GAP, y, SIDE - 2 * GAP, LINE);
}

static void act_menu(int what)
{
	if (what == S_RUN && !working())
		open_file(pick), run_app();
	else if (what == S_EDIT)
		spawn("/programs/editor", (const char *[]){"editor", pick, NULL}, (int[]){-1, 1, 2}, SPAWN_DETACH);
	if (what)
		a.again = 1;
}

// What can be done with an app of one's own. A new feature is a line here, with a line before it.
static int menu_of_app(struct choice *m)
{
	m[0] = (struct choice){N("Çalıştır"), NULL, S_RUN, working() ? B_OFF : B_PLAIN};
	m[1] = (struct choice){N("Düzenle"), NULL, S_EDIT, B_PLAIN};
	return 2;
}

static void side(void)
{
	fill(&a.c, 0, 0, SIDE, a.c.h, a.t.panel), fill(&a.c, SIDE, 0, 1, a.c.h, a.t.line);
	if (button(&a, PAD, GAP, SIDE - 2 * PAD, CTL, L("Yeni uygulama"), B_PLAIN) && !working())
		code[0] = path[0] = status[0] = asked[0] = 0;
	int y = TOP, end = a.c.h - GAP, examples = LINE * (1 + LEN(EXAMPLES));
	int room = (end - y - examples - (nmine ? LINE + GAP : 0)) / LINE;  // Rows of one's own that fit.
	if (nmine) {
		text(&a.c, F_SMALL, PAD, y + (LINE - text_h(F_SMALL)) / 2, L("Uygulamaların"), a.t.muted), y += LINE;
		for (int i = 0; i < nmine && i < room; i++, y += LINE) {
			char p[PATH_MAX], t[NAME_MAX];
			fmt(p, sizeof p, DIR_APPS "/%s", mine[i].name);
			strlcpy(t, mine[i].name, strlen(mine[i].name) - 2);
			if (over(&a, GAP, y, SIDE - 2 * GAP, LINE) && a.menu)
				strlcpy(pick, p, sizeof pick), menu_open(&a, &menu, a.mx, a.my);
			if (row(y, t, !strcmp(p, path)) && !working())
				open_file(p), run_app();
		}
		y += GAP;
	}
	text(&a.c, F_SMALL, PAD, y + (LINE - text_h(F_SMALL)) / 2, L("Örnekler"), a.t.muted), y += LINE;
	for (int i = 0; i < LEN(EXAMPLES); i++, y += LINE)
		if (row(y, L(EXAMPLES[i].title), 0) && !working())
			open_example(i);
}

// The first page, with the heading at the top, a line, and one row for each idea.
static void welcome(int x, int w)
{
	int y = TOP + LINE + GAP;
	const char *t = there ? L("Birini seç. Zekâ onu yazar, dener ve açar.") : L("Sense zekâ modeli olmadan başlatıldı. Soldaki örnekler yine çalışır.");
	text_fit(&a.c, F_UI, x + PAD, TOP + (LINE - text_h(F_UI)) / 2, w - 2 * PAD, t, a.t.muted);
	for (int i = 0; there && i < LEN(IDEAS); i++, y += CTL + GAP)
		if (button(&a, x + PAD, y, w - 2 * PAD, CTL, L(IDEAS[i]), B_PLAIN))
			create(L(IDEAS[i]));
}

// The right part: the heading, the code or the first page, the status, and the bar at the bottom.
static void right(void)
{
	int x = BAR_X, w = a.c.w - x, bar = a.c.h - FOOT, fy = bar + (FOOT - CTL) / 2;
	int hx = x + PAD, bx = a.c.w - PAD;
	if (code[0] || working()) {
		const char *name = path;
		for (const char *p = path; *p; p++)
			if (*p == '/')
				name = p + 1;
		if (!working() && path[0]) {
			if (button_right(&a, &bx, GAP, L("Çalıştır"), B_MAIN))
				run_app();
			if (button_right(&a, &bx, GAP, L("Düzenle"), B_PLAIN))
				spawn("/programs/editor", (const char *[]){"editor", path, NULL}, (int[]){-1, 1, 2}, SPAWN_DETACH);
		}
		text_fit(&a.c, F_TITLE, hx, GAP + (CTL - text_h(F_TITLE)) / 2, bx - hx, name[0] ? name : asked, a.t.text);
		draw_code(hx, TOP, w - 2 * PAD, bar - 2 * GAP - TOP);
	} else {
		text_fit(&a.c, F_TITLE, hx, GAP + (CTL - text_h(F_TITLE)) / 2, bx - hx, L("Ne yapayım?"), a.t.text);
		welcome(x, w);
	}
	// The bar says what happens. A wish is written in the chat, which the logo in the title opens.
	fill(&a.c, x, bar, w, 1, a.t.line);
	int fx = a.c.w - PAD;
	if (working() && button_right(&a, &fx, fy, L("Durdur"), B_PLAIN))
		zeka_stop(&z), say(L("Durduruldu"), 0);
	const char *hint = !there ? "" : code[0] ? L("Değiştirmek için yukarıdaki Sense logosuna bas, istediğini yaz.") : L("Kendi fikrin için yukarıdaki Sense logosuna bas, istediğini yaz.");
	text_fit(&a.c, F_SMALL, hx, bar + (FOOT - text_h(F_SMALL)) / 2, fx - GAP - hx, status[0] ? status : hint, trouble ? a.t.danger : a.t.muted);
}

int main(int c, char **v)
{
	if (!app_open(&a, N("Studio"), 1000, 600))
		return 1;
	there = zeka_there();
	load_list();
	int first = 1;
	if (c > 3 && !strcmp(v[1], "--change"))  // From the chat: the app, and what is to be different.
		open_file(v[2]), first = 3;
	static char wish[400];
	for (int i = first, n = 0; i < c; i++)
		n = MIN(n + fmt(wish + n, sizeof wish - (u64)n, i > first ? " %s" : "%s", v[i]), (int)sizeof wish - 1);
	if (first == 1 || code[0])
		create(wish);
	else
		say(L("Dosya açılamadı"), 1);
	while (app_next(&a, z.busy || from_child >= 0 ? 60 : 1000)) {
		if (menu.open && a.ev.type == EV_KEY)  // The menu takes the keys while it is open.
			;
		else if (a.ev.type == EV_KEY && a.ev.key == 1 && working())
			zeka_stop(&z), say(L("Durduruldu"), 0);
		if (a.ev.type == EV_WHEEL)
			follow = 0, scroll -= (int)a.ev.key * 3;
		if (a.ev.type == EV_FOCUS)
			load_list();
		for (int i = 0; i < 40 && working(); i++)
			hear_model();
		if (!working() && from_child >= 0)
			hear_app();
		app_about(&a, working() && !good[0] ? "" : path);  // While it writes, the chat can change nothing here. An app that runs and only gets nicer can be changed.
		fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
		menu_begin(&a, &menu);
		side();
		right();
		struct choice m[2];
		act_menu(menu_end(&a, &menu, m, menu.open ? menu_of_app(m) : 0));
		app_show(&a);
	}
	if (to_child >= 0)  // The person closed the Studio, and the app stays. When a new Studio takes the place of this one, it goes.
		SYS(SYS_WRITE, to_child, "k", 1);
	return 0;
}
