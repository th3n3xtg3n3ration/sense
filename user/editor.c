// The text editor.
#include "assistant.h"
#include "gfx.h"

static struct app a;
static char *buf, path[PATH_MAX], msg[160];
static int len, cap, at, mark = -1, scroll, changed, naming, asking, goal = -1;
static struct field name;
static struct menu menu;

// The top row is CTL high, with a GAP above and below it. The text begins below it.
#define TOP (GAP + CTL + GAP)
enum { C_CUT = 1, C_COPY, C_PASTE, C_ALL, C_ASK };  // What the menu of the text can do.

// The words that the language model suggests are shown in grey after the caret,
// and Tab takes them. The model runs in a process of its own.
static int to_model = -1, from_model = -1, waiting, ask_again, hint_at, hint_len;
static u32 got;
static char hint[260], reply[260];

// The large model works on the marked part of the text, or on all of it. What it
// writes is shown below, and goes into the text only when the person takes it.
#define PANEL 212
static struct zeka z;
static struct field order;
static char *answer;
static int panel, there, nanswer, lo_, hi_;

static int reserve(int n)
{
	if (n < cap)
		return 1;
	char *b = realloc(buf, (u64)n * 2 + 64);
	if (b)
		buf = b, cap = n * 2 + 64;
	return b != NULL;
}

static void cut(int from, int to)
{
	memmove(buf + from, buf + to, (u64)(len - to + 1));
	len -= to - from, at = from, mark = -1;
	if (from != to)
		changed = 1;
}

static int cut_marked(void)
{
	if (mark < 0 || mark == at)
		return mark = -1, 0;
	cut(MIN(mark, at), MAX(mark, at));
	return 1;
}

static void insert(const char *s, int n)
{
	cut_marked();
	if (len + n > 20 << 20 || !reserve(len + n + 1)) {
		strlcpy(msg, L("Bellek yetmedi"), sizeof msg);
		return;
	}
	memmove(buf + at + n, buf + at, (u64)(len - at + 1));
	memcpy(buf + at, s, (u64)n);
	len += n, at += n, changed = 1;
}

static int can_hint(void)
{
	return (at == len || buf[at] == '\n') && (mark < 0 || mark == at) && !naming && !asking;
}

static void hint_ask(void)
{
	char b[1204];
	int n = MIN(at, 1200);
	hint[0] = 0;
	ask_again = waiting;
	static u64 seen = ~0ull;
	static int on;
	if (waiting || n < 8 || !can_hint())
		return;
	if (seen != settings_version())
		seen = settings_version(), on = settings_load().suggest;
	if (!on)
		return;
	if (to_model < 0) {
		int in[2], out[2];
		if (SYS(SYS_PIPE, in) < 0)
			return;
		if (SYS(SYS_PIPE, out) < 0) {
			close(in[0]), close(in[1]);
			return;
		}
		int e = spawn("/programs/suggest", (const char *[]){"suggest", NULL}, (int[]){in[0], out[1], 2}, SPAWN_DETACH);
		close(in[0]), close(out[1]);
		if (e < 0) {
			close(in[1]), close(out[0]);
			return;
		}
		to_model = in[1], from_model = out[0];
	}
	while (n && (buf[at - n] & 0xC0) == 0x80)
		n--;
	memcpy(b, &n, 4), memcpy(b + 4, buf + at - n, (u64)n);
	hint_at = at, hint_len = len, got = 0;
	waiting = write(to_model, b, (u64)n + 4) == n + 4;
}

static void hint_read(void)
{
	i64 k = 0;
	while (waiting && (k = SYS(SYS_POLL, from_model)) > 0 && (k = read(from_model, reply + got, got < 4 ? 4 - got : sizeof reply - 1 - got)) > 0) {
		u32 n = 0;
		got += (u32)k;
		memcpy(&n, reply, 4);
		if (got < 4 || got < n + 4)
			continue;
		waiting = 0, reply[n + 4] = 0;
		if (hint_at == at && hint_len == len && can_hint())
			strlcpy(hint, reply + 4, sizeof hint);
		else
			ask_again = 1;
	}
	if (k < 0) {  // The model has stopped. The next letter starts it again.
		close(to_model), close(from_model);
		to_model = from_model = -1, waiting = 0;
	}
	if (ask_again && !waiting)
		hint_ask();
}

