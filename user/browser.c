// The browser. It shows the words of a page and follows its links. It has no
// scripts, pictures or forms, and keeps nothing about where one has been.
// Another program ("fetch") talks to the servers, so the window never waits.
#include "gfx.h"
#include "html.h"
#include "http.h"

#define TOP (GAP + CTL + GAP)  // The top row, and the line under it.
#define LOG 50
enum { K_BACK = 14, K_L = 38, K_R = 19, K_HOME = 102, K_UP = 103, K_PGUP = 104, K_END = 107, K_DOWN = 108, K_PGDN = 109, K_ESC = 1 };

static struct app a;
static struct doc d;
static struct field f;
static struct ln { int from, to, y, h, mark; } *ln;
static int jump, nln, cap_ln, tall, scroll, typing = 1, laid_w;

// Where one has been: the address, the page that led there, and how far down.
static struct { char url[URL_MAX], from[300]; int scroll; } been[LOG];
static int nbeen, back_to;

static int child = -1, in = -1;
static u8 *got;
static u64 ngot, cap_got;
static char want[URL_MAX], want_from[300], url[URL_MAX], message[200];

static int font_of(int style) { return style == ST_PRE ? F_MONO : style == ST_H1 ? F_TITLE : style ? F_BOLD : F_UI; }
static int mark_end(int m) { return m + 1 < d.nmarks ? d.marks[m + 1].at : d.n; }

static int width(int from, int to, int m)
{
	int w = 0;
	while (from < to) {
		while (mark_end(m) <= from)
			m++;
		int e = MIN(to, mark_end(m));
		w += text_wn(font_of(d.marks[m].style), d.text + from, e - from);
		from = e;
	}
	return w;
}

static void add_line(int from, int to, int m)
{
	if (nln == cap_ln) {
		int c = cap_ln * 2 + 256;
		struct ln *p = realloc(ln, (u64)c * sizeof *p);
		if (!p)
			return;
		ln = p, cap_ln = c;
	}
	int h = from == to ? 10 : 0;
	for (int k = m; k < d.nmarks && d.marks[k].at < MAX(to, from + 1); k++)
		if (to > from)
			h = MAX(h, text_h(font_of(d.marks[k].style)) + (d.marks[k].style == ST_PRE ? 2 : 6));
	ln[nln++] = (struct ln){from, to, tall, h, m};
	tall += h;
}

// Breaks the text into lines that are w wide.
static void lay_out(int w)
{
	int from = 0, m = 0, i = 0, x = 0, fm = 0;
	nln = 0, tall = 0, laid_w = w;
#define UP_TO(pos) while (m + 1 < d.nmarks && d.marks[m + 1].at <= (pos)) m++
	while (d.nmarks && i < d.n) {
		int e = i;
		while (e < d.n && d.text[e] != ' ' && d.text[e] != '\n')
			e++;
		UP_TO(i);
		int k = width(i, e, m);
		if (x + k > w && i > from) {
			add_line(from, i, fm);
			from = i, fm = m, x = 0;
		}
		while (k > w) {  // One word that is longer than a line.
			int c = utf8_forward(d.text, i);
			while (c < e && width(i, utf8_forward(d.text, c), m) <= w)
				c = utf8_forward(d.text, c);
			if (c >= e)
				break;
			add_line(i, c, m);
			from = i = c;
			UP_TO(i);
			fm = m, k = width(i, e, m);
		}
		x += k, i = e;
		if (i < d.n && d.text[i] == ' ') {
			UP_TO(i);
			x += width(i, i + 1, m), i++;
		} else if (i < d.n) {
			add_line(from, i, fm);
			from = ++i, x = 0;
			UP_TO(i);
			fm = m;
		}
	}
	if (from < d.n)
		add_line(from, d.n, fm);
}

static void show(const char *s, u64 n, const char *type)
{
	html_free(&d);
	html_read(&d, s, n, type);
	laid_w = 0, scroll = 0, jump = d.start;
}

