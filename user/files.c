// The file manager. Every file keeps its older versions, so it can also go
// back in time.
#include "gfx.h"

#define MAXF 256
static struct app a;
static struct sz_stat list[MAXF];
static struct sz_version vers[32];
static char dir[PATH_MAX] = "/documents", msg[160];
static int n, sel = -1, scroll, mode, nvers, naming;
static struct field name;
static struct menu menu;
static char undo[PATH_MAX];  // The file that was deleted last, and the version to bring back.
static u64 undo_seq;
enum { M_LIST, M_HISTORY, M_DELETE };

static void full(char *out, const char *f) { fmt(out, PATH_MAX, "%s/%s", strcmp(dir, "/") ? dir : "", f); }

static void load(void)
{
	n = 0;
	while (n < MAXF && SYS(SYS_LIST, dir, n, &list[n]) >= 0)
		n++;
	for (int i = 1; i < n; i++)
		for (int j = i; j && (list[j - 1].kind < list[j].kind || (list[j - 1].kind == list[j].kind &&
		     strcmp(list[j - 1].name, list[j].name) > 0)); j--) {
			struct sz_stat t = list[j];
			list[j] = list[j - 1], list[j - 1] = t;
		}
	if (sel >= n)
		sel = -1;
}

static void go(const char *to)
{
	strlcpy(dir, to, sizeof dir);
	sel = -1, scroll = 0, mode = M_LIST, naming = 0, msg[0] = 0, menu.open = 0, undo_seq = 0;
	load();
}

static void result(i64 e, const char *ok) { strlcpy(msg, e < 0 ? error_text(e) : ok, sizeof msg); load(); }

static void open_item(int i)
{
	char p[PATH_MAX];
	full(p, list[i].name);
	if (list[i].kind == KIND_DIR) {
		go(p);
	} else if (!strncmp(p, "/programs/", 10)) {
		result(spawn(p, (const char *[]){list[i].name, NULL}, (int[]){-1, -1, -1}, SPAWN_DETACH), "");
	} else {
		int k = (int)strlen(p);
		if (k > 6 && !strcmp(p + k - 6, ".sense")) {  // The chat shows what the program wants, and asks.
			char s[PATH_MAX + 40];
			fmt(s, sizeof s, L("%s dosyasını kur"), p);
			result(spawn("/programs/chat", (const char *[]){"chat", s, NULL}, (int[]){-1, 1, 2}, SPAWN_DETACH), "");
			return;
		}
		if (k > 4 && !strcmp(p + k - 4, ".wav")) {
			result(spawn("/programs/play", (const char *[]){"play", p, NULL}, (int[]){-1, 1, 2}, SPAWN_DETACH), L("Çalıyor"));
			return;
		}
		int pic = k > 4 && !strcmp(p + k - 4, ".bmp"), js = k > 3 && !strcmp(p + k - 3, ".js");
		const char *with = pic ? "paint" : js ? "app" : "editor";
		char program[32];
		fmt(program, sizeof program, "/programs/%s", with);
		result(spawn(program, (const char *[]){with, p, NULL}, (int[]){-1, 1, 2}, SPAWN_DETACH), "");
	}
}

static void up(void)
{
	char p[PATH_MAX];
	strlcpy(p, dir, sizeof p);
	int k = (int)strlen(p);
	while (k > 1 && p[k - 1] != '/')
		k--;
	p[k > 1 ? k - 1 : 1] = 0;
	go(p);
}

static void right_text(int font, int x, int y, const char *s, u32 color) { text(&a.c, font, x - text_w(font, s), y, s, color); }

