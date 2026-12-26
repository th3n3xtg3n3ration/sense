// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The browser. It shows the words and the pictures of a page, follows its links and sends what is written
// into a form. It has no scripts, and keeps nothing about where one has been. Another program ("fetch")
// talks to the servers, so the window never waits. A picture goes from there straight into "picture", which
// can reach nothing: what comes here is dots.
#include "gfx.h"
#include "html.h"
#include "http.h"
#include "image.h"

#define TOP (GAP + CTL + GAP)  // The top row, and the line under it.
#define LOG 50
#define WIDE 760     // The widest line, and the widest picture.
#define SEARCH "https://html.duckduckgo.com/html/"
enum { K_BACK = 14, K_L = 38, K_R = 19, K_HOME = 102, K_UP = 103, K_PGUP = 104, K_END = 107, K_DOWN = 108, K_PGDN = 109, K_ESC = 1 };

static struct app a;
static struct doc d;
static struct field f;
static struct ln { int from, to, y, h, mark, fold; } *ln;
static int jump, nln, cap_ln, tall, scroll, typing = 1, laid_w;

// Where one has been: the address, the page that led there, and how far down.
static struct { char url[URL_MAX], from[300]; int scroll; } been[LOG];
static int nbeen, back_to;

static int child = -1, in = -1;
static u8 *got;
static u64 ngot, cap_got;
static char want[URL_MAX], want_from[300], url[URL_MAX], message[200];

// The pictures of the page, in the order of d.pics. A few are fetched at a time, those near what is seen first.
enum { P_WAIT, P_COMES, P_THERE, P_NONE };
static struct shot { int state, w, h; u32 *px; } shots[300];
static struct loader { int pic, a, b, in; u64 n; int size[2]; } loaders[3] = {{-1, 0, 0, 0, 0, {0}}, {-1, 0, 0, 0, 0, {0}}, {-1, 0, 0, 0, 0, {0}}};
static u64 held;                // How many bytes of dots there are.
#define HELD_MOST (56u << 20)

// The boxes of the page that one can write into, in the order of d.ctls. In `box` is the one that has the keys.
static struct field boxes[12];
static int box = -1;
static int sure;                // The form that waits for a second press, because its words go somewhere unexpected.
static int box_of(int ctl)
{
	int k = 0;
	for (int i = 0; i < ctl; i++)
		k += d.ctls[i].kind == CTL_TEXT;
	return k < LEN(boxes) ? k : -1;
}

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
	int h = from == to ? 10 : 0, it = to > from ? d.marks[m].item : 0;
	if (it > 0 && shots[it - 1].h)
		h = shots[it - 1].h + 12;
	else if (it < 0)
		h = CTL + 12;
	if (h > 10) {
		ln[nln++] = (struct ln){from, to, tall, h, m, 0}, tall += h;
		return;
	}
	for (int k = m; k < d.nmarks && d.marks[k].at < MAX(to, from + 1); k++)
		if (to > from)
			h = MAX(h, text_h(font_of(d.marks[k].style)) + (d.marks[k].style == ST_PRE ? 2 : 6));
	ln[nln++] = (struct ln){from, to, tall, h, m, 0};
	tall += h;
}

// A long list with nothing in it but links is a menu, and is folded to one line until somebody opens it.
#define MENU 20
static int opened[20], nopened;
static int menu_at(int i, int m, int *end)
{
	int n = 0;
	for (*end = i; i + 4 < d.n && !memcmp(d.text + i, "\xE2\x80\xA2 ", 4); n++) {
		for (i += 4; i < d.n && d.text[i] != '\n'; i++) {
			while (mark_end(m) <= i)
				m++;
			if (!d.marks[m].link && d.text[i] != ' ')
				return n;
		}
		*end = i;
		while (i < d.n && d.text[i] == '\n')
			i++;
	}
	return n;
}

