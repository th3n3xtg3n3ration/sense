// The desktop: it places the windows, draws them, and decides which of them
// gets the keyboard and the pointer. When it stops, the kernel starts it again
// and the windows of the other programs are still there.
#include "ask.h"
#include "gfx.h"

#define BAR 30
#define TITLE 34
#define DOCK 72
#define ICON 48
#define NF 32

struct frame {
	int id, pid, x, y, w, h, min, max, rx, ry, rw, rh, seen;
	u32 *px;
	char title[NAME_MAX], app[32];
};

static struct frame frames[NF], *order[NF];  // The last one in order is on top.
static int nframes, W, H, mx, my, dark, dirty = 1, mods, us_keys;
static struct canvas back;
static u32 *screen, *wall;
static struct frame *drag, *grab;
static int dragx, dragy, sizing;
static int asking, picked, nitems, confirm;
static struct field query;
static struct item items[7];
static char toast[160];
static u64 toast_until;

static void say(const char *s)
{
	strlcpy(toast, s, sizeof toast);
	toast_until = now_us() + 3500000;
	dirty = 1;
}

static struct frame *top(void)
{
	for (int i = nframes; i--;)
		if (!order[i]->min)
			return order[i];
	return NULL;
}

static void post(struct frame *f, u32 type, int x, int y, u32 key, u32 ch)
{
	struct sz_event e = {type, x, y, key, ch, (u32)mods};
	if (f)
		SYS(SYS_DESK_SEND, f->id, &e);
}

static void raise(struct frame *f)
{
	struct frame *old = top();
	f->min = 0;
	int i = 0;
	while (order[i] != f)
		i++;
	for (; i + 1 < nframes; i++)
		order[i] = order[i + 1];
	order[i] = f;
	if (old != f)
		post(old, EV_BLUR, 0, 0, 0, 0);
	post(f, EV_FOCUS, 0, 0, 0, 0);
	dirty = 1;
}

static void paint_wall(void)
{
	static const u32 a[2] = {0xD9E7EC, 0x101B27}, b[2] = {0xA9CBCD, 0x1B3A45};
	struct canvas c = canvas_of(wall, W, H);
	for (int y = 0; y < H; y++) {
		u32 v = 0xFF000000;
		for (int s = 0; s < 24; s += 8) {
			int p = a[dark] >> s & 255, q = b[dark] >> s & 255;
			v |= (u32)(p + (q - p) * y / H) << s;
		}
		fill(&c, 0, y, W, 1, v);
	}
	// The mark, very large and faint, as ripples around its two sparks.
	for (int i = 1; i < 6; i++) {
		float r = 60.0f * (float)i;
		u32 alpha = (u32)(26 - i * 4) << 24;
		arc(&c, (float)W * .5f, (float)H * .5f - 150, r + 90, 22, -0.8870f, -0.4617f, -0.4617f, alpha | (dark ? 0x35C4B5 : 0xFFFFFF));
		arc(&c, (float)W * .5f, (float)H * .5f + 150, r + 90, 22, 0.8870f, 0.4617f, -0.4617f, alpha | (dark ? 0xF2A541 : 0xFFFFFF));
	}
}

static void set_theme(int d)
{
	char c = (char)('0' + d);
	if (d != dark)
		write_file("/ayar/tema", &c, 1);
	dark = d;
	paint_wall();
	for (int i = 0; i < nframes; i++)
		post(order[i], EV_THEME, 0, 0, (u32)dark, 0);
	dirty = 1;
}

static void name_of(int pid, char *out)
{
	static struct sz_proc p[64];
	i64 n = SYS(SYS_PROCS, p, 64);
	*out = 0;
	for (int i = 0; i < n; i++)
		if (p[i].pid == pid)
			strlcpy(out, p[i].name, 32);
}