static void home(void)
{
	char s[1200];
	fmt(s, sizeof s, "<h1>%s</h1><p>%s<p>%s<ul><li><a href=https://%s.wikipedia.org/>%s</a><li><a href=https://www.gutenberg.org/>%s</a>"
	    "<li><a href=https://example.com/>example.com</a></ul>", L("Gezgin"),
	    L("Yukarıya bir adres yaz ve Enter'a bas. Gezgin sayfaların yazılarını ve bağlantılarını gösterir. Resim, form ve betik yoktur, bu yüzden bazı sayfalar boş ya da eksik görünür."),
	    L("Gezgin çerez tutmaz ve gittiğin yerleri diske yazmaz."), lang_get() ? "en" : "tr", L("Vikipedi"), L("Gutenberg, ücretsiz kitaplar"));
	url[0] = message[0] = 0;
	show(s, strlen(s), "text/html");
	SYS(SYS_WIN_TITLE, a.win, L("Gezgin"));
}

static void stop(void)
{
	if (child < 0)
		return;
	close(in);
	SYS(SYS_KILL, child);
	SYS(SYS_WAIT, child, -1);
	child = in = -1;
}

// Without a page that led here (from), a person asked for it.
static void go(const char *address, const char *from)
{
	int out[2];
	struct url u;
	stop();
	strlcpy(want, address, sizeof want), want_from[0] = message[0] = 0;
	if (from[0] && !url_parse(from, &u))
		fmt(want_from, sizeof want_from, "%s://%s:%d/", u.secure ? "https" : "http", u.host, u.port);
	if (url_parse(address, &u)) {
		strlcpy(message, L("Bu bir adres değil. Örnek: tr.wikipedia.org"), sizeof message);
		return;
	}
	url_text(&u, want);
	if (SYS(SYS_PIPE, out) < 0)
		return;
	child = spawn("/programs/fetch", (const char *[]){"fetch", "--sayfa", want_from, want, NULL}, (int[]){-1, out[1], -1}, 0);
	close(out[1]);
	if (child < 0) {
		strlcpy(message, error_text(child), sizeof message);
		close(out[0]);
		return;
	}
	in = out[0], ngot = 0, typing = 0;
	strlcpy(f.s, want, sizeof f.s), f.at = 0;
}

static int shows(const char *type)  // Is it something to read?
{
	return !type[0] || !strncmp(type, "text/", 5) || strstr(type, "html") || strstr(type, "json") || strstr(type, "xml");
}

static void arrived(void)
{
	char *s = (char *)got, *line[3];
	u64 at = 0;
	stop();
	for (int i = 0; i < 3; i++) {
		line[i] = s + at;
		while (at < ngot && s[at] != '\n')
			at++;
		if (at == ngot) {
			strlcpy(message, L("Sayfa gelmedi"), sizeof message);
			return;
		}
		s[at++] = 0;
	}
	int bad = line[0][0] == '-', code = 0;
	for (const char *c = line[0] + bad; *c >= '0' && *c <= '9' && code < 10000; c++)
		code = code * 10 + *c - '0';
	if (bad) {
		fmt(message, sizeof message, "%s", error_text(-code));
		return;
	}
	if (!shows(line[1])) {
		fmt(message, sizeof message, L("Bu bir yazı sayfası değil (%s)"), line[1]);
		return;
	}
	if (url[0] && !back_to) {
		if (nbeen == LOG)
			memmove(been, been + 1, sizeof been - sizeof *been), nbeen--;
		been[nbeen - (nbeen > 0)].scroll = scroll;
	}
	strlcpy(url, line[2], sizeof url);
	int plain = !strstr(line[1], "html") && line[1][0];
	show(s + at, ngot - at, plain ? "text/plain" : line[1]);
	if (!back_to) {
		strlcpy(been[nbeen].url, url, URL_MAX), strlcpy(been[nbeen].from, want_from, 300);
		been[nbeen++].scroll = 0;
	} else {
		nbeen = back_to, scroll = been[nbeen - 1].scroll, jump = 0;
	}
	back_to = 0;
	strlcpy(f.s, url, sizeof f.s), f.at = 0;
	SYS(SYS_WIN_TITLE, a.win, d.title[0] ? d.title : url);
	if (!d.n)
		fmt(message, sizeof message, code == 200 ? L("Bu sayfada yazı yok") : L("Sunucu %d dedi"), code);
}