static void help_ask(const char *what)
{
	static char q[9000];
	lo_ = mark < 0 || mark == at ? 0 : MIN(mark, at), hi_ = mark < 0 || mark == at ? len : MAX(mark, at);
	if (hi_ - lo_ > 7000) {
		strlcpy(msg, L("Bu, bir seferde okuyabileceğimden uzun"), sizeof msg);
		return;
	}
	int n = fmt(q, sizeof q, "%s\n\nThe text:\n", what);
	memcpy(q + n, buf + lo_, (u64)(hi_ - lo_)), q[n + hi_ - lo_] = 0;
	if (!answer && !(answer = malloc(16384)))
		return;
	answer[nanswer = 0] = 0;
	zeka_ask(&z, (const char *[]){q, NULL}, 900, 30);
}

static void help_hear(void)
{
	char t[65];
	for (int i = 0, n; i < 20 && z.busy; i++)
		if ((n = zeka_read(&z, t, 0)) && nanswer + n < 16383)
			memcpy(answer + nanswer, t, (u64)n), answer[nanswer += n] = 0;
}

// A text in lines, of which the last ones are shown.
static void help_text(int x, int y, int w, int h, const char *s)
{
	static int from[400], to[400];
	int n = 0, lh = text_h(F_UI) + 3;
	for (int i = 0; s[i] && n < 400;) {
		int k = i, space = -1;
		while (s[k] && s[k] != '\n' && text_wn(F_UI, s + i, utf8_forward(s, k) - i) <= w) {
			if (s[k] == ' ')
				space = k;
			k = utf8_forward(s, k);
		}
		if (s[k] && s[k] != '\n' && space > i)
			k = space;
		if (k == i && s[k] != '\n')
			k = utf8_forward(s, k);
		from[n] = i, to[n++] = k;
		i = k + (s[k] == '\n' || s[k] == ' ');
	}
	struct canvas c = clip(a.c, x, y, w, h);
	int first = MAX(0, n - h / lh);
	for (int i = first; i < n; i++)
		textn(&c, F_UI, x, y + (i - first) * lh, s + from[i], to[i] - from[i], a.t.text);
}