static void refresh(void)
{
	static struct sz_win w[NF];
	i64 n = SYS(SYS_DESK_LIST, w, NF);
	for (int i = 0; i < nframes; i++)
		order[i]->seen = 0;
	for (int i = 0; i < n; i++) {
		struct frame *f = NULL;
		for (int k = 0; k < nframes; k++)
			if (order[k]->id == w[i].id)
				f = order[k];
		int new = !f;
		if (new) {
			static int step;
			for (int k = 0; k < NF && !f; k++)
				if (!frames[k].id)
					f = &frames[k];
			memset(f, 0, sizeof *f);
			f->id = w[i].id, f->pid = w[i].pid;
			f->x = MAX(8, (W - (int)w[i].w) / 2 - 90 + step % 6 * 36);
			f->y = MAX(BAR + 8, (H - DOCK - (int)w[i].h) / 2 - 60 + step % 6 * 28);
			step++;
			name_of(f->pid, f->app);
			order[nframes++] = f;
		}
		if (new || w[i].damaged || f->w != (int)w[i].w || f->h != (int)w[i].h || strcmp(f->title, w[i].title))
			dirty = 1;
		f->w = (int)w[i].w, f->h = (int)w[i].h, f->px = (u32 *)w[i].pixels, f->seen = 1;
		strlcpy(f->title, w[i].title, NAME_MAX);
		if (new) {
			post(f, EV_THEME, 0, 0, (u32)dark, 0);
			raise(f);
		}
	}
	int k = 0, lost = 0;
	for (int i = 0; i < nframes; i++) {
		struct frame *f = order[i];
		if (f->seen) {
			order[k++] = f;
			continue;
		}
		if (drag == f)
			drag = NULL;
		if (grab == f)
			grab = NULL;
		f->id = 0, lost = 1;
	}
	nframes = k;
	if (lost) {
		dirty = 1;
		if (top())
			post(top(), EV_FOCUS, 0, 0, 0, 0);
	}
}

static void launch(const char *app, const char *arg, int again)
{
	char path[PATH_MAX];
	for (int i = nframes; !arg && !again && i--;)
		if (!strcmp(order[i]->app, app)) {
			raise(order[i]);
			return;
		}
	fmt(path, sizeof path, "/program/%s", app);
	const char *argv[] = {app, arg, NULL};
	int e = spawn(path, argv, (int[]){0, 1, 2}, SPAWN_DETACH);
	if (e < 0) {
		char m[120];
		fmt(m, sizeof m, "%s açılamadı: %s", app, error_text(e));
		say(m);
	}
}

static void maximize(struct frame *f)
{
	if (f->max) {
		f->x = f->rx, f->y = f->ry;
		post(f, EV_RESIZE, f->rw, f->rh, 0, 0);
	} else {
		f->rx = f->x, f->ry = f->y, f->rw = f->w, f->rh = f->h;
		f->x = 0, f->y = BAR;
		post(f, EV_RESIZE, W, H - BAR - TITLE - DOCK, 0, 0);
	}
	f->max = !f->max;
	dirty = 1;
}

// Drawing.

static void shadow(int x, int y, int w, int h, int strong)
{
	int m = 22;
	float hw = (float)w / 2, hh = (float)h / 2;
	for (int j = MAX(BAR, y - m); j < MIN(H, y + h + m + 8); j++)
		for (int i = MAX(0, x - m); i < MIN(W, x + w + m); i++) {
			if (i == x + 12 && j > y + 12 && j < y + h - 12)
				i = x + w - 12;
			float qx = (float)i - (float)x - hw, qy = (float)j - (float)y - 6 - hh;
			qx = (qx < 0 ? -qx : qx) - hw + 10, qy = (qy < 0 ? -qy : qy) - hh + 10;
			qx = MAX(qx, 0), qy = MAX(qy, 0);
			float d = __builtin_sqrtf(qx * qx + qy * qy) - 10;
			if (d >= (float)m || i >= W)
				continue;
			float k = 1 - MAX(d, 0) / (float)m;
			u32 a = (u32)(k * k * (strong ? 95 : 45)), *p = &back.px[j * W + i], ia = 256 - a;
			*p = 0xFF000000 | ((*p & 0xFF00FF) * ia >> 8 & 0xFF00FF) | ((*p & 0xFF00) * ia >> 8 & 0xFF00);
		}
}

static int title_button(const struct frame *f, int k) { return f->x + f->w - 32 - k * 30; }

