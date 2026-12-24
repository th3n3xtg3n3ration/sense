// The studio. A person says what app they would like, the large model writes it
// as a small JavaScript program, and it opens at once. If it stops with an error,
// the model hears of it and tries again. The apps run in the program "app", which
// has no rights, so whatever the model writes can do no harm.
#include "assistant.h"
#include "gfx.h"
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
	"buttons([\"One\", \"Two\"], y)  a row of buttons over the whole width; gives the label that was just clicked, or null; call it once in draw for each row, with y 60 or more apart\n"
	"button(label, x, y, w, h, color)  one button at a place; true in the moment it is clicked\n"
	"input(name, x, y, w, h, hint)  a text box; gives its text   setInput(name, text)\n"
	"down(k)  true while a key is held   save(value)   load(other)  other is for the first time\n"
	"random(1, 6)  is already a whole number from 1 to 6, add nothing to it   random()  a decimal from 0 to 1\n"
	"clock(seconds)  a time as text, like \"01:05\"   shuffle(list)  the same list in a new order\n"
	"Variables: width, height, mouseX, mouseY, mouseDown, dt (seconds since the last draw; to count time, add dt in draw)\n\n"
	"Rules: Keep the state in top-level let variables. draw() only shows them, so take random values in a button, tap or key, never freely in draw(). "
	"Nothing may overlap: things below each other need different y. "
	"Colors are like \"#3b82f6\" or \"white\". Make it complete, short and pretty. Answer with only the program in one ```javascript block.\n\n";

// One good example for each kind of app. The model gets the one that is most like
// the wish, because it is much better at changing a program than at inventing one.
asm(".section .rodata\n"
    "pat_card: .incbin \"assets/patterns/card.js\"\n.byte 0\n"
    "pat_timer: .incbin \"assets/patterns/timer.js\"\n.byte 0\n"
    "pat_quiz: .incbin \"assets/patterns/quiz.js\"\n.byte 0\n"
    "pat_board: .incbin \"assets/patterns/board.js\"\n.byte 0\n"
    "pat_motion: .incbin \"assets/patterns/motion.js\"\n.byte 0\n"
    "pat_game: .incbin \"assets/patterns/game.js\"\n.byte 0\n"
    "pat_drawing: .incbin \"assets/patterns/drawing.js\"\n.byte 0\n"
    "pat_list: .incbin \"assets/patterns/list.js\"\n.byte 0\n"
    ".text\n");
extern const char pat_card[], pat_timer[], pat_quiz[], pat_board[], pat_motion[], pat_game[], pat_drawing[], pat_list[];
static const struct { const char *code, *words; } PATTERNS[] = {  // Beginnings of words, in both languages.
	{pat_card, "dice die roll coin guess card lucky random number count zar para at tahmin kart sans rastgele say"},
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
static struct field wish;
static char code[ROOM], raw[ROOM], path[PATH_MAX], status[300], asked[400];
static int nraw, trouble, tries, scroll, follow = 1, there;
static char good[ROOM];        // A program that ran, but did not look right.
static int polished, warming;  // Warming: the model reads the rules while the person still types.
enum { NEW, WRONG, UGLY };
static int child, from_child = -1;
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
	if (child > 0)
		SYS(SYS_KILL, child), SYS(SYS_WAIT, child, 500);
	child = 0, from_child = -1, nheard = 0;
}