static void draw_help(void)
{
	static const struct { const char *label, *what; } W[] = {
		{N("Özetle"), "Sum up this text in a few sentences, in the language of the text. Answer with only the summary."},
		{N("Düzelt"), "Correct the spelling and grammar of this text and make it read well. Keep its language and its meaning. Answer with only the text."},
		{N("Çevir"), "Translate this text: into English if it is in Turkish, and into Turkish otherwise. Answer with only the translation."},
		{N("Devam et"), "Go on with this text in the same language and style, for one paragraph. Answer with only the new part."},
	};
	// The rows of the panel: the answer or the suggestions from the top, and a row of buttons
	// that ends at the bottom. The last row is CTL high, with PAD below it.
	int y = a.c.h - PANEL, x = PAD, bottom = a.c.h - PAD - CTL, w = a.c.w - 2 * PAD;
	fill(&a.c, 0, y, a.c.w, PANEL, a.t.panel), fill(&a.c, 0, y, a.c.w, 1, a.t.line);
	if (!z.busy && !nanswer) {
		for (int i = 0; i < LEN(W); i++)
			if (button_left(&a, &x, y + PAD, L(W[i].label), B_PLAIN))
				help_ask(W[i].what), a.again = 1;
		const char *s = z.trouble ? L(z.trouble) : L("Seçtiğin yerle, seçmediysen bütün yazıyla çalışır. Yazdıklarını kabul etmeden yazın değişmez.");
		text_fit(&a.c, F_SMALL, PAD, y + PAD + CTL + GAP, w, s, z.trouble ? a.t.danger : a.t.muted);
		const char *sor = L("Sor");
		int sor_x = a.c.w - PAD - button_w(sor);
		field_draw(&a.c, &a.t, &order, PAD, bottom, sor_x - GAP - PAD, CTL, L("Ya da ne yapacağımı söyle"), a.focused);
		if (button(&a, sor_x, bottom, button_w(sor), CTL, sor, order.s[0] ? B_MAIN : B_OFF) ||
		    (a.ev.type == EV_KEY && a.ev.ch == '\n' && order.s[0]))
			help_ask(order.s), a.again = 1;
		return;
	}
	char wait[64];
	fmt(wait, sizeof wait, L("Düşünüyor, %%%d"), MIN(z.percent, 100));
	help_text(PAD, y + PAD, w, bottom - GAP - (y + PAD), nanswer ? answer : wait);
	x = a.c.w - PAD;
	if (z.busy) {
		if (button_right(&a, &x, bottom, L("Durdur"), B_PLAIN))
			zeka_stop(&z);
		return;
	}
	int put = button_right(&a, &x, bottom, L("Yerine koy"), B_MAIN), add = button_right(&a, &x, bottom, L("Altına ekle"), B_PLAIN);
	int cancel = button_right(&a, &x, bottom, L("Vazgeç"), B_PLAIN);
	if (put || add) {
		hi_ = MIN(hi_, len), lo_ = MIN(lo_, hi_);
		if (put)
			mark = lo_, at = hi_;
		else
			mark = -1, at = hi_, insert("\n\n", hi_ ? 2 : 0);
		insert(answer, nanswer);
		nanswer = panel = 0, a.again = 1;
	}
	if (cancel)
		nanswer = 0, a.again = 1;
}

static void title(void)
{
	char t[NAME_MAX];
	const char *b = path;
	for (const char *p = path; *p; p++)
		if (*p == '/')
			b = p + 1;
	fmt(t, sizeof t, "%s%s", *b ? b : L("Adsız"), changed ? " •" : "");
	static char last[NAME_MAX];
	if (strcmp(t, last)) {
		strlcpy(last, t, sizeof last);
		SYS(SYS_WIN_TITLE, a.win, t);
	}
}

static int save(void)
{
	if (!path[0]) {
		naming = 1, strlcpy(name.s, L("yeni.txt"), sizeof name.s), name.at = 4;
		return 0;
	}
	int e = write_file(path, buf, (u64)len);
	if (e >= 0)
		changed = 0;
	fmt(msg, sizeof msg, e < 0 ? L("Kaydedilemedi: %s") : L("Kaydedildi: %s"), e < 0 ? error_text(e) : path);
	return e >= 0;
}

// Lines are wrapped to the window. This walks over them, and tells where the
// line that begins at `from` ends.
static int line_end(int from, int w)
{
	int x = 0, i = from, space = -1;
	while (i < len && buf[i] != '\n') {
		int next = utf8_forward(buf, i);
		x += buf[i] == '\t' ? 32 : text_wn(F_UI, buf + i, next - i) ;
		if (x > w && i > from)
			return space > from ? space : i;
		if (buf[i] == ' ')
			space = next;
		i = next;
	}
	return i;
}

static int span(int from, int to) { return text_wn(F_UI, buf + from, to - from); }

static int from_x(int start, int end, int x)
{
	int i = start;
	while (i < end) {
		int k = utf8_forward(buf, i);
		if (span(start, k) - span(i, k) / 2 > x)
			break;
		i = k;
	}
	return i;
}

static void move_line(int dir, int w)
{
	int s = 0, prev = -1;
	for (;;) {
		int e = line_end(s, w), next = e < len && buf[e] == '\n' ? e + 1 : e;
		if (at >= s && (at < next || e >= len || (at == e && buf[e] == '\n'))) {
			int x = goal >= 0 ? goal : span(s, at);
			if (dir < 0 && prev >= 0)
				at = from_x(prev, s - (buf[s - 1] == '\n'), x);
			else if (dir > 0 && e < len)
				at = from_x(next, line_end(next, w), x);
			goal = x;
			return;
		}
		prev = s, s = next;
	}
}