static void draw_history(int y)
{
	char p[PATH_MAX], s[96], z[32];
	full(p, list[sel].name);
	for (int i = 0; i < nvers && y < a.c.h - FOOT - CTL; i++, y += CTL + GAP) {
		struct date d = date_of(vers[i].mtime);
		int ty = y + (CTL - text_h(F_UI)) / 2, x = a.c.w - PAD;
		size_text(z, sizeof z, vers[i].size);
		fmt(s, sizeof s, "%d %s %02d:%02d:%02d", d.day, L(MONTHS[d.month - 1]), d.hour, d.minute, d.second);
		text(&a.c, F_UI, PAD, ty, s, a.t.text);
		right_text(F_UI, a.c.w - 200, ty, vers[i].kind == KIND_DEL ? L("silindi") : z, a.t.muted);
		if (!i)
			right_text(F_UI, x, ty, L("şimdiki hali"), a.t.muted);
		else if (vers[i].kind == KIND_FILE && button_right(&a, &x, y, L("Geri getir"), B_PLAIN)) {
			result(SYS(SYS_RESTORE, p, vers[i].seq), L("Eski hali geri geldi"));
			mode = M_LIST;
			return;
		}
	}
}

// What can be done with the chosen file. A new feature gets a line here.
enum { D_OPEN = 1, D_SUM, D_NAME, D_COPY, D_HISTORY, D_DELETE };

static int fixed(void)  // Programs are part of the system.
{
	return sel < 0 || !strcmp(dir, "/programs") || (!strcmp(dir, "/") && !strcmp(list[sel].name, "programs"));
}

static int menu_of(struct choice *m)
{
	struct sz_info info = {0};
	int keep = fixed() ? B_OFF : B_PLAIN, file = list[sel].kind == KIND_FILE ? keep : B_OFF, k = 0;
	SYS(SYS_INFO, &info);
	m[k++] = (struct choice){N("Aç"), "Enter", D_OPEN, B_PLAIN};
	if (info.model_mb && file != B_OFF)
		m[k++] = (struct choice){0}, m[k++] = (struct choice){N("Bu dosyayı özetle"), NULL, D_SUM, B_PLAIN};
	m[k++] = (struct choice){0};
	m[k++] = (struct choice){N("Adını değiştir"), "F2", D_NAME, keep};
	m[k++] = (struct choice){N("Kopyasını oluştur"), NULL, D_COPY, file};
	m[k++] = (struct choice){N("Geçmiş"), NULL, D_HISTORY, file};
	m[k++] = (struct choice){0};
	m[k++] = (struct choice){N("Sil"), "Delete", D_DELETE, keep == B_OFF ? B_OFF : B_DANGER};
	return k;
}

// Makes "notes 2.txt" of notes.txt, or the next number that is free.
static void copy_item(void)
{
	char from[PATH_MAX], to[PATH_MAX], word[NAME_MAX + 1];
	struct sz_stat st;
	u64 size = 0;
	full(from, list[sel].name);
	strlcpy(word, list[sel].name, sizeof word);
	char *dot = word;
	for (char *p = word + 1; *p; p++)
		if (*p == '.')
			dot = p;
	int cut = dot > word ? (int)(dot - word) : (int)strlen(word);
	const char *end = list[sel].name + cut;
	word[cut] = 0;
	for (int i = 2; i < 100; i++) {
		char s[NAME_MAX + 40];
		fmt(s, sizeof s, "%s-%d%s", word, i, end);
		full(to, s);
		if (SYS(SYS_STAT, to, &st) < 0)
			break;
	}
	char *data = read_file(from, &size);
	result(data ? write_file(to, data, size) : E_IO, L("Kopyası oluşturuldu"));
	free(data);
}

static void delete_item(void)
{
	struct sz_version v;
	full(undo, list[sel].name);
	undo_seq = list[sel].kind == KIND_FILE && SYS(SYS_HISTORY, undo, &v, 1) > 0 ? v.seq : 0;
	i64 e = SYS(SYS_REMOVE, undo);
	char s[160];
	fmt(s, sizeof s, L("%s silindi"), list[sel].name);
	sel = -1, mode = M_LIST;
	if (e < 0)
		undo_seq = 0;
	result(e, s);
}

