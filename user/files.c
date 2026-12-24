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
	sel = -1, scroll = 0, mode = M_LIST, naming = 0, msg[0] = 0;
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
		int k = (int)strlen(p), pic = k > 4 && !strcmp(p + k - 4, ".bmp"), js = k > 3 && !strcmp(p + k - 3, ".js");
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

static void draw_history(int y)
{
	char p[PATH_MAX], s[96], z[32];
	full(p, list[sel].name);
	fmt(s, sizeof s, L("%s dosyasının geçmişi"), list[sel].name);
	text(&a.c, F_BOLD, 18, y + 8, s, a.t.text);
	y += 36;
	for (int i = 0; i < nvers && y < a.c.h - 80; i++, y += 38) {
		struct date d = date_of(vers[i].mtime);
		size_text(z, sizeof z, vers[i].size);
		fmt(s, sizeof s, "%d %s %02d:%02d:%02d", d.day, L(MONTHS[d.month - 1]), d.hour, d.minute, d.second);
		text(&a.c, F_UI, 18, y + 8, s, a.t.text);
		text(&a.c, F_UI, 220, y + 8, vers[i].kind == KIND_DEL ? L("silindi") : z, a.t.muted);
		if (!i)
			text(&a.c, F_UI, a.c.w - 130, y + 8, L("şimdiki hali"), a.t.muted);
		else if (vers[i].kind == KIND_FILE && button(&a, a.c.w - 130, y, 110, 30, L("Geri getir"), B_PLAIN)) {
			result(SYS(SYS_RESTORE, p, vers[i].seq), L("Eski hali geri geldi"));
			mode = M_LIST;
			return;
		}
	}
}

static void draw_list(int y)
{
	static u64 last;
	static int last_i;
	int h = a.c.h - y - 54, rows = h / 34;
	scroll = MAX(0, MIN(scroll, n - rows));
	struct canvas full_c = a.c;
	a.c = clip(a.c, 0, y, a.c.w, h);
	if (!n)
		text(&a.c, F_UI, 18, y + 14, L("Bu klasör boş"), a.t.muted);
	for (int i = scroll; i < n && y < a.c.y1; i++, y += 34) {
		char z[32], when[48];
		struct date d = date_of(list[i].mtime);
		if (i == sel || over(&a, 8, y, a.c.w - 16, 32))
			rrect(&a.c, 8, y, a.c.w - 16, 32, 7, i == sel ? a.t.hover : a.t.panel);
		icon(&a.c, list[i].kind == KIND_DIR ? I_FOLDER : I_FILE, 16, (float)y + 4, 24, list[i].kind == KIND_DIR ? a.t.accent : a.t.muted);
		text_fit(&a.c, F_UI, 50, y + 7, a.c.w - 330, list[i].name, a.t.text);
		if (list[i].kind == KIND_FILE)
			size_text(z, sizeof z, list[i].size), text(&a.c, F_UI, a.c.w - 260, y + 7, z, a.t.muted);
		if (list[i].mtime)
			fmt(when, sizeof when, "%d %s %02d:%02d", d.day, L(MONTHS[d.month - 1]), d.hour, d.minute),
				text(&a.c, F_UI, a.c.w - 150, y + 7, when, a.t.muted);
		if (hit(&a, 8, y, a.c.w - 16, 32)) {
			u64 t = now_us();
			int twice = last_i == i && t - last < 450000;
			last = t, last_i = i, sel = i, msg[0] = 0;
			if (twice) {
				open_item(i);
				break;
			}
		}
	}
	a.c = full_c;
}

static void draw(void)
{
	char p[PATH_MAX];
	int y = a.c.h - 44, x = 12, writable = strcmp(dir, "/programs") != 0;
	fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
	if (button(&a, 12, 10, 34, 30, "←", strcmp(dir, "/") || mode ? B_PLAIN : B_OFF)) {
		if (mode)
			mode = M_LIST;
		else
			up();
	}
	text(&a.c, F_BOLD, 58, 16, dir, a.t.text);
	fill(&a.c, 0, 48, a.c.w, 1, a.t.line);
	if (mode == M_HISTORY)
		draw_history(52);
	else
		draw_list(54);
	fill(&a.c, 0, a.c.h - 53, a.c.w, 1, a.t.line);
	if (naming) {
		field_draw(&a.c, &a.t, &name, x, y, 260, 32, naming == 1 ? L("Yeni klasörün adı") : L("Yeni ad"), 1);
		int ok = button(&a, x + 270, y, 80, 32, L("Tamam"), B_MAIN) || (a.ev.type == EV_KEY && a.ev.ch == '\n');
		if (button(&a, x + 358, y, 80, 32, L("Vazgeç"), B_PLAIN) || (a.ev.type == EV_KEY && a.ev.key == 1))
			naming = 0;
		if (ok && name.s[0] && !strchr(name.s, '/')) {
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
		fmt(p, sizeof p, L("%s silinsin mi?"), list[sel].name);
		text(&a.c, F_UI, x + 6, y + 7, p, a.t.text);
		if (button(&a, a.c.w - 190, y, 80, 32, L("Sil"), B_DANGER)) {
			full(p, list[sel].name);
			result(SYS(SYS_REMOVE, p), L("Silindi. Terminalde \"geri DOSYA\" yazarsan geri gelir"));
			mode = M_LIST;
		}
		if (button(&a, a.c.w - 100, y, 88, 32, L("Vazgeç"), B_PLAIN))
			mode = M_LIST;
		return;
	}
	int has = sel >= 0 && mode == M_LIST;
	if (button(&a, x, y, 60, 32, L("Aç"), has ? B_MAIN : B_OFF))
		open_item(sel);
	x += 68;
	if (button(&a, x, y, 110, 32, L("Yeni klasör"), writable ? B_PLAIN : B_OFF))
		naming = 1, name.s[0] = 0, name.at = 0;
	x += 118;
	has = has && writable && !(sel >= 0 && !strcmp(dir, "/") && !strcmp(list[sel].name, "programs"));
	if (button(&a, x, y, 122, 32, L("Adını değiştir"), has ? B_PLAIN : B_OFF))
		naming = 2, strlcpy(name.s, list[sel].name, sizeof name.s), name.at = (int)strlen(name.s);
	x += 130;
	if (button(&a, x, y, 76, 32, L("Geçmiş"), has && list[sel].kind == KIND_FILE ? B_PLAIN : B_OFF)) {
		full(p, list[sel].name);
		nvers = (int)MAX(0, SYS(SYS_HISTORY, p, vers, 32)), mode = M_HISTORY;
	}
	x += 84;
	if (button(&a, x, y, 50, 32, L("Sil"), has ? B_DANGER : B_OFF))
		mode = M_DELETE;
	text_fit(&a.c, F_UI, x + 62, y + 7, a.c.w - x - 74, msg, a.t.muted);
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
		else if (a.ev.type == EV_KEY) {
			if (a.ev.key == 103 || a.ev.key == 108)
				sel = MAX(0, MIN(n - 1, sel + (a.ev.key == 108 ? 1 : -1)));
			else if (a.ev.ch == '\n' && sel >= 0)
				open_item(sel);
			else if (a.ev.key == 14)
				up();
		}
		if (a.ev.type == EV_WHEEL)
			scroll -= (int)a.ev.key;
		if (mode == M_LIST && !naming && now_us() - seen > 1000000)
			load(), seen = now_us();
		draw();
		app_show(&a);
	}
	return 0;
}
