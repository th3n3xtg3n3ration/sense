// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "lock.h"

#define SHEET 440
#define LETTERS 24  // Of the recovery key: 31 different ones, so nobody guesses it.

int lock_mode;
static struct field f[3];
static int at, waits, bad;
static char key[LETTERS + 1], note[160];

static int nfields(void) { return lock_mode == LOCK_CHANGE ? 3 : lock_mode == LOCK_NEW ? 2 : 1; }

static void forget(void *p, u64 n)
{
	memset(p, 0, n);
	asm volatile("" : : "r"(p) : "memory");
}

static void empty(void) { forget(f, sizeof f), at = 0; }

void lock_open(int mode)
{
	empty();
	forget(key, sizeof key);
	lock_mode = mode, waits = bad = 0, note[0] = 0;
}

int lock_covers(void) { return lock_mode == LOCK_BOOT || lock_mode == LOCK_SCREEN; }
int lock_waits(void) { return waits; }

static void wrong(const char *s) { strlcpy(note, s, sizeof note), bad = 1; }

static int letters(const char *s)
{
	int n = 0;
	while (*s)
		utf8_next(&s), n++;
	return n;
}

// Letters and digits that look like no other. Bytes that would make some of them likelier are left out.
static int make_key(void)
{
	static const char T[] = "abcdefghjkmnpqrstuvwxyz23456789";
	int n = 0;
	for (int tries = 0; n < LETTERS && tries < 20; tries++) {
		u8 r[32];
		if (SYS(SYS_RANDOM, r, sizeof r) < 0)
			return 0;
		for (int i = 0; i < 32 && n < LETTERS; i++)
			if (r[i] < 248)
				key[n++] = T[r[i] % 31];
		forget(r, sizeof r);
	}
	key[n] = 0;
	return n == LETTERS;
}

// "K7MQ-x2fd" as it is kept: small letters without what stands between them.
static void bare(const char *s, char *out, int max)
{
	int n = 0;
	for (; *s && n < max - 1; s++)
		if (*s != '-' && *s != ' ')
			out[n++] = *s >= 'A' && *s <= 'Z' ? (char)(*s + 32) : *s;
	out[n] = 0;
}

static void go_on(void)
{
	int n = nfields();
	const char *next = f[lock_mode == LOCK_CHANGE].s, *again = f[n - 1].s;
	note[0] = 0, bad = 0;
	if (lock_mode != LOCK_KEY && at < n - 1) {  // Enter goes to the next field first.
		at++;
		return;
	}
	if (lock_mode == LOCK_NEW || lock_mode == LOCK_CHANGE) {
		if (letters(next) < 8)
			return at = n - 2, wrong(L("Parola en az 8 harf olsun"));
		if (strlen(next) > 120)
			return wrong(L("Parola çok uzun"));
		if (strcmp(next, again))
			return wrong(L("İkisi aynı değil"));
	}
	if (lock_mode == LOCK_NEW) {
		if (!make_key())
			return wrong(L("Bu bilgisayarda rastgele sayı üreten bir aygıt yok"));
		lock_mode = LOCK_KEY, at = 2;  // The word stays in the first field.
		return;
	}
	if (lock_mode == LOCK_KEY) {
		char last[8];
		bare(f[2].s, last, sizeof last);
		if (strcmp(last, key + LETTERS - 4))
			return wrong(L("Kâğıda bak: son dört harf bu değil"));
	}
	if (lock_mode == LOCK_KEY || f[0].s[0])
		waits = 1;
}

void lock_key(const struct sz_event *e)
{
	int sheet = !lock_covers(), one = lock_mode == LOCK_KEY;
	if (waits)
		return;
	if (e->key == 1) {
		if (sheet)
			lock_open(LOCK_AWAY);
		else
			empty();
	} else if (e->ch == '\n') {
		go_on();
	} else if (e->ch == '\t' || e->key == 15 || e->key == 103 || e->key == 108) {
		int n = nfields(), back = e->key == 103 || e->mods & MOD_SHIFT;
		if (!one)
			at = (at + (back ? n - 1 : 1)) % n;
	} else if (field_key(&f[at], e)) {
		note[0] = 0, bad = 0;
	}
}