static void act(int what)
{
	char p[PATH_MAX], s[PATH_MAX + 40];
	if (sel < 0 || (what > D_SUM && fixed()))
		return;
	full(p, list[sel].name);
	undo_seq = 0, msg[0] = 0;
	switch (what) {
	case D_OPEN: open_item(sel); break;
	case D_SUM:
		fmt(s, sizeof s, L("%s dosyasını özetle"), p);
		result(spawn("/programs/chat", (const char *[]){"chat", s, NULL}, (int[]){-1, 1, 2}, SPAWN_DETACH), "");
		break;
	case D_NAME: naming = 2, strlcpy(name.s, list[sel].name, sizeof name.s), name.at = (int)strlen(name.s); break;
	case D_COPY: copy_item(); break;
	case D_HISTORY:
		if (list[sel].kind == KIND_FILE)
			nvers = (int)MAX(0, SYS(SYS_HISTORY, p, vers, 32)), mode = M_HISTORY;
		break;
	case D_DELETE:  // A file can come back, so nobody is asked. A folder cannot.
		if (list[sel].kind == KIND_FILE)
			delete_item();
		else
			mode = M_DELETE;
		break;
	}
	a.again = 1;
}

static void draw_list(int y)
{
	static u64 last;
	static int last_i;
	int h = a.c.h - y - FOOT, rows = h / LINE, right = a.c.w - PAD;
	scroll = MAX(0, MIN(scroll, n - rows));
	struct canvas full_c = a.c;
	a.c = clip(a.c, 0, y, a.c.w, h);
	if (!n)
		text(&a.c, F_UI, PAD, y + GAP, L("Bu klasör boş"), a.t.muted);
	for (int i = scroll; i < n && y < a.c.y1; i++, y += LINE) {
		char z[32], when[48];
		struct date d = date_of(list[i].mtime);
		int ty = y + (LINE - text_h(F_UI)) / 2, on = over(&a, GAP, y, a.c.w - 2 * GAP, LINE);
		if (i == sel || on)
			rrect(&a.c, GAP, y, a.c.w - 2 * GAP, LINE, 8, i == sel ? a.t.hover : a.t.panel);
		icon(&a.c, list[i].kind == KIND_DIR ? I_FOLDER : I_FILE, PAD - 3, (float)y + 4, 24, list[i].kind == KIND_DIR ? a.t.accent : a.t.muted);
		text_fit(&a.c, F_UI, PAD + 28, ty, a.c.w - 320, list[i].name, a.t.text);
		if (list[i].kind == KIND_FILE)
			size_text(z, sizeof z, list[i].size), right_text(F_UI, right - 150, ty, z, a.t.muted);
		if (list[i].mtime)
			fmt(when, sizeof when, "%d %s %02d:%02d", d.day, L(MONTHS[d.month - 1]), d.hour, d.minute),
				right_text(F_UI, right, ty, when, a.t.muted);
		if (on && a.menu)
			sel = i, msg[0] = 0, menu_open(&a, &menu, a.mx, a.my);
		if (hit(&a, GAP, y, a.c.w - 2 * GAP, LINE)) {
			u64 t = now_us();
			int twice = last_i == i && t - last < 450000;
			last = t, last_i = i, sel = i, msg[0] = 0, undo_seq = 0;
			if (twice) {
				open_item(i);
				break;
			}
		}
	}
	a.c = full_c;
}

