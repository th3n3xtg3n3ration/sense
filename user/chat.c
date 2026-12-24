// The language model and the programs that use it. Without a name of its own it
// is the chat window. "complete" goes on with a text in the terminal, and "suggest"
// is the service from which the editor gets its suggestions.
#include "../mind/anka.h"
#include "assistant.h"
#include "gfx.h"

asm(".section .rodata\n.balign 16\nmodel: .incbin \"assets/anka.bin\"\nmodel_end:\n.text\n");
extern const char model[], model_end[];

#define SAYS 40
static struct app a;
static struct { int mine; char *s; } said[SAYS];
static int nsaid, there;
static struct zeka z;  // The large model, when the machine was started with it.

static const char RULES[] =
	"You are the assistant of Sezgi, an operating system written from scratch. You run inside it, on this computer only. Be friendly, right and brief, "
	"and answer in the language of the person. Write plain text without Markdown.\n"
	"Only when the person asks you to do something on the computer, answer with one line that starts with DO: and nothing else. These are possible: "
	"DO: open the calculator (or files, editor, terminal, tasks, calendar, paint, snake, browser, settings), DO: take a note: buy milk, "
	"DO: remind me to call mom in 10 minutes, DO: switch to dark theme, DO: switch to light theme, DO: find the file report, "
	"DO: build a dice roller (this makes a new app).\n\n";

static int read_all(int fd, void *b, u64 n)
{
	for (i64 k; n; n -= (u64)k, b = (char *)b + k)
		if ((k = read(fd, b, n)) <= 0)
			return 0;
	return 1;
}

// A request and its answer are both a length and then a text.
static int serve(struct lm *m)
{
	static char q[2048], r[260];
	for (u32 n; read_all(0, r, 4);) {
		memcpy(&n, r, 4);
		if (n >= sizeof q || !read_all(0, q, n))
			return 1;
		q[n] = 0;
		n = (u32)lm_suggest(m, q, r + 4, 256);
		memcpy(r, &n, 4);
		if (write(1, r, n + 4) < 0)
			return 1;
	}
	return 0;
}

static int complete(struct lm *m, int c, char **v)
{
	char s[1024], r[256];
	int n = 0;
	s[0] = 0;
	for (int i = 1; i < c; i++)
		n = MIN(n + fmt(s + n, sizeof s - (u64)n, i > 1 ? " %s" : "%s", v[i]), (int)sizeof s - 1);
	if (!n) {
		eprint("%s\n", L("complete METİN"));
		return 1;
	}
	int k = lm_suggest(m, s, r, sizeof r);
	if (!k && n < (int)sizeof s - 1) {  // Perhaps the last word is complete.
		strlcpy(s + n, " ", 2);
		k = lm_suggest(m, s, r, sizeof r);
	}
	if (k)
		print("%s%s\n", s, r);
	else
		print("%s\n", L("Nasıl devam edeceğinden emin değilim"));
	return 0;
}

static void say(int mine, const char *s)
{
	if (nsaid == SAYS) {
		free(said[0].s);
		memmove(said, said + 1, sizeof said - sizeof *said);
		nsaid--;
	}
	said[nsaid].mine = mine;
	said[nsaid].s = malloc(4096);
	if (said[nsaid].s)
		strlcpy(said[nsaid++].s, s, 4096);
}

// Draws a text in lines that are at most w wide, or only measures it.
static int lines(struct canvas *c, int x, int y, int w, const char *s, u32 color, int *wide)
{
	int from = 0, y0 = y, h = text_h(F_UI) + 4;
	do {
		int i = from, space = -1;
		while (s[i] && s[i] != '\n') {
			int k = utf8_forward(s, i);
			if (text_wn(F_UI, s + from, k - from) > w && i > from) {
				i = space > from ? space : i;
				break;
			}
			if (s[i] == ' ')
				space = k;
			i = k;
		}
		if (c)
			textn(c, F_UI, x, y, s + from, i - from, color);
		else
			*wide = MAX(*wide, text_wn(F_UI, s + from, i - from));
		y += h, from = i + (s[i] == '\n');
	} while (s[from]);
	return y - y0;
}