// A word is tried as it was typed, and then as a recovery key.
const char *lock_run(int hint)
{
	const char *done = NULL;
	int mode = lock_mode, what = mode == LOCK_BOOT ? DISK_OPEN : mode == LOCK_SCREEN ? DISK_CHECK : mode == LOCK_CHANGE ? DISK_WORD : DISK_FREE;
	i64 e;
	waits = 0;
	if (mode == LOCK_KEY) {
		e = SYS(SYS_LOCK, DISK_LOCK, f[0].s, key, hint);
		done = L("Disk kilitli. Her açılışta parolanı sorar");
	} else {
		char k[128];
		e = SYS(SYS_LOCK, what, f[0].s, f[1].s);
		bare(f[0].s, k, sizeof k);
		if (e == E_PERM && mode != LOCK_REMOVE && strlen(k) == LETTERS)
			e = SYS(SYS_LOCK, what, k, f[1].s);
		forget(k, sizeof k);
		done = mode == LOCK_CHANGE ? L("Parola değişti") : mode == LOCK_REMOVE ? L("Diskin kilidi kalktı") : "";
	}
	if (e >= 0) {
		lock_open(LOCK_AWAY);
		return done;
	}
	if (mode == LOCK_CHANGE)
		at = 0;
	else if (mode != LOCK_KEY)
		empty();
	wrong(e == E_PERM ? L("Bu parola değil") : error_text(e));
	return NULL;
}

// A field that shows a dot for each letter, or the letters of the recovery key.
static void draw_field(struct app *a, int i, int x, int y, int w, const char *hint)
{
	struct canvas *c = &a->c;
	int focused = i == at && !waits, n = letters(f[i].s), step = 10, most = (w - 32) / step;
	rrect(c, x, y, w, CTL, 8, a->t.field);
	rframe(c, x, y, w, CTL, 8, focused ? 1.6f : 1, bad && focused ? a->t.danger : focused ? a->t.accent : a->t.line);
	if (lock_mode == LOCK_KEY) {
		field_draw(c, &a->t, &f[i], x, y, w, CTL, hint, focused);
	} else {
		int shown = MIN(n, most);
		for (int k = 0; k < shown; k++)
			circle(c, (float)(x + 16 + k * step), (float)y + CTL / 2, 2.6f, a->t.text);
		if (!n)
			text(c, F_UI, x + 15, y + (CTL - text_h(F_UI)) / 2, hint, a->t.muted);
		if (focused)
			fill(c, x + 12 + shown * step, y + (CTL - text_h(F_UI)) / 2, 1, text_h(F_UI), a->t.accent);
	}
	if (hit(a, x, y, w, CTL) && lock_mode != LOCK_KEY)
		at = i;
}

static void center(struct canvas *c, int font, int y, const char *s, u32 color) { text(c, font, (c->w - text_w(font, s)) / 2, y, s, color); }

static void draw_cover(struct app *a, int caps)
{
	struct canvas *c = &a->c;
	struct date d = today();
	char t[80];
	int y = c->h / 2 - 150, x = (c->w - 320) / 2;
	fill(c, 0, 0, c->w, c->h, 0x70081820);
	logo(c, (float)c->w / 2, (float)y - 30, 44, 255);
	fmt(t, sizeof t, "%02d:%02d", d.hour, d.minute);
	center(c, F_BIG, y + 16, t, 0xFFFFFFFF);
	if (lang_get())
		fmt(t, sizeof t, "%s, %d %s", L(DAYS[d.weekday]), d.day, L(MONTHS[d.month - 1]));
	else
		fmt(t, sizeof t, "%d %s %s", d.day, L(MONTHS[d.month - 1]), L(DAYS[d.weekday]));
	center(c, F_UI, y + 60, t, 0xFFE4EEF0);
	draw_field(a, 0, x, y + 100, 320, L("Parola"));
	const char *s = waits ? L("Bakılıyor") : note[0] ? note : lock_mode == LOCK_BOOT ? L("Parolanı yaz, Enter'a bas. Kurtarma anahtarı da olur") : L("Parolanı yaz, Enter'a bas");
	center(c, F_SMALL, y + 142, s, bad && !waits ? 0xFFFFC9C0 : 0xFFE4EEF0);
	if (caps)
		center(c, F_SMALL, y + 162, L("Büyük harf kilidi açık"), 0xFFFFE1A8);
	if (button(a, (c->w - button_w(L("Bilgisayarı kapat"))) / 2, c->h - 72, button_w(L("Bilgisayarı kapat")), CTL, L("Bilgisayarı kapat"), B_PLAIN))
		SYS(SYS_POWER, POWER_OFF);
}