// The bar at the bottom. It keeps its two buttons, whatever else can be done with a file.
static void draw_foot(void)
{
	char p[PATH_MAX], s[PATH_MAX + 40];
	int x = a.c.w - PAD, y = footer(&a), ty = y + (CTL - text_h(F_UI)) / 2;
	if (naming) {
		int ok = button_right(&a, &x, y, L("Tamam"), B_MAIN) || (a.ev.type == EV_KEY && a.ev.ch == '\n');
		if (button_right(&a, &x, y, L("Vazgeç"), B_PLAIN) || (a.ev.type == EV_KEY && a.ev.key == 1))
			naming = 0, a.again = 1;
		field_draw(&a.c, &a.t, &name, PAD, y, x - PAD, CTL, naming == 1 ? L("Yeni klasörün adı") : L("Yeni ad"), 1);
		if (naming && ok && name.s[0] && !strchr(name.s, '/')) {
			char from[PATH_MAX];
			full(p, name.s);
			if (naming == 2)
				full(from, list[sel].name);
			result(naming == 1 ? SYS(SYS_MKDIR, p) : SYS(SYS_RENAME, from, p), "");
			naming = 0, a.again = 1;
		}
		return;
	}
	if (mode == M_DELETE && sel >= 0) {
		if (button_right(&a, &x, y, L("Sil"), B_DANGER))
			delete_item(), a.again = 1;
		else if (button_right(&a, &x, y, L("Vazgeç"), B_PLAIN))
			mode = M_LIST, a.again = 1;
		if (mode == M_DELETE)
			fmt(s, sizeof s, L("%s silinsin mi? Klasör geri gelmez."), list[sel].name), text_fit(&a.c, F_UI, PAD, ty, x - PAD, s, a.t.text);
		return;
	}
	if (undo_seq) {
		if (button_right(&a, &x, y, L("Geri al"), B_PLAIN)) {
			i64 e = SYS(SYS_RESTORE, undo, undo_seq);
			undo_seq = 0, result(e, L("Geri geldi")), a.again = 1;
		}
	} else if (mode == M_LIST) {
		if (button_right(&a, &x, y, L("Aç"), sel >= 0 ? B_MAIN : B_OFF))
			act(D_OPEN);
		int at = x - button_w(L("Diğer"));
		if (button_right(&a, &x, y, L("Diğer"), sel >= 0 ? B_PLAIN : B_OFF))
			menu_open(&a, &menu, at, y);
	}
	if (msg[0])
		strlcpy(s, msg, sizeof s);
	else if (sel >= 0)
		strlcpy(s, list[sel].name, sizeof s);
	else
		fmt(s, sizeof s, L("%d öğe"), n);
	text_fit(&a.c, F_UI, PAD, ty, x - PAD, s, a.t.muted);
}

static void draw(void)
{
	char head[PATH_MAX + 40];
	int x = a.c.w - PAD;
	fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
	menu_begin(&a, &menu);
	if (mode == M_LIST && button_right(&a, &x, GAP, L("Yeni klasör"), strcmp(dir, "/programs") ? B_PLAIN : B_OFF))
		naming = 1, name.s[0] = 0, name.at = 0, undo_seq = 0;
	if (button(&a, PAD, GAP, CTL, CTL, "←", strcmp(dir, "/") || mode ? B_PLAIN : B_OFF)) {
		if (mode)
			mode = M_LIST;
		else
			up();
	}
	if (mode == M_HISTORY)
		fmt(head, sizeof head, L("%s dosyasının geçmişi"), list[sel].name);
	else
		strlcpy(head, dir, sizeof head);
	text_fit(&a.c, F_TITLE, PAD + CTL + 12, GAP + (CTL - text_h(F_TITLE)) / 2, x - PAD - CTL - 12, head, a.t.text);
	if (mode == M_HISTORY)
		draw_history(GAP + CTL + PAD);
	else
		draw_list(GAP + CTL + PAD);
	draw_foot();
	struct choice m[16];
	act(menu_end(&a, &menu, m, menu.open && sel >= 0 ? menu_of(m) : 0));
}

int main(int c, char **v)
{
	if (!app_open(&a, N("Dosyalar"), 680, 460))
		return 1;
	go(c > 1 ? v[1] : dir);
	if (!n && c < 2)
		go("/");
	u64 seen = now_us();
	while (app_next(&a, 1000)) {
		if (naming)
			field_key(&name, &a.ev);
		else if (a.ev.type == EV_KEY && !menu.open) {
			if (a.ev.key == 103 || a.ev.key == 108)
				sel = MAX(0, MIN(n - 1, sel + (a.ev.key == 108 ? 1 : -1)));
			else if (a.ev.ch == '\n' && sel >= 0)
				open_item(sel);
			else if (a.ev.key == 14)
				up();
			else if (a.ev.key == 60)  // F2
				act(D_NAME), a.ev.type = EV_NONE;
			else if (a.ev.key == 111)
				act(D_DELETE);
		}
		if (a.ev.type == EV_WHEEL)
			scroll -= (int)a.ev.key;
		if (mode == M_LIST && !naming && !menu.open && now_us() - seen > 1000000)
			load(), seen = now_us();
		// The window is about the chosen file, or else the folder.
		char about[PATH_MAX];
		if (sel >= 0)
			full(about, list[sel].name);
		else
			strlcpy(about, dir, sizeof about);
		app_about(&a, about);
		draw();
		app_show(&a);
	}
	return 0;
}