static void draw_text(int y0, int h, int follow)
{
	int lh = text_h(F_UI) + 4, w = a.c.w - 2 * PAD, y = 0, caret_y = 0, total = 0;
	struct canvas c = clip(a.c, 0, y0, a.c.w, h);
	int lo = mark < 0 ? 0 : MIN(mark, at), hi = mark < 0 ? 0 : MAX(mark, at);
	int press = (a.ev.type == EV_DOWN || (a.ev.type == EV_MOVE && a.down)) && a.py >= y0 && a.py < y0 + h && !naming && !asking && !a.menu && !menu.open;
	for (int s = 0;; y++) {
		int e = line_end(s, w), py = y0 + 8 + y * lh - scroll, nl = e < len && buf[e] == '\n';
		if (press && (a.my < py + lh || (e >= len && !nl)) && a.my >= (y ? py : -9999)) {
			at = from_x(s, e, a.mx - PAD);
			if (a.ev.type == EV_DOWN)
				mark = at;
			press = 0, goal = -1, a.again = 1;
		}
		if (py > y0 - lh && py < y0 + h) {
			int f = MAX(lo, s), t = MIN(hi, e + nl);
			if (f < t)
				fill(&c, PAD + span(s, f), py, MAX(4, span(s, MIN(t, e)) - span(s, f)), lh, (a.t.accent & 0xFFFFFF) | 0x50000000);
			int x = PAD;
			for (int i = s, k; i < e; i = k) {
				for (k = i; k < e && buf[k] != '\t'; k++)
					;
				x = textn(&c, F_UI, x, py + 2, buf + i, k - i, a.t.text);
				if (k < e)
					x += 32, k++;
			}
		}
		if (at >= s && (at < e || (at == e && (nl || e >= len)))) {
			caret_y = y * lh;
			if (a.focused && !naming)
				fill(&c, PAD + span(s, at), py, 2, lh, a.t.accent);
			if (a.focused && hint[0] && can_hint())
				text(&c, F_UI, PAD + 2 + span(s, at), py + 2, hint, a.t.muted);
		}
		if (!nl && e >= len)
			break;
		s = e + nl;
	}
	total = (y + 1) * lh + 16;
	int want = scroll;
	if (follow)
		want = MIN(caret_y, MAX(scroll, caret_y - h + lh + 16));
	want = MAX(0, MIN(want, total - h));
	if (want != scroll)
		scroll = want, a.again = 1;
}

static void act_menu(int what);

// The top row: the name at the left, and at the right the buttons. The row is
// used for the question and the name too, when the file is about to be saved.
static void top_normal(void)
{
	int x = a.c.w - PAD, y = GAP + (CTL - text_h(F_TITLE)) / 2;
	char t[NAME_MAX + 8];
	if (button_right(&a, &x, GAP, L("Kaydet"), changed ? B_MAIN : B_OFF))
		save();
	if (there) {
		int bw = button_w(L("Zekâ"));
		if (panel)  // Shown as chosen while its panel is open.
			rrect(&a.c, x - bw, GAP, bw, CTL, 8, a.t.hover);
		if (button_right(&a, &x, GAP, L("Zekâ"), panel ? B_FLAT : B_PLAIN))
			panel = !panel, order = (struct field){{0}, 0}, a.again = 1;
	}
	if (msg[0]) {
		text_fit(&a.c, F_UI, PAD, GAP + (CTL - text_h(F_UI)) / 2, x - PAD, msg, a.t.muted);
		return;
	}
	const char *b = path;
	for (const char *p = path; *p; p++)
		if (*p == '/')
			b = p + 1;
	fmt(t, sizeof t, "%s%s", path[0] ? b : L("Yeni belge"), changed ? " •" : "");
	text_fit(&a.c, F_TITLE, PAD, y, x - PAD, t, a.t.text);
}