static void draw_frame(struct frame *f, int focused)
{
	const struct theme *t = &THEMES[dark];
	int x = f->x, y = f->y, w = f->w, h = f->h + TITLE;
	struct canvas *c = &back;
	if (!f->max)
		shadow(x, y, w, h, focused);
	rrect(c, x, y, w, TITLE + 12, f->max ? 0 : 10, focused ? t->panel : t->bg);
	for (int j = 0; j < f->h; j++) {
		int sy = y + TITLE + j, cut = 0;
		if (sy < 0 || sy >= H)
			continue;
		if (!f->max && f->h - j <= 10) {
			float d = 10 - (float)(f->h - j) + .5f;
			cut = (int)(10.5f - __builtin_sqrtf(100 - d * d));
		}
		int from = MAX(cut, -x), to = MIN(w - cut, W - x);
		if (to > from)
			memcpy(back.px + sy * W + x + from, f->px + j * w + from, (u64)(to - from) * 4);
	}
	fill(c, x, y + TITLE - 1, w, 1, t->line);
	if (!f->max)
		rframe(c, x - 1, y - 1, w + 2, h + 2, 11, 1, dark ? 0xFF38485A : 0x40506070);
	text_fit(c, F_BOLD, x + 14, y + (TITLE - text_h(F_BOLD)) / 2, w - 130, f->title, focused ? t->text : t->muted);
	for (int k = 0; k < 3; k++) {
		int bx = title_button(f, k), by = y + 5, on = mx >= bx && mx < bx + 26 && my >= by && my < by + 24;
		u32 col = on && !k ? 0xFFFFFFFF : focused ? t->text : t->muted;
		float cx = (float)bx + 13, cy = (float)by + 12;
		if (on)
			rrect(c, bx, by, 26, 24, 6, k ? t->hover : t->danger);
		if (k == 0)
			line(c, cx - 4, cy - 4, cx + 4, cy + 4, 1.5f, col), line(c, cx - 4, cy + 4, cx + 4, cy - 4, 1.5f, col);
		else if (k == 1)
			rframe(c, bx + 8, by + 7, 10, 10, 2, 1.4f, col);
		else
			line(c, cx - 4, cy + 3, cx + 4, cy + 3, 1.5f, col);
	}
}

static int dock_x(int i) { return (W - LEN(APPS) * (ICON + 14) + 14) / 2 + i * (ICON + 14); }
static int in_box(int x, int y, int w, int h) { return mx >= x && my >= y && mx < x + w && my < y + h; }

static void draw_dock(void)
{
	const struct theme *t = &THEMES[dark];
	int x = dock_x(0) - 12, y = H - DOCK + 2, w = LEN(APPS) * (ICON + 14) + 10;
	rrect(&back, x, y, w, 64, 18, (t->panel & 0xFFFFFF) | 0xD0000000);
	rframe(&back, x, y, w, 64, 18, 1, (t->line & 0xFFFFFF) | 0xC0000000);
	for (int i = 0; i < LEN(APPS); i++) {
		int ix = dock_x(i), on = in_box(ix - 7, y, ICON + 14, 64), run = 0;
		for (int k = 0; k < nframes; k++)
			run |= !strcmp(order[k]->app, APPS[i].name);
		app_icon(&back, (enum icon)APPS[i].icon, ix, y + 5 - (on ? 2 : 0), ICON);
		if (run)
			circle(&back, (float)ix + ICON / 2, (float)y + 59, 2, t->accent);
		if (on) {
			int tw = text_w(F_UI, APPS[i].title) + 20, tx = ix + ICON / 2 - tw / 2;
			rrect(&back, tx, y - 34, tw, 26, 7, t->panel);
			rframe(&back, tx, y - 34, tw, 26, 7, 1, t->line);
			text(&back, F_UI, tx + 10, y - 34 + (26 - text_h(F_UI)) / 2, APPS[i].title, t->text);
		}
	}
}