// What the model wants to do on the computer, or NULL. It cannot do it itself.
static const char *wish(int i)
{
	const char *s = said[i].mine ? NULL : said[i].s;
	return there && s && !strncmp(s, "DO:", 3) ? s + 3 + (s[3] == ' ') : NULL;
}

// The person has pressed the button. The same small network as in the bar at the
// top reads the wish, so nothing more can come of it than what one can write there.
static void grant(int i)
{
	char q[256], t[600];
	int p[2], n = 0;
	strlcpy(q, wish(i), sizeof q);
	char *e = strchr(q, '\n');
	if (e)
		*e = 0;
	if (!strncmp(q, "build ", 6)) {
		spawn("/programs/studio", (const char *[]){"studio", q + 6, NULL}, (int[]){-1, 1, 2}, SPAWN_DETACH);
		return;
	}
	if (SYS(SYS_PIPE, p) < 0)
		return;
	int child = spawn("/programs/ask", (const char *[]){"ask", q, NULL}, (int[]){-1, p[1], p[1]}, 0);
	close(p[1]);
	for (i64 k; child > 0 && n < (int)sizeof t - 1 && (k = read_wait(p[0], t + n, sizeof t - 1 - (u64)n, 3000)) > 0;)
		n += (int)k;
	close(p[0]);
	if (child > 0)
		SYS(SYS_WAIT, child, 100);
	while (n && t[n - 1] == '\n')
		n--;
	t[n] = 0;
	say(0, n ? t : L("Tamam"));
}

// Gives the model as much of the talk as it can keep in mind.
static void ask_model(void)
{
	static char first[6000];
	const char *turns[SAYS + 1];
	int from = nsaid - 2, n = 0;
	u64 size = strlen(said[from].s);
	while (from >= 2 && said[from - 2].mine && !said[from - 1].mine && (size += strlen(said[from - 1].s) + strlen(said[from - 2].s)) < 4500)
		from -= 2;
	fmt(first, sizeof first, "%s%s", RULES, said[from].s);
	for (int i = from; i < nsaid - 1; i++)
		turns[n++] = i == from ? first : said[i].s;
	turns[n] = NULL;
	zeka_ask(&z, turns, 700, 60);
}

static void draw(const struct field *f, int *scroll)
{
	int bottom = a.c.h - 60, w = MIN(a.c.w - 110, 520);
	fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
	struct canvas c = clip(a.c, 0, 34, a.c.w, bottom - 34);
	int y = bottom - 8 + *scroll, top = y;
	for (int i = nsaid; i--;) {
		const char *do_ = wish(i), *s = do_ ? do_ : said[i].s[0] ? said[i].s : "…";
		char wait[64];
		if (!said[i].s[0] && z.busy && z.percent && z.percent < 100)
			fmt(wait, sizeof wait, L("Düşünüyor, %%%d"), z.percent), s = wait;
		int wide = 0, h = lines(NULL, 0, 0, w, s, 0, &wide) + 12;
		if (do_ && !(z.busy && i == nsaid - 1))
			h += 40, wide = MAX(wide, 110);
		int x = said[i].mine ? a.c.w - wide - 40 : 16;
		y -= h + 8, top = y;
		if (y > bottom || y + h < 34)
			continue;
		rrect(&c, x, y, wide + 24, h, 10, said[i].mine ? a.t.accent : a.t.panel);
		lines(&c, x + 12, y + 8, w, s, said[i].mine ? a.t.on_accent : a.t.text, &wide);
		if (do_ && !(z.busy && i == nsaid - 1) && y + h < bottom && button(&a, x + 12, y + h - 38, 110, 28, L("Yap"), B_MAIN))
			grant(i), i = MIN(i, nsaid), a.again = 1;
	}
	if (*scroll > 0 && top > 42)
		*scroll = MAX(0, *scroll - (top - 42)), a.again = 1;
	fill(&a.c, 0, 0, a.c.w, 34, a.t.panel);
	fill(&a.c, 0, 33, a.c.w, 1, a.t.line);
	text_fit(&a.c, F_SMALL, 16, 10, a.c.w - 32, there ? L("Zekâ bu bilgisayarda çalışır, yazdıkların dışarı çıkmaz. Yanılabilir.") : L("Küçük bir deneme modeli. Sık sık yanlış ya da anlamsız yazar, ona güvenme."), a.t.muted);
	field_draw(&a.c, &a.t, f, 16, bottom + 10, a.c.w - 136, 36, L("Bir şey yaz"), a.focused);
}