static void receive(void)
{
	i64 k = 0;
	for (u64 end = now_us() + 25000; in >= 0 && now_us() < end && (k = SYS(SYS_POLL, in, 5)) > 0;) {
		if (ngot + (u64)k + 1 > cap_got) {
			u64 c = cap_got * 2 + (u64)k + 65536;
			u8 *p = c < 40u << 20 ? realloc(got, c) : NULL;
			if (!p) {
				strlcpy(message, L("Bellek yetmedi"), sizeof message);
				stop();
				return;
			}
			got = p, cap_got = c;
		}
		if ((k = read(in, got + ngot, (u64)k)) <= 0)
			break;
		ngot += (u64)k;
	}
	if (in >= 0 && k < 0)
		arrived();
}

static void back(void)
{
	if (nbeen < 2 || child >= 0)
		return;
	back_to = nbeen - 1;
	char u[URL_MAX], from[300];
	strlcpy(u, been[back_to - 1].url, URL_MAX), strlcpy(from, been[back_to - 1].from, 300);
	go(u, from);
}

static void draw_page(int y0, int h, int *link)
{
	const struct theme *t = &a.t;
	int w = MIN(a.c.w - PAD - 12, 760), x0 = PAD;  // The text begins at PAD; 12 is kept for the bar at the right.
	if (laid_w != w)
		lay_out(w);
	for (int i = 0; jump && i < nln; i++)
		if (ln[i].to > jump)
			scroll = ln[i].y, jump = 0;
	jump = 0;
	scroll = MAX(0, MIN(scroll, tall + 40 - h));
	struct canvas c = clip(a.c, 0, y0, a.c.w, h);
	int lo = 0, hi = nln;
	while (lo < hi) {  // The first line that can be seen.
		int m = (lo + hi) / 2;
		if (ln[m].y + ln[m].h < scroll - 16)
			lo = m + 1;
		else
			hi = m;
	}
	for (; lo < nln && ln[lo].y - scroll + 16 < h; lo++) {
		int x = x0, y = y0 + 16 + ln[lo].y - scroll, m = ln[lo].mark;
		for (int i = ln[lo].from; i < ln[lo].to; m++) {
			int e = MIN(ln[lo].to, mark_end(m));
			if (e <= i)
				continue;
			int font = font_of(d.marks[m].style), l = d.marks[m].link, th = text_h(font), ty = y + (ln[lo].h - th) / 2;
			int sw = text_wn(font, d.text + i, e - i);
			textn(&c, font, x, ty, d.text + i, e - i, l ? t->accent : t->text);
			if (l && a.my >= y0 && a.my < y0 + h && over(&a, x, y, sw, ln[lo].h)) {
				fill(&c, x, ty + th - 1, sw, 1, t->accent);
				*link = l;
			}
			x += sw, i = e;
		}
	}
	if (tall + 40 > h) {
		int bar = MAX(24, (int)((i64)h * h / (tall + 40)));
		rrect(&c, a.c.w - 8, y0 + (int)((i64)(h - bar) * scroll / MAX(1, tall + 40 - h)), 5, bar, 2.5f, t->line);
	}
}