static void draw_bar(void)
{
	const struct theme *t = &THEMES[dark];
	struct date d = today();
	char b[64];
	int ty = (BAR - text_h(F_UI)) / 2;
	fill(&back, 0, 0, W, BAR, (t->panel & 0xFFFFFF) | 0xE8000000);
	fill(&back, 0, BAR - 1, W, 1, t->line);
	logo(&back, 21, BAR / 2 - .5f, 24, 255);
	text(&back, F_BOLD, 38, ty, "Sezgi", t->text);
	int x = W / 2 - 170, on = in_box(x, 3, 340, 24);
	rrect(&back, x, 3, 340, 23, 7, on ? t->hover : t->field);
	rframe(&back, x, 3, 340, 23, 7, 1, t->line);
	icon(&back, I_SEARCH, (float)x + 6, 6, 17, t->muted);
	text(&back, F_UI, x + 28, ty, "Ne yapmak istiyorsun?", t->muted);
	text(&back, F_SMALL, x + 334 - text_w(F_SMALL, "Ctrl+Boşluk"), ty + 1, "Ctrl+Boşluk", t->muted);
	fmt(b, sizeof b, "%d %s %s  %02d:%02d", d.day, MONTHS[d.month - 1], DAYS[d.weekday], d.hour, d.minute);
	text(&back, F_UI, W - 14 - text_w(F_UI, b), ty, b, t->text);
	int rx = W - 34 - text_w(F_UI, b) - 100;
	for (int k = 0; k < 3; k++)
		if (in_box(rx + k * 32, 2, 28, 26))
			rrect(&back, rx + k * 32, 2, 28, 25, 6, t->hover);
	text(&back, F_SMALL, rx + 14 - text_w(F_SMALL, us_keys ? "EN" : "TR") / 2, ty + 1, us_keys ? "EN" : "TR", t->text);
	icon(&back, dark ? I_SUN : I_MOON, (float)rx + 37, 5, 18, t->text);
	icon(&back, I_POWER, (float)rx + 69, 5, 18, t->text);
}

static int right_button(int k)
{
	char b[64];
	struct date d = today();
	fmt(b, sizeof b, "%d %s %s  %02d:%02d", d.day, MONTHS[d.month - 1], DAYS[d.weekday], d.hour, d.minute);
	return in_box(W - 34 - text_w(F_UI, b) - 100 + k * 32, 0, 32, BAR);
}

#define ASK_W 640
#define ASK_Y 110
#define ROW 42

static void draw_ask(void)
{
	const struct theme *t = &THEMES[dark];
	int x = (W - ASK_W) / 2, rows = MAX(nitems, 1), h = 66 + rows * ROW + 10;
	shadow(x, ASK_Y, ASK_W, h, 1);
	rrect(&back, x, ASK_Y, ASK_W, h, 14, t->panel);
	rframe(&back, x, ASK_Y, ASK_W, h, 14, 1, t->line);
	logo(&back, (float)x + 32, ASK_Y + 33, 34, 255);
	struct canvas in = clip(back, x + 58, ASK_Y, ASK_W - 74, h);
	int ty = ASK_Y + 33 - text_h(F_TITLE) / 2;
	int caret = text_wn(F_TITLE, query.s, query.at), shift = MAX(0, caret - (ASK_W - 90));
	text(&in, F_TITLE, x + 60 - shift, ty, query.s[0] ? query.s : "Ne yapmak istiyorsun?", query.s[0] ? t->text : t->muted);
	fill(&in, x + 60 + caret - shift, ty, 2, text_h(F_TITLE), t->accent);
	fill(&back, x + 14, ASK_Y + 62, ASK_W - 28, 1, t->line);
	int y = ASK_Y + 68;
	if (!nitems)
		text(&back, F_UI, x + 24, y + 12, query.s[0] ? "Bunu anlamadım. Başka sözlerle dener misin?" :
		     "Örnek: hesap makinesini aç, not al: ekmek al, 12 * (3 + 4), diskte yer var mı", t->muted);
	for (int i = 0; i < nitems; i++, y += ROW) {
		static const int ic[] = {I_SEARCH, I_CALC, 0, I_FILE, I_NOTE, I_SUN, I_TASKS, I_POWER};
		int sel = i == picked;
		const char *l = items[i].label;
		if (sel)
			rrect(&back, x + 8, y, ASK_W - 16, ROW - 2, 8, t->hover);
		if (items[i].kind == ASK_APP)
			app_icon(&back, (enum icon)APPS[items[i].value].icon, x + 18, y + 6, 28);
		else
			icon(&back, (enum icon)ic[items[i].kind], (float)x + 20, (float)y + 8, 24, t->accent);
		if (sel && confirm)
			l = items[i].value == POWER_OFF ? "Emin misin? Kapatmak için bir daha Enter'a bas"
							: "Emin misin? Yeniden başlatmak için bir daha Enter'a bas";
		text_fit(&back, F_UI, x + 58, y + (ROW - 2 - text_h(F_UI)) / 2, ASK_W - 130, l, sel && confirm ? t->danger : t->text);
		if (sel && items[i].kind != ASK_INFO)
			text(&back, F_SMALL, x + ASK_W - 24 - text_w(F_SMALL, "Enter"), y + 12, "Enter", t->muted);
	}
}