static void run_app(void)
{
	int p[2];
	stop_child();
	if (!path[0] || SYS(SYS_PIPE, p) < 0)
		return;
	child = spawn("/programs/app", (const char *[]){"app", path, "try", NULL}, (int[]){-1, p[1], -1}, 0);
	close(p[1]);
	from_child = p[0];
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
	wish = (struct field){{0}, 0};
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

static int working(void) { return z.busy && !warming; }

static void warm(void)
{
	static int read_;
	static const char *const turns[] = {RULES, NULL};
	if (there && !z.busy && !code[0] && !read_)
		read_ = warming = zeka_ask(&z, turns, 0, 0);
}

static void ask_model(int why, const char *problem)
{
	static char first[ROOM + 4000], second[1000], said[ROOM];
	warming = 0;
	if (why == UGLY) {
		// The first turn and the answer are still in the mind of the model.
		fmt(second, sizeof second, "It runs, but it does not look right: %s.\nMove things so that each has its own place. Write the whole corrected program.", problem);
	} else if (why == WRONG) {
		fmt(second, sizeof second, "It stopped with this error: %s\nWrite the whole corrected program.", problem);
	} else if (code[0]) {
		fmt(first, sizeof first, "%sThis is an app:\n```javascript\n%s\n```\nWrite the whole program again with this change: %s", RULES, code, asked);
	} else {
		fmt(first, sizeof first, "%sThis is an example of a good app:\n```javascript\n%s```\nWork like the example, but write this other app: %s", RULES, pattern_for(asked), asked);
	}
	strlcpy(said, raw, sizeof said);
	const char *turns[] = {first, why ? said : NULL, second, NULL};
	nraw = 0, raw[0] = 0, scroll = 0, follow = 1;
	if (!zeka_ask(&z, turns, 1500, why ? 50 : 0))
		say(L(z.trouble), 1);
	else
		say(why == UGLY ? L("Çalışıyor, görünüşünü düzeltiyor") : why ? L("Bir hata çıktı, düzeltiyor") : L("Düşünüyor"), 0);
	if (why != NEW)
		return;
	good[0] = 0, polished = 0;
	if (z.busy)
		stop_child();
}

static void create(void)
{
	if (!wish.s[0] || (z.busy && !warming))
		return;
	if (!there) {
		say(L("Sezgi zekâ modeli olmadan başlatıldı"), 1);
		return;
	}
	strlcpy(asked, wish.s, sizeof asked);
	wish = (struct field){{0}, 0};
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
	if (z.trouble) {
		say(L(z.trouble), 1);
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
		if (mine_ && good[0]) {  // The new one is worse than the one before.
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
	rrect(&a.c, x, y, w, h, 10, a.t.field);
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

static int row(int y, const char *name, int on)
{
	int o = over(&a, 8, y, SIDE - 16, ROW - 4);
	if (on || o)
		rrect(&a.c, 8, y, SIDE - 16, ROW - 4, 7, on ? a.t.hover : a.t.field);
	text_fit(&a.c, F_UI, 20, y + (ROW - 4 - text_h(F_UI)) / 2, SIDE - 40, name, a.t.text);
	return hit(&a, 8, y, SIDE - 16, ROW - 4);
}

static void side(void)
{
	fill(&a.c, 0, 0, SIDE, a.c.h, a.t.panel), fill(&a.c, SIDE, 0, 1, a.c.h, a.t.line);
	if (button(&a, 12, 14, SIDE - 24, 34, L("Yeni uygulama"), B_MAIN) && !working())
		code[0] = path[0] = status[0] = asked[0] = 0;
	int y = 62, room = (a.c.h - 62 - 30 - LEN(EXAMPLES) * ROW - 40) / ROW;
	if (nmine) {
		text(&a.c, F_SMALL, 20, y, L("Uygulamaların"), a.t.muted), y += 20;
		for (int i = 0; i < nmine && i < room; i++, y += ROW) {
			char p[PATH_MAX], t[NAME_MAX];
			fmt(p, sizeof p, DIR_APPS "/%s", mine[i].name);
			strlcpy(t, mine[i].name, strlen(mine[i].name) - 2);
			if (row(y, t, !strcmp(p, path)) && !working())
				open_file(p), run_app();
		}
		y += 10;
	}
	text(&a.c, F_SMALL, 20, y, L("Örnekler"), a.t.muted), y += 20;
	for (int i = 0; i < LEN(EXAMPLES); i++, y += ROW)
		if (row(y, L(EXAMPLES[i].title), 0) && !working())
			open_example(i);
}

static void welcome(int x, int w, int h)
{
	int y = h / 2 - 150, cx = x + w / 2;
	const char *t = L("Ne yapayım?");
	app_icon(&a.c, I_STUDIO, cx - 28, y - 18, 56);
	text(&a.c, F_TITLE, cx - text_w(F_TITLE, t) / 2, y + 56, t, a.t.text);
	t = there ? L("Bir uygulama tarif et. Zekâ onu yazar, dener ve açar.") : L("Sezgi zekâ modeli olmadan başlatıldı. Soldaki örnekler yine çalışır.");
	text(&a.c, F_UI, cx - text_w(F_UI, t) / 2, y + 90, t, a.t.muted);
	for (int i = 0; there && i < LEN(IDEAS); i++)
		if (button(&a, cx - 190, y + 132 + i * 42, 380, 34, L(IDEAS[i]), B_PLAIN)) {
			strlcpy(wish.s, L(IDEAS[i]), sizeof wish.s);
			create();
		}
}

int main(int c, char **v)
{
	if (!app_open(&a, N("Studio"), 1000, 600))
		return 1;
	there = zeka_there();
	load_list();
	for (int i = 1, n = 0; i < c; i++)
		n = MIN(n + fmt(wish.s + n, sizeof wish.s - (u64)n, i > 1 ? " %s" : "%s", v[i]), (int)sizeof wish.s - 1);
	wish.at = (int)strlen(wish.s);
	if (wish.s[0])
		create();
	while (app_next(&a, z.busy || from_child >= 0 ? 60 : 1000)) {
		if (a.ev.type == EV_KEY && a.ev.ch == '\n')
			create();
		else if (a.ev.type == EV_KEY && a.ev.key == 1 && working())
			zeka_stop(&z), say(L("Durduruldu"), 0);
		else if (field_key(&wish, &a.ev), a.ev.type == EV_KEY && wish.s[0])
			warm();
		if (a.ev.type == EV_WHEEL)
			follow = 0, scroll -= (int)a.ev.key * 3;
		if (a.ev.type == EV_FOCUS)
			load_list();
		for (char b[65]; z.busy && warming;) {
			zeka_read(&z, b, 0);
			if (z.busy)
				break;
			z.trouble = NULL, warming = 0;
		}
		for (int i = 0; i < 40 && working(); i++)
			hear_model();
		if (!working() && from_child >= 0)
			hear_app();
		fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
		side();
		int x = SIDE + 1, w = a.c.w - x, bottom = a.c.h - 60;
		if (code[0] || working()) {
			const char *name = path;
			for (const char *p = path; *p; p++)
				if (*p == '/')
					name = p + 1;
			text_fit(&a.c, F_BOLD, x + 20, 20, w - 260, name[0] ? name : asked, a.t.text);
			if (!working() && path[0]) {
				if (button(&a, a.c.w - 200, 12, 86, 32, L("Çalıştır"), B_MAIN))
					run_app();
				if (button(&a, a.c.w - 106, 12, 86, 32, L("Düzenle"), B_PLAIN))
					spawn("/programs/editor", (const char *[]){"editor", path, NULL}, (int[]){-1, 1, 2}, SPAWN_DETACH);
			}
			draw_code(x + 14, 56, w - 28, bottom - 56 - 34);
			text_fit(&a.c, F_SMALL, x + 20, bottom - 24, w - 40, status, trouble ? a.t.danger : a.t.muted);
		} else {
			welcome(x, w, bottom);
			text_fit(&a.c, F_SMALL, x + 20, bottom - 24, w - 40, status, trouble ? a.t.danger : a.t.muted);
		}
		field_draw(&a.c, &a.t, &wish, x + 14, bottom + 10, w - 140, 36,
			   code[0] && !working() ? L("Neyi değiştireyim?") : L("Nasıl bir uygulama istersin?"), a.focused);
		if (working()) {
			if (button(&a, a.c.w - 116, bottom + 10, 102, 36, L("Durdur"), B_PLAIN))
				zeka_stop(&z), say(L("Durduruldu"), 0);
		} else if (button(&a, a.c.w - 116, bottom + 10, 102, 36, code[0] ? L("Değiştir") : L("Yap"), wish.s[0] ? B_MAIN : B_OFF)) {
			create();
			a.again = 1;
		}
		app_show(&a);
	}
	return 0;
}