void lock_ui(struct app *a, int caps)
{
	if (lock_covers()) {
		draw_cover(a, caps);
		return;
	}
	struct canvas *c = &a->c;
	int n = nfields(), h = 24 + 24 + 12 + 40 + (lock_mode == LOCK_KEY ? 88 + 24 : 0) + n * 60 + 24 + CTL + 24;
	int x = (c->w - SHEET) / 2, y = MAX(40, (c->h - h) / 2), w = SHEET - 48, before = lock_mode;
	static const char *const HEAD[] = {"", "", "", N("Diski kilitle"), N("Kurtarma anahtarı"), N("Parolayı değiştir"), N("Diskin kilidini kaldır")};
	static const char *const ABOUT[] = {"", "", "", N("Diskteki her şey şifrelenir. Her açılışta parolan sorulur."), N("Parolanı unutursan diski yalnız bu açar. Kâğıda yaz."),
					    N("Eski parolanın yerine kurtarma anahtarı da olur."), N("Dosyaların açık yazılır. Diski alan herkes okuyabilir.")};
	static const char *const LABEL[3][3] = {{N("Parola, en az 8 harf"), N("Bir daha")}, {N("Eski parola"), N("Yeni parola, en az 8 harf"), N("Bir daha")}, {N("Parola")}};
	fill(c, 0, 0, c->w, c->h, 0x90081018);
	shadow(c, x, y, SHEET, h, 12, 50, 170);
	rrect(c, x, y, SHEET, h, 12, a->t.bg);
	rframe(c, x, y, SHEET, h, 12, .5f, a->t.line);
	x += 24, y += 24;
	text(c, F_TITLE, x, y, L(HEAD[lock_mode]), a->t.text);
	y += 36;
	text_fit(c, F_UI, x, y, w, L(ABOUT[lock_mode]), a->t.muted);
	if (lock_mode == LOCK_KEY)
		text_fit(c, F_UI, x, y + 18, w, L("Bir daha gösterilmez."), a->t.muted);
	y += lock_mode == LOCK_KEY ? 48 : 40;
	if (lock_mode == LOCK_KEY) {
		rrect(c, x, y, w, 88, 12, a->t.panel);
		for (int r = 0; r < 2; r++) {
			char t[16];
			const char *k = key + r * 12;
			fmt(t, sizeof t, "%c%c%c%c-%c%c%c%c-%c%c%c%c", k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], k[8], k[9], k[10], k[11]);
			center(c, F_TITLE, y + 18 + r * 28, t, a->t.text);
		}
		y += 88 + 16;
	}
	for (int i = 0; i < n; i++, y += 60) {
		const char *l = lock_mode == LOCK_KEY ? L("Yazdığını göster: son dört harf") : L(LABEL[lock_mode == LOCK_CHANGE ? 1 : lock_mode == LOCK_REMOVE ? 2 : 0][i]);
		text(c, F_SMALL, x, y, l, a->t.muted);
		draw_field(a, lock_mode == LOCK_KEY ? 2 : i, x, y + 18, w, "");
	}
	const char *s = waits ? lock_mode == LOCK_KEY ? L("Disk şifreleniyor") : L("Bakılıyor") : note[0] ? note : caps ? L("Büyük harf kilidi açık") : "";
	text_fit(c, F_SMALL, x, y, w, s, bad && !waits ? a->t.danger : a->t.muted);
	y += 24;
	int right = x + w;
	const char *yes = lock_mode == LOCK_NEW ? L("Devam") : lock_mode == LOCK_KEY ? L("Diski kilitle") : lock_mode == LOCK_CHANGE ? L("Değiştir") : L("Kilidi kaldır");
	if (button_right(a, &right, y, yes, waits ? B_OFF : lock_mode == LOCK_REMOVE ? B_DANGER : B_MAIN))
		at = lock_mode == LOCK_KEY ? 2 : n - 1, go_on();
	if (lock_mode == before && button_right(a, &right, y, L("Vazgeç"), waits ? B_OFF : B_PLAIN))
		lock_open(LOCK_AWAY);
}