static void draw_cursor(void)
{
	static const char *const p[] = {"#", "##", "#.#", "#..#", "#...#", "#....#", "#.....#", "#......#", "#.......#",
		"#........#", "#.........#", "#......#####", "#...#..#", "#..##..#", "#.#  #..#", "##   #..#", "#     #..#", "      #..#", "       ##"};
	for (int j = 0; j < LEN(p); j++)
		for (int i = 0; p[j][i]; i++)
			if (p[j][i] != ' ' && mx + i < W && my + j < H)
				back.px[(my + j) * W + mx + i] = p[j][i] == '#' ? 0xFF10181F : 0xFFFFFFFF;
}

static void draw(void)
{
	memcpy(back.px, wall, (u64)W * (u64)H * 4);
	struct frame *t = top();
	for (int i = 0; i < nframes; i++)
		if (!order[i]->min)
			draw_frame(order[i], order[i] == t && !asking);
	draw_dock();
	draw_bar();
	if (asking)
		draw_ask();
	if (toast[0]) {
		const struct theme *th = &THEMES[dark];
		int w = text_w(F_UI, toast) + 32, x = W - w - 16;
		shadow(x, BAR + 14, w, 38, 0);
		rrect(&back, x, BAR + 14, w, 38, 10, th->panel);
		rframe(&back, x, BAR + 14, w, 38, 10, 1, th->accent);
		text(&back, F_UI, x + 16, BAR + 14 + (38 - text_h(F_UI)) / 2, toast, th->text);
	}
	draw_cursor();
	memcpy(screen, back.px, (u64)W * (u64)H * 4);
}

// What the person does.

static void open_ask(const char *s)
{
	asking = 1, confirm = 0, picked = 0;
	strlcpy(query.s, s, sizeof query.s);
	query.at = (int)strlen(s);
	nitems = ask(query.s, items, LEN(items));
	dirty = 1;
}

static void choose(int i)
{
	struct item *it = &items[i];
	char m[200];
	int e;
	if (i >= nitems)
		return;
	switch (it->kind) {
	case ASK_INFO:
		return;
	case ASK_POWER:
		if (!confirm) {
			confirm = 1;
			return;
		}
		SYS(SYS_POWER, it->value);
		break;
	case ASK_CALC:
		SYS(SYS_CLIP_SET, it->arg, strlen(it->arg));
		say("Sonuç panoya kopyalandı");
		break;
	case ASK_APP: launch(it->arg, NULL, 0); break;
	case ASK_OPEN: launch("not", it->arg, 1); break;
	case ASK_NOTE:
		e = add_note(it->arg);
		fmt(m, sizeof m, e < 0 ? "Not alınamadı: %s" : "Not alındı: %s", e < 0 ? error_text(e) : it->arg);
		say(m);
		break;
	case ASK_THEME: set_theme(it->value); break;
	case ASK_CLOSE: post(top(), EV_CLOSE, 0, 0, 0, 0); break;
	}
	asking = 0;
}

static u32 char_of(int key)
{
	static const char *const tr[4] = {
		"1234567890*-\b\tqwertyuıopğü\n\1asdfghjklşi\"\1,zxcvbnmöç.",
		"!'^+%&/()=?_\b\tQWERTYUIOPĞÜ\n\1ASDFGHJKLŞİé\1;ZXCVBNMÖÇ:",
		">£#$½\1{[]}\\|\b\t@\1€\1₺\1\1\1\1\1\1~\n\1\1\1\1\1\1\1\1\1\1\1\1<\1`\1\1\1\1\1\1\1\1\1\1", ""};
	static const char *const us[2] = {
		"1234567890-=\b\tqwertyuiop[]\n\1asdfghjkl;'`\1\\zxcvbnm,./",
		"!@#$%^&*()_+\b\tQWERTYUIOP{}\n\1ASDFGHJKL:\"~\1|ZXCVBNM<>?"};
	if (key == 57)
		return ' ';
	if (key == 86)
		return us_keys ? (mods & MOD_SHIFT ? '>' : '<') : mods & MOD_ALTGR ? '|' : mods & MOD_SHIFT ? '>' : '<';
	if (key == 96)
		return '\n';
	if (key < 2 || key > 53)
		return 0;
	int up = !!(mods & MOD_SHIFT), letter = (key >= 16 && key <= 27) || (key >= 30 && key <= 40) || (key >= 44 && key <= 52);
	if ((mods & MOD_CAPS) && letter)
		up = !up;
	const char *s = us_keys ? us[up] : mods & MOD_ALTGR ? tr[2] : tr[up];
	int c = 0;
	for (int i = 2; i <= key && (c = utf8_next(&s)); i++)
		;
	return c <= 8 ? 0 : (u32)c;
}