static void top_naming(void)
{
	int x = a.c.w - PAD;
	int ok = button_right(&a, &x, GAP, L("Kaydet"), B_MAIN) || (a.ev.type == EV_KEY && a.ev.ch == '\n');
	if (button_right(&a, &x, GAP, L("Vazgeç"), B_PLAIN) || (a.ev.type == EV_KEY && a.ev.key == 1))
		naming = 0;
	field_draw(&a.c, &a.t, &name, PAD, GAP, x - PAD, CTL, L("Dosyanın adı"), 1);
	if (ok && name.s[0]) {
		struct sz_stat st;
		fmt(path, sizeof path, name.s[0] == '/' ? "%s" : "/documents/%s", name.s);
		naming = 0, a.again = 1;
		if (stat(path, &st) >= 0)
			strlcpy(msg, L("Bu adda bir dosya var, başka ad seç"), sizeof msg), path[0] = 0;
		else if (!save())
			path[0] = 0;
	}
}

static void top_asking(void)
{
	int x = a.c.w - PAD;
	if (button_right(&a, &x, GAP, L("Kaydet"), B_MAIN)) {
		asking = 0;
		if (save())
			exit(0);
	}
	if (button_right(&a, &x, GAP, L("Kaydetme"), B_DANGER))
		exit(0);
	if (button_right(&a, &x, GAP, L("Vazgeç"), B_PLAIN))
		asking = 0;
	text_fit(&a.c, F_UI, PAD, GAP + (CTL - text_h(F_UI)) / 2, x - PAD, L("Kaydedilmemiş değişiklik var."), a.t.text);
}

// What the menu of the text offers. Lines that cannot be used now are off.
static int menu_of_text(struct choice *m)
{
	int some = mark >= 0 && mark != at, k = 0;
	m[k++] = (struct choice){N("Kes"), "Ctrl+X", C_CUT, some ? B_PLAIN : B_OFF};
	m[k++] = (struct choice){N("Kopyala"), "Ctrl+C", C_COPY, some ? B_PLAIN : B_OFF};
	m[k++] = (struct choice){N("Yapıştır"), "Ctrl+V", C_PASTE, B_PLAIN};
	m[k++] = (struct choice){0};
	m[k++] = (struct choice){N("Tümünü seç"), "Ctrl+A", C_ALL, B_PLAIN};
	if (there)
		m[k++] = (struct choice){0}, m[k++] = (struct choice){N("Zekâya sor"), NULL, C_ASK, B_PLAIN};
	return k;
}

static void draw(int follow)
{
	fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
	menu_begin(&a, &menu);
	if (a.menu && a.my > TOP && a.my < a.c.h - (panel ? PANEL : 0) && !naming && !asking)
		menu_open(&a, &menu, a.mx, a.my);
	draw_text(TOP + 1, a.c.h - TOP - 1 - (panel ? PANEL : 0), follow);
	if (panel)
		draw_help();
	fill(&a.c, 0, 0, a.c.w, TOP, a.t.panel), fill(&a.c, 0, TOP, a.c.w, 1, a.t.line);
	if (naming)
		top_naming();
	else if (asking)
		top_asking();
	else
		top_normal();
	struct choice m[12];
	int k = menu_of_text(m);
	act_menu(menu_end(&a, &menu, m, menu.open ? k : 0));
}

// The keys and the menu do the same things, so each thing is one function.
static void copy_marked(int cut_it)
{
	int lo = MIN(mark, at), hi = MAX(mark, at);
	if (mark < 0 || lo == hi)
		return;
	SYS(SYS_CLIP_SET, buf + lo, hi - lo);
	if (cut_it)
		cut_marked();
}

static void paste(void)
{
	i64 n = SYS(SYS_CLIP_GET, NULL, 0);
	char *p = malloc(1 << 20);
	if (p && (n = SYS(SYS_CLIP_GET, p, 1 << 20)) > 0)
		insert(p, (int)n);
	free(p);
}

static void select_all(void) { mark = 0, at = len; }

// Opens the panel with an empty question, as the button "Zekâ" does.
static void open_panel(void) { panel = 1, order = (struct field){{0}, 0}, a.again = 1; }