// Breaks the text into lines that are w wide.
static void lay_out(int w)
{
	int from = 0, m = 0, i = 0, x = 0, fm = 0, looked = 0;
	nln = 0, tall = 0, laid_w = w;
#define UP_TO(pos) while (m + 1 < d.nmarks && d.marks[m + 1].at <= (pos)) m++
	while (d.nmarks && i < d.n) {
		int e = i;
		UP_TO(i);
		if (i == from && i >= looked && d.text[i] == '\xE2') {
			int end, n = menu_at(i, m, &end), open = 0;
			for (int k = 0; k < nopened; k++)
				open |= opened[k] == i;
			looked = end;
			if (n >= MENU && !open) {
				int was = nln;
				add_line(i, end, m);
				if (nln > was)
					ln[was].fold = n, tall += 30 - ln[was].h, ln[was].h = 30;
				i = end + (end < d.n), from = i, x = 0;
				UP_TO(i);
				fm = m;
				continue;
			}
		}
		if (d.marks[m].item && i == from && (d.marks[m].item < 0 || shots[d.marks[m].item - 1].h)) {  // A picture or a box has its line.
			i = MIN(mark_end(m), d.n);
			add_line(from, i, m);
			i += i < d.n && d.text[i] == '\n', from = i, x = 0;
			UP_TO(i);
			fm = m;
			continue;
		}
		while (e < d.n && d.text[e] != ' ' && d.text[e] != '\n')
			e++;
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

static void loader_end(struct loader *l, int state)
{
	if (l->pic < 0)
		return;
	close(l->in);
	for (int i = 0; i < 2; i++) {  // Those that are done end by themselves.
		int pid = i ? l->b : l->a;
		if (pid > 0 && SYS(SYS_WAIT, pid, state == P_THERE ? 100 : 1) == E_AGAIN)
			SYS(SYS_KILL, pid), SYS(SYS_WAIT, pid, -1);
	}
	struct shot *p = &shots[l->pic];
	p->state = state, l->pic = -1;
	if (state == P_NONE && p->px)
		held -= (u64)p->w * (u64)p->h * 4 * S * S, free(p->px), p->px = NULL;
	if (state == P_NONE)
		p->h = 0;  // The words that stand for it are shown.
	laid_w = -1, a.again = 1;
}

// Many pages have their tools between the heading and the first sentence. When those are many lines, the page is
// opened at the first sentence or the first large picture. What is above it is one turn of the wheel away.
static int first_words(int from)
{
	int lines = 0;
	for (int i = from, m = 0; i < d.n; i++, lines++) {
		int own = 0, start = i;
		while (mark_end(m) <= i)
			m++;
		if (d.marks[m].item > 0 && d.pics[d.marks[m].item - 1].w >= 160)
			own = 80;
		for (; i < d.n && d.text[i] != '\n'; i++) {
			while (mark_end(m) <= i)
				m++;
			own += !d.marks[m].link;
		}
		if (own >= 80)
			return lines > 12 ? start : from;
	}
	return from;
}

static void show(const char *s, u64 n, const char *type)
{
	for (int i = 0; i < LEN(loaders); i++)
		loader_end(&loaders[i], P_NONE);
	for (int i = 0; i < LEN(shots); i++)
		free(shots[i].px);
	memset(shots, 0, sizeof shots), memset(boxes, 0, sizeof boxes);
	held = 0, box = -1, sure = 0, nln = 0, nopened = 0;
	html_free(&d);
	html_items = 1;
	html_read(&d, s, n, type);
	for (int i = 0; i < d.npics; i++)
		if (d.pics[i].w && d.pics[i].h)  // The room is there before the picture is, so that nothing moves.
			shots[i].w = MIN(d.pics[i].w, WIDE), shots[i].h = MAX(1, MIN((int)((i64)d.pics[i].h * shots[i].w / d.pics[i].w), PICTURE_TALL));
	for (int i = 0; i < d.nctls; i++)
		if (d.ctls[i].kind == CTL_TEXT && box_of(i) >= 0)
			strlcpy(boxes[box_of(i)].s, d.ctls[i].value, sizeof boxes[0].s);
	laid_w = 0, scroll = 0, jump = first_words(d.start);
}

static void load(struct loader *l, int k)
{
	int one[2], two[2];
	char to[URL_MAX], w[12], h[12], most[12], bg[12];
	shots[k].state = P_NONE;
	if (url_join(d.base[0] ? d.base : url, d.pics[k].src, to) || SYS(SYS_PIPE, one) < 0)
		return;
	if (SYS(SYS_PIPE, two) < 0) {
		close(one[0]), close(one[1]);
		return;
	}
	// Most pictures that are clear in places were drawn for a white page.
	fmt(w, sizeof w, "%d", d.pics[k].w), fmt(h, sizeof h, "%d", d.pics[k].h), fmt(most, sizeof most, "%d", WIDE), fmt(bg, sizeof bg, "%d", 0xF2F2F4);
	l->a = spawn("/programs/fetch", (const char *[]){"fetch", "--sayfa", url, to, NULL}, (int[]){-1, one[1], -1}, 0);
	l->b = spawn("/programs/picture", (const char *[]){"picture", "--dots", w, h, most, bg, NULL}, (int[]){one[0], two[1], -1}, 0);
	close(one[0]), close(one[1]), close(two[1]);
	l->in = two[0], l->n = 0, l->pic = k, shots[k].state = P_COMES;
	if (l->a < 0 || l->b < 0)
		loader_end(l, P_NONE);
}

// Takes what has come of a picture: its size, and then the dots.
static void take(struct loader *l)
{
	struct shot *p = &shots[l->pic];
	i64 k = 0;
	for (u64 end = now_us() + 12000; now_us() < end && (k = SYS(SYS_POLL, l->in, 0)) > 0;) {
		u64 all = p->px ? (u64)p->w * (u64)p->h * 4 * S * S : 0;
		if (l->n < sizeof l->size) {
			k = read(l->in, (u8 *)l->size + l->n, sizeof l->size - l->n);
			l->n += (u64)MAX(k, 0);
			if (l->n < sizeof l->size)
				continue;
			int w = l->size[0], h = l->size[1];
			u64 need = w > 0 && h > 0 && w <= WIDE && h <= PICTURE_TALL ? (u64)w * (u64)h * 4 * S * S : 0;
			if (!need || held + need > HELD_MOST || !(p->px = malloc(need))) {
				loader_end(l, P_NONE);
				return;
			}
			held += need, p->w = w, p->h = h;
			memset(p->px, 0, need);
			continue;
		}
		u64 at = l->n - sizeof l->size;
		if (at < all)
			k = read(l->in, (u8 *)p->px + at, MIN(all - at, (u64)k)), l->n += (u64)MAX(k, 0);
		if (l->n - sizeof l->size >= all) {
			loader_end(l, P_THERE);
			return;
		}
	}
	if (k < 0 && k != E_AGAIN)
		loader_end(l, P_NONE);
}

static int pictures(int h)  // Is any on its way?
{
	int busy = 0;
	for (int i = 0; i < LEN(loaders); i++) {
		struct loader *l = &loaders[i];
		if (l->pic >= 0)
			take(l);
		for (int j = 0; l->pic < 0 && laid_w > 0 && child < 0 && url[0] && j < nln; j++) {
			int it = ln[j].to > ln[j].from ? d.marks[ln[j].mark].item : 0;
			if (it > 0 && shots[it - 1].state == P_WAIT && ln[j].y + ln[j].h > scroll - h && ln[j].y < scroll + 2 * h)
				load(l, it - 1);
		}
		busy |= l->pic >= 0;
	}
	return busy;
}

static void home(void)
{
	char s[1600];
	fmt(s, sizeof s, "<h1>%s</h1><form action=" SEARCH "><input name=q placeholder=\"%s\"><button>.</button></form><p>%s<p>%s<ul><li><a href=https://%s.wikipedia.org/>%s</a><li><a href=https://www.gutenberg.org/>%s</a>"
	    "<li><a href=https://example.com/>example.com</a></ul>", L("Gezgin"),
	    L("İnternette ara"),
	    L("Yukarıya bir adres ya da aranacak bir söz yaz ve Enter'a bas. Aranan söz DuckDuckGo'ya gider. Gezgin yazıları, resimleri ve formları gösterir. Betik çalıştırmaz, bu yüzden bazı sayfalar boş ya da eksik görünür."),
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

// Without a page that led here (from), a person asked for it. With `words` they are sent there.
static void go_with(const char *address, const char *from, const char *words, u64 nwords)
{
	int out[2], give[2] = {-1, -1};
	struct url u;
	char look[URL_MAX];
	stop();
	if (!from[0] && !strstr(address, "://") && (strchr(address, ' ') || !(strchr(address, '.') || strchr(address, ':'))) &&
	    address[0] && !url_ask(SEARCH, (const char *[]){"q"}, &address, 1, look))
		address = look;  // Words, and no address.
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
	if (words && SYS(SYS_PIPE, give) < 0) {
		close(out[0]), close(out[1]);
		return;
	}
	child = spawn("/programs/fetch", (const char *[]){"fetch", words ? "--gonder" : "--sayfa", want_from, want, NULL}, (int[]){give[0], out[1], -1}, 0);
	close(out[1]);
	if (words) {
		close(give[0]);
		for (i64 k; child >= 0 && nwords && (k = write(give[1], words, nwords)) > 0; words += k)
			nwords -= (u64)k;
		close(give[1]);
	}
	if (child < 0) {
		strlcpy(message, error_text(child), sizeof message);
		close(out[0]);
		return;
	}
	in = out[0], ngot = 0, typing = 0;
	strlcpy(f.s, want, sizeof f.s), f.at = 0;
}

static void go(const char *address, const char *from) { go_with(address, from, NULL, 0); }

// Sends what is written in the form of this control. What went as a message is never sent again by itself:
// "back" and "again" only ask for the page.
static void send(int ctl)
{
	static char words[FORM_MAX];
	const char *name[31], *value[31];
	char to[URL_MAX], ask[URL_MAX];
	int n = 0, form = d.ctls[ctl].form;
	const struct form *fo = &d.forms[form - 1];
	if (fo->lacks) {
		strlcpy(message, L("Bu form gönderilmedi: parola, dosya ya da listeden seçim istiyor, gezgin bunları veremez"), sizeof message);
		return;
	}
	for (int i = 0; i < d.nctls && n < 30; i++)
		if (d.ctls[i].form == form && d.ctls[i].kind != CTL_SEND && (d.ctls[i].kind == CTL_HIDDEN || box_of(i) >= 0))
			name[n] = d.ctls[i].name, value[n++] = d.ctls[i].kind == CTL_TEXT ? boxes[box_of(i)].s : d.ctls[i].value;
	const char *base = d.base[0] ? d.base : url[0] ? url : SEARCH;
	int e = url_join(base, fo->to[0] ? fo->to : url, to);
	u64 nwords = 0;
	if (fo->post) {  // The button is a part of the message.
		for (int i = 0; i < d.nctls; i++)
			if (d.ctls[i].form == form && d.ctls[i].kind == CTL_SEND && d.ctls[i].name[0]) {
				name[n] = d.ctls[i].name, value[n++] = d.ctls[i].value;
				break;
			}
		nwords = form_text(name, value, n, words, sizeof words);
	}
	if (e || (fo->post ? !nwords : url_ask(to, name, value, n, ask))) {
		strlcpy(message, L("Bu form gönderilemedi"), sizeof message);
		return;
	}
	if (fo->post) {
		struct url there, here;
		int other = url_parse(to, &there) || url_parse(url, &here) || strcmp(there.host, here.host);
		if ((other || !there.secure) && sure != form) {
			sure = form;
			fmt(message, sizeof message, there.secure ? L("Yazdıkların %s sitesine gidecek. Göndermek için yeniden bas") : L("Yazdıkların %s sitesine şifresiz gidecek. Göndermek için yeniden bas"), there.host);
			return;
		}
		back_to = 0, a.again = 1;
		go_with(to, url, words, nwords);
		return;
	}
	back_to = 0, a.again = 1;
	go(ask, url);
}

// The results of the search lead through its own server, which would then know what was opened. The address itself is in there.
static void straight(char *u)
{
	const char *p = strstr(u, "duckduckgo.com/l/?uddg=");
	char o[URL_MAX];
	int n = 0;
	for (p = p ? p + 23 : ""; *p && *p != '&'; p++) {
		int v = (u8)*p;
		if (*p == '%' && p[1] && p[2]) {
			v = 0;
			for (int i = 1; i < 3; i++)
				v = v * 16 + (p[i] <= '9' ? p[i] - '0' : (p[i] | 32) - 'a' + 10);
			p += 2;
		}
		if (v <= 32 || v > 255)
			return;
		o[n++] = (char)v;
	}
	o[n] = 0;
	if (!strncmp(o, "http", 4))
		strlcpy(u, o, URL_MAX);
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

static const char *alt_of(const struct ln *l)  // The words that stand for a picture, or in an empty box.
{
	static char s[200];
	strlcpy(s, d.text + l->from, MIN(sizeof s, (u64)(l->to - l->from) + 1));
	return s;
}

static void draw_page(int y0, int h, int *link, int *ask)
{
	const struct theme *t = &a.t;
	int w = MIN(a.c.w - PAD - 12, WIDE), x0 = PAD, pressed = a.ev.type == EV_DOWN;  // The text begins at PAD; 12 is kept for the bar at the right.
	if (laid_w != w) {
		int top = 0, was = nln && !jump;  // What was at the top stays there when a picture above it has come.
		while (top + 1 < nln && ln[top + 1].y <= scroll)
			top++;
		int from = was ? ln[top].from : 0, off = was ? scroll - ln[top].y : 0;
		lay_out(w);
		for (int i = 0; was && i < nln && ln[i].from <= from; i++)
			scroll = ln[i].y + off;
	}
	if (pressed)
		box = -1;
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
		int x = x0, y = y0 + 16 + ln[lo].y - scroll, m = ln[lo].mark, it = ln[lo].to > ln[lo].from ? d.marks[m].item : 0;
		if (ln[lo].fold) {
			char s[80];
			fmt(s, sizeof s, L("%d bağlantılık listeyi aç"), ln[lo].fold);
			int sw = text_w(F_UI, s), in = a.my >= y0 && a.my < y0 + h && over(&a, x, y, sw, ln[lo].h);
			text(&c, F_UI, x, y + (ln[lo].h - text_h(F_UI)) / 2, s, in ? t->accent : t->muted);
			if (in && pressed && nopened < LEN(opened))
				opened[nopened++] = ln[lo].from, laid_w = -1, a.again = 1;
			continue;
		}
		if (it > 0 && shots[it - 1].h) {
			const struct shot *p = &shots[it - 1];
			int l = d.marks[m].link, pw = MIN(p->w, w);
			if (p->state == P_THERE) {
				struct canvas from = canvas_of(p->px, p->w, p->h), in = clip(c, x, y, pw, p->h);
				picture(&in, x, y, &from);
			} else {
				rrect(&c, x, y, pw, p->h, 8, t->panel);
				if (p->h > 24)
					text_fit(&c, F_SMALL, x + 12, y + (p->h - text_h(F_SMALL)) / 2, pw - 24, d.text[ln[lo].from] == '\xC2' && ln[lo].to - ln[lo].from == 2 ? "" : alt_of(&ln[lo]), t->muted);
			}
			if (l && a.my >= y0 && a.my < y0 + h && over(&a, x, y, pw, p->h)) {
				rframe(&c, x, y, pw, p->h, 2, 1.6f, t->accent);
				*link = l;
			}
			continue;
		}
		if (it < 0) {
			int k = -it - 1, b = box_of(k), last = 1, bw = button_w(d.forms[d.ctls[k].form - 1].post ? L("Gönder") : L("Ara")), fw = MIN(420, w - GAP - bw);
			if (b < 0)
				continue;
			for (int i = k + 1; i < d.nctls; i++)
				last &= d.ctls[i].kind != CTL_TEXT || d.ctls[i].form != d.ctls[k].form;
			if (pressed && a.my >= y0 && over(&a, x, y, fw, CTL))
				box = b, boxes[b].at = (int)strlen(boxes[b].s);
			field_draw(&c, t, &boxes[b], x, y, fw, CTL, d.text[ln[lo].from] == '\xC2' ? "" : alt_of(&ln[lo]), box == b && a.focused);
			if (last && y >= y0) {
				struct canvas all = a.c;
				a.c = c;
				if (button(&a, x + fw + GAP, y, bw, CTL, d.forms[d.ctls[k].form - 1].post ? L("Gönder") : L("Ara"), B_PLAIN))
					*ask = k;
				a.c = all;
			}
			continue;
		}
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
	int h = a.c.h - TOP, link = 0, ask = -1;
	char next[URL_MAX];
	fill(&a.c, 0, 0, a.c.w, a.c.h, t->bg);
	draw_page(TOP, h, &link, &ask);
	next[0] = 0;
	if (link && url_join(d.base[0] && url[0] ? d.base : url[0] ? url : "https://example.com/", d.links[link], next))
		next[0] = 0;
	straight(next);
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
		if (typing)
			box = -1;
		if (typing && !was)
			f.at = (int)strlen(f.s);
	}
	field_draw(&a.c, t, &f, fx, GAP, fw, CTL, L("Adres ya da aranacak söz"), typing && a.focused);
	if (open)
		text(&a.c, F_SMALL, bx - GAP - text_w(F_SMALL, L("Şifresiz")), GAP + (CTL - text_h(F_SMALL)) / 2, L("Şifresiz"), t->danger);
	if (child >= 0) {
		if (button(&a, bx, GAP, button_w(L("Durdur")), CTL, L("Durdur"), B_PLAIN))
			stop(), back_to = 0;
	} else if (button(&a, bx, GAP, button_w(L("Git")), CTL, L("Git"), f.s[0] ? B_MAIN : B_OFF)) {
		back_to = 0;
		go(f.s, "");
	}
	if (ask >= 0)
		send(ask);
	else if (next[0] && a.my >= TOP && a.clicked && a.py >= TOP && a.px - a.mx < 6 && a.mx - a.px < 6 && a.py - a.my < 6 && a.my - a.py < 6) {
		a.again = 1, back_to = 0;
		go(next, url);
	}
}

static void key(void)
{
	int k = (int)a.ev.key, page = a.c.h - TOP - 60;
	if (a.ev.mods & MOD_CTRL && k == K_L) {
		typing = 1, box = -1, f = (struct field){{0}, 0};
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
	} else if (box >= 0 && a.ev.ch == '\n') {
		for (int i = 0; i < d.nctls; i++)
			if (d.ctls[i].kind == CTL_TEXT && box_of(i) == box) {
				send(i);
				break;
			}
	} else if (box >= 0 && k != K_UP && k != K_DOWN && k != K_PGUP && k != K_PGDN) {
		field_key(&boxes[box], &a.ev);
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
	int busy = 0;
	while (app_next(&a, child >= 0 || busy ? 10 : 500)) {
		if (a.ev.type == EV_KEY)
			key();
		else if (a.ev.type == EV_WHEEL)
			scroll -= (int)a.ev.key * 60;
		else if (a.ev.type == EV_THEME && !url[0])
			home();
		if (child >= 0)
			receive();
		busy = pictures(a.c.h - TOP);
		draw();
		app_about(&a, url);
		app_show(&a);
	}
	stop();
	for (int i = 0; i < LEN(loaders); i++)
		loader_end(&loaders[i], P_NONE);
	return 0;
}