static void on_key(int key, int down)
{
	static const struct { int key, mod; } M[] = {{42, MOD_SHIFT}, {54, MOD_SHIFT}, {29, MOD_CTRL}, {97, MOD_CTRL},
						     {56, MOD_ALT}, {100, MOD_ALTGR}, {125, MOD_SUPER}, {126, MOD_SUPER}};
	for (int i = 0; i < LEN(M); i++)
		if (M[i].key == key) {
			mods = down ? mods | M[i].mod : mods & ~M[i].mod;
			return;
		}
	if (!down)
		return;
	if (key == 58) {
		mods ^= MOD_CAPS;
		return;
	}
	if (key == 57 && (mods & MOD_CTRL)) {
		if (asking)
			asking = 0, dirty = 1;
		else
			open_ask("");
		return;
	}
	if (key == 15 && (mods & (MOD_ALT | MOD_SUPER)) && nframes > 1) {
		raise(order[0]);
		return;
	}
	if (key == 62 && (mods & MOD_ALT)) {
		post(top(), EV_CLOSE, 0, 0, 0, 0);
		return;
	}
	if (!asking) {
		post(top(), EV_KEY, 0, 0, (u32)key, char_of(key));
		return;
	}
	dirty = 1;
	struct sz_event e = {EV_KEY, 0, 0, (u32)key, char_of(key), (u32)mods};
	if (key == 1) {
		asking = 0;
	} else if (key == 103 || key == 108) {
		picked = MAX(0, MIN(nitems - 1, picked + (key == 108 ? 1 : -1))), confirm = 0;
	} else if (e.ch == '\n') {
		choose(picked);
	} else if (field_key(&query, &e)) {
		nitems = ask(query.s, items, LEN(items));
		picked = 0, confirm = 0;
	}
}

static struct frame *at_pointer(int *part)
{
	for (int i = nframes; i--;) {
		struct frame *f = order[i];
		if (f->min || !in_box(f->x - 5, f->y, f->w + 10, f->h + TITLE + 5))
			continue;
		int right = mx >= f->x + f->w - 12, low = my >= f->y + TITLE + f->h - 12;
		*part = my < f->y + TITLE ? 1 : !f->max && right && low ? 2 : !in_box(f->x, f->y, f->w, f->h + TITLE) ? 3 : 0;
		return f;
	}
	return NULL;
}

static void on_press(int button)
{
	static u64 last;
	static struct frame *last_f;
	int part;
	dirty = 1;
	if (asking) {
		int x = (W - ASK_W) / 2, row = (my - ASK_Y - 68) / ROW;
		if (!in_box(x, ASK_Y, ASK_W, 76 + MAX(nitems, 1) * ROW))
			asking = 0;
		else if (my >= ASK_Y + 68 && row < nitems)
			confirm = confirm && picked == row, picked = row, choose(row);
		return;
	}
	if (my < BAR) {
		if (mx < 90 || in_box(W / 2 - 170, 0, 340, BAR))
			open_ask("");
		else if (right_button(0))
			us_keys = !us_keys;
		else if (right_button(1))
			set_theme(!dark);
		else if (right_button(2))
			open_ask("bilgisayarı kapat");
		return;
	}
	struct frame *f = at_pointer(&part);
	if (my >= H - DOCK && !f)
		for (int i = 0; i < LEN(APPS); i++)
			if (in_box(dock_x(i) - 7, H - DOCK, ICON + 14, DOCK)) {
				struct frame *t = top();
				if (t && !strcmp(t->app, APPS[i].name) && button == 272) {
					t->min = 1;
					post(t, EV_BLUR, 0, 0, 0, 0);
					if (top())
						post(top(), EV_FOCUS, 0, 0, 0, 0);
				} else {
					launch(APPS[i].name, NULL, button != 272);
				}
				return;
			}
	if (!f)
		return;
	if (f != top())
		raise(f);
	if (part == 1) {
		for (int k = 0; k < 3; k++)
			if (in_box(title_button(f, k), f->y + 5, 26, 24)) {
				if (k == 0)
					post(f, EV_CLOSE, 0, 0, 0, 0);
				else if (k == 1)
					maximize(f);
				else
					f->min = 1, post(f, EV_BLUR, 0, 0, 0, 0);
				return;
			}
		u64 t = now_us();
		if (last_f == f && t - last < 400000) {
			maximize(f);
			last = 0;
			return;
		}
		last = t, last_f = f;
	}
	if (part == 1 || part == 2) {
		if (f->max)
			return;
		drag = f, sizing = part == 2;
		dragx = sizing ? f->w - mx : f->x - mx, dragy = sizing ? f->h - my : f->y - my;
		return;
	}
	if (part == 0) {
		grab = f;
		post(f, EV_DOWN, mx - f->x, my - f->y - TITLE, (u32)button - 272, 0);
	}
}