static void act_menu(int what)
{
	if (!what)
		return;
	msg[0] = 0;
	switch (what) {
	case C_CUT: copy_marked(1); break;
	case C_COPY: copy_marked(0); break;
	case C_PASTE: paste(); break;
	case C_ALL: select_all(); break;
	case C_ASK: open_panel(); break;
	}
	a.again = 1;
}

static int key(const struct sz_event *e)
{
	if (e->key == 15 && hint[0] && can_hint() && !e->mods) {
		char h[260];
		strlcpy(h, hint, sizeof h);
		insert(h, (int)strlen(h));
		return 1;
	}
	int shift = e->mods & MOD_SHIFT, moved = 0, was = at;
	char b[4];
	msg[0] = 0;
	if (e->mods & MOD_CTRL) {
		if (e->key == 31)
			save();
		else if (e->key == 30)
			select_all();
		else if (e->key == 46 || e->key == 45)
			copy_marked(e->key == 45);
		else if (e->key == 47)
			paste();
		return e->key != 31;
	}
	int updown = e->key == 103 || e->key == 108;
	if (!updown)
		goal = -1;
	switch (e->key) {
	case 105: at = utf8_back(buf, at), moved = 1; break;
	case 106: at = utf8_forward(buf, at), moved = 1; break;
	case 103: move_line(-1, a.c.w - 2 * PAD), moved = 1; break;
	case 108: move_line(1, a.c.w - 2 * PAD), moved = 1; break;
	case 102: while (at && buf[at - 1] != '\n') at--; moved = 1; break;
	case 107: while (at < len && buf[at] != '\n') at++; moved = 1; break;
	case 14: if (!cut_marked()) cut(utf8_back(buf, at), at); return 1;
	case 111: if (!cut_marked()) cut(at, utf8_forward(buf, at)); return 1;
	}
	if (moved) {
		if (shift && mark < 0)
			mark = was;
		else if (!shift)
			mark = -1;
	} else if (e->ch) {
		insert(b, utf8_put(b, e->ch));
	}
	return 1;
}

int main(int c, char **v)
{
	u64 n = 0;
	if (!app_open(&a, N("Adsız"), 640, 460))
		return 1;
	a.title = NULL, there = zeka_there();
	if (c > 1) {
		strlcpy(path, v[1], sizeof path);
		buf = read_file(path, &n);
		if (!buf)
			fmt(msg, sizeof msg, L("%s açılamadı"), path), path[0] = 0;
	}
	len = cap = buf ? (int)n : 0;
	if (!buf)
		reserve(1), buf[0] = 0;
	for (int i = 0; i < len; i++)
		if (!buf[i]) {
			strlcpy(msg, L("Bu bir metin dosyası değil"), sizeof msg);
			len = 0, buf[0] = 0, path[0] = 0;
		}
	for (int follow = 1;; follow = 0) {
		title();
		draw(follow);
		app_show(&a);
		if (!app_next(&a, z.busy ? 60 : waiting ? 10 : -1)) {
			if (a.ev.type != EV_CLOSE || !changed)
				return 0;
			asking = 1;
		}
		if (z.busy)
			help_hear();
		if (naming)
			field_key(&name, &a.ev);
		else if (menu.open && a.ev.type == EV_KEY)  // The menu takes the keys while it is open.
			;
		else if (panel && a.ev.type == EV_KEY && a.ev.key == 1)
			panel = 0;
		else if (panel && !z.busy && !nanswer && a.ev.type == EV_KEY && a.ev.ch != '\n')
			field_key(&order, &a.ev);
		else if (panel && a.ev.type == EV_KEY)
			;
		else if (a.ev.type == EV_KEY && !asking) {
			int was = len, place = at;
			follow = key(&a.ev) + 1;
			if (len > was)
				hint_ask();
			else if (len != was || place != at)
				hint[0] = 0;
		}
		hint_read();
		if (a.ev.type == EV_WHEEL)
			scroll = MAX(0, scroll - (int)a.ev.key * 40);
		if (follow) {
			title();
			draw(1);
			app_show(&a);
		}
	}
}