static void draw(void)
{
	const struct theme *t = &a.t;
	int h = a.c.h - TOP, link = 0;
	char next[URL_MAX];
	fill(&a.c, 0, 0, a.c.w, a.c.h, t->bg);
	draw_page(TOP, h, &link);
	next[0] = 0;
	if (link && url_join(d.base[0] && url[0] ? d.base : url[0] ? url : "https://example.com/", d.links[link], next))
		next[0] = 0;
	const char *low = message[0] ? message : child >= 0 ? L("Yükleniyor") : next;
	if (low[0]) {  // A note at the bottom left, with the same padding as the text of the page.
		int w = MIN(text_w(F_SMALL, low) + 24, a.c.w - 2 * PAD), y = a.c.h - PAD - CTL;
		rrect(&a.c, PAD, y, w, CTL, 8, t->panel);
		rframe(&a.c, PAD, y, w, CTL, 8, 1, message[0] ? t->danger : t->line);
		text_fit(&a.c, F_SMALL, PAD + 12, y + (CTL - text_h(F_SMALL)) / 2, w - 24, low, message[0] ? t->danger : t->text);
	}
	// The top row: the back arrow, the address, a note that it is not encrypted, and the button at the right.
	fill(&a.c, 0, TOP - 1, a.c.w, 1, t->line);
	if (button(&a, PAD, GAP, CTL, CTL, "←", nbeen > 1 && child < 0 ? B_PLAIN : B_OFF))
		back();
	int open = !strncmp(url, "http:", 5), bx = a.c.w - PAD - button_w(child >= 0 ? L("Durdur") : L("Git"));
	int warn = open ? text_w(F_SMALL, L("Şifresiz")) + GAP : 0;
	int fx = PAD + CTL + GAP, fw = bx - GAP - warn - fx;
	if (a.ev.type == EV_DOWN) {
		int was = typing;
		typing = over(&a, fx, GAP, fw, CTL);
		if (typing && !was)
			f.at = (int)strlen(f.s);
	}
	field_draw(&a.c, t, &f, fx, GAP, fw, CTL, L("Adres"), typing && a.focused);
	if (open)
		text(&a.c, F_SMALL, bx - GAP - text_w(F_SMALL, L("Şifresiz")), GAP + (CTL - text_h(F_SMALL)) / 2, L("Şifresiz"), t->danger);
	if (child >= 0) {
		if (button(&a, bx, GAP, button_w(L("Durdur")), CTL, L("Durdur"), B_PLAIN))
			stop(), back_to = 0;
	} else if (button(&a, bx, GAP, button_w(L("Git")), CTL, L("Git"), f.s[0] ? B_MAIN : B_OFF)) {
		back_to = 0;
		go(f.s, "");
	}
	if (next[0] && a.my >= TOP && a.clicked && a.py >= TOP && a.px - a.mx < 6 && a.mx - a.px < 6 && a.py - a.my < 6 && a.my - a.py < 6) {
		a.again = 1, back_to = 0;
		go(next, url);
	}
}

static void key(void)
{
	int k = (int)a.ev.key, page = a.c.h - TOP - 60;
	if (a.ev.mods & MOD_CTRL && k == K_L) {
		typing = 1, f = (struct field){{0}, 0};
	} else if (a.ev.mods & MOD_CTRL && k == K_R) {
		if (url[0] && child < 0) {
			char u[URL_MAX], from[300];
			back_to = nbeen;
			been[nbeen - 1].scroll = scroll;
			strlcpy(u, url, URL_MAX), strlcpy(from, been[nbeen - 1].from, 300);
			go(u, from);
		}
	} else if (k == K_ESC) {
		stop(), back_to = 0, message[0] = 0;
	} else if (typing && a.ev.ch == '\n') {
		back_to = 0;
		go(f.s, "");
	} else if (typing && k != K_UP && k != K_DOWN && k != K_PGUP && k != K_PGDN) {
		field_key(&f, &a.ev);
	} else if (k == K_BACK) {
		back();
	} else {
		scroll += k == K_UP ? -40 : k == K_DOWN ? 40 : k == K_PGUP ? -page : k == K_PGDN || a.ev.ch == ' ' ? page : 0;
		scroll = k == K_HOME ? 0 : k == K_END ? tall : scroll;
	}
}

int main(int c, char **v)
{
	if (!app_open(&a, N("Gezgin"), 860, 560))
		return 1;
	a.title = NULL;
	home();
	if (c > 1)
		go(v[1], "");
	while (app_next(&a, child >= 0 ? 10 : 500)) {
		if (a.ev.type == EV_KEY)
			key();
		else if (a.ev.type == EV_WHEEL)
			scroll -= (int)a.ev.key * 60;
		else if (a.ev.type == EV_THEME && !url[0])
			home();
		if (child >= 0)
			receive();
		draw();
		app_about(&a, url);
		app_show(&a);
	}
	stop();
	return 0;
}