static void on_move(void)
{
	int part;
	dirty = 1;
	if (drag && sizing) {
		post(drag, EV_RESIZE, MAX(260, MIN(W, mx + dragx)), MAX(160, MIN(H, my + dragy)), 0, 0);
	} else if (drag) {
		drag->x = mx + dragx;
		drag->y = MAX(BAR, MIN(H - TITLE, my + dragy));
	} else {
		if (asking && in_box((W - ASK_W) / 2, ASK_Y + 68, ASK_W, nitems * ROW) && (my - ASK_Y - 68) / ROW != picked)
			picked = (my - ASK_Y - 68) / ROW, confirm = 0;
		struct frame *f = grab ? grab : asking ? NULL : at_pointer(&part);
		if (f && (grab || !part))
			post(f, EV_MOVE, mx - f->x, my - f->y - TITLE, 0, 0);
	}
}

int main(void)
{
	struct sz_info s;
	SYS(SYS_INFO, &s);
	W = (int)s.screen_w, H = (int)s.screen_h;
	i64 fb = SYS(SYS_DESK_OPEN);
	if (fb < 0) {
		eprint("masa: ekran alınamadı: %s\n", error_text(fb));
		return 1;
	}
	screen = (u32 *)fb;
	back = canvas_of(malloc((u64)W * (u64)H * 4), W, H);
	wall = malloc((u64)W * (u64)H * 4);
	mx = W / 2, my = H / 2;
	char *th = read_file("/ayar/tema", NULL);
	dark = th ? *th == '1' : 1;
	paint_wall();
	int minute = -1;
	for (u64 last = 0;;) {
		struct sz_input in[64];
		u64 t = now_us();
		int wait = 500;
		if (dirty)
			wait = t - last >= 15000 ? 0 : (int)((15000 - (t - last)) / 1000 + 1);
		i64 n = SYS(SYS_DESK_INPUT, in, 64, wait);
		int moved = 0;
		for (int i = 0; i < n; i++) {
			struct sz_input *e = &in[i];
			if (e->type == 3 && e->code < 2) {
				int v = e->value * (e->code ? H : W) / 32768;
				if (e->code)
					my = v;
				else
					mx = v;
				moved = 1;
				continue;
			}
			if (moved)
				on_move(), moved = 0;
			if (e->type == 2 && e->code == 8 && !asking) {
				int part;
				struct frame *f = at_pointer(&part);
				if (f && !part)
					post(f, EV_WHEEL, mx - f->x, my - f->y - TITLE, (u32)e->value, 0);
			} else if (e->type == 1 && e->code >= 272 && e->code < 275) {
				if (e->value) {
					on_press(e->code);
				} else {
					if (grab)
						post(grab, EV_UP, mx - grab->x, my - grab->y - TITLE, (u32)e->code - 272, 0);
					drag = grab = NULL;
				}
			} else if (e->type == 1 && e->code < 256) {
				on_key(e->code, e->value);
			}
		}
		if (moved)
			on_move();
		refresh();
		t = now_us();
		if (today().minute != minute)
			minute = today().minute, dirty = 1;
		if (toast[0] && t > toast_until)
			toast[0] = 0, dirty = 1;
		if (dirty && t - last >= 15000) {
			dirty = 0;
			draw();
			last = now_us();
		}
	}
}