int main(int c, char **v)
{
	char name[32], first[256] = "";
	struct field f = {{0}, 0};
	struct lm_chat chat;
	int busy = 0, scroll = 0;
	strlcpy(name, v[0], sizeof name);
	int service = !strcmp(name, "suggest"), line = !strcmp(name, "complete");
	there = !service && !line && zeka_there();
	if (!service && !line && !app_open(&a, N("Sohbet"), 620, 460))
		return 1;
	struct lm *m = there ? NULL : lm_open(model, (u64)(model_end - model));
	if (!m && !there) {
		eprint("%s\n", L("Bellek yetmedi"));
		return 1;
	}
	if (service)
		return serve(m);
	if (line)
		return complete(m, c, v);
	for (int i = 1, n = 0; i < c; i++)
		n = MIN(n + fmt(first + n, sizeof first - (u64)n, i > 1 ? " %s" : "%s", v[i]), (int)sizeof first - 1);
	strlcpy(f.s, first, sizeof f.s);
	while (app_next(&a, busy ? there ? 60 : 0 : 500)) {
		int send = first[0] != 0;
		first[0] = 0;
		if (a.ev.type == EV_KEY && a.ev.ch == '\n')
			send = 1;
		else if (a.ev.type == EV_KEY && a.ev.key == 1)
			busy = 0, zeka_stop(&z);
		else
			field_key(&f, &a.ev);
		if (a.ev.type == EV_WHEEL)
			scroll = MAX(0, scroll + (int)a.ev.key * 40);
		draw(&f, &scroll);
		if (busy) {
			if (button(&a, a.c.w - 108, a.c.h - 50, 92, 36, L("Durdur"), B_PLAIN))
				busy = 0, zeka_stop(&z);
		} else if (button(&a, a.c.w - 108, a.c.h - 50, 92, 36, L("Gönder"), f.s[0] ? B_MAIN : B_OFF)) {
			send = 1;
		}
		app_show(&a);
		if (send && !busy && f.s[0]) {
			say(1, f.s), say(0, "");
			if (there)
				ask_model();
			else
				lm_ask(m, &chat, f.s, now_us());
			f = (struct field){{0}, 0};
			busy = 1, scroll = 0, a.again = 1;
		} else if (busy && there) {
			char p[66];
			char *s = said[nsaid - 1].s;
			for (int i = 0, k; i < 30 && z.busy; i++) {
				k = zeka_read(&z, p, 0), p[k] = 0;
				strlcpy(s + strlen(s), p, 4096 - strlen(s));
			}
			if (!z.busy) {
				busy = 0, a.again = 1;
				if (z.trouble)
					strlcpy(s, L(z.trouble), 4096);
			}
		} else if (busy) {
			char p[65];
			int k = lm_answer(m, &chat, p);
			if (k < 0 || chat.n - chat.from > 200) {
				busy = 0;
			} else {
				char *s = said[nsaid - 1].s;
				p[k] = 0;
				strlcpy(s + strlen(s), p + (!s[0] && p[0] == ' '), 4096 - strlen(s));
			}
			a.again = 1;
		}
	}
	return 0;
}
