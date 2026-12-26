// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The arithmetic of the ready views. Nothing here reads files or draws.
#include "view.h"
#include "wish.h"

#define SCALE 10000  // A number is kept with four digits after the point.

static int digit(char c) { return c >= '0' && c <= '9'; }

// A number in a line: digits with points and commas between them. A date or a time is none.
struct num { int at, end; };

static int next_number(const char *s, int from, struct num *n)
{
	for (int i = from; s[i]; i++) {
		if (!digit(s[i]) || (i && (digit(s[i - 1]) || (s[i - 1] >= 'a' && s[i - 1] <= 'z') || (s[i - 1] >= 'A' && s[i - 1] <= 'Z') || (u8)s[i - 1] >= 0x80)))
			continue;
		int e = i, bad = 0;
		while (digit(s[e]) || ((s[e] == '.' || s[e] == ',' || s[e] == ':' || s[e] == '/' || s[e] == '-') && digit(s[e + 1])))
			bad |= s[e] == ':' || s[e] == '/' || s[e] == '-', e++;
		if (!bad) {
			n->at = i, n->end = e;
			return 1;
		}
		i = e - 1;
	}
	return 0;
}

// Which sign is the one before the fraction? A number that can only be read in one way decides
// for the whole file. If there is none, the language does.
static char point_of(const char *text, int english)
{
	struct num n;
	for (int at = 0; next_number(text, at, &n); at = n.end) {
		int seps = 0, last = -1, kinds = 0;
		char first = 0;
		for (int i = n.at; i < n.end; i++)
			if (!digit(text[i])) {
				kinds |= text[i] == '.' ? 1 : 2;
				first = first ? first : text[i];
				seps++, last = i;
			}
		if (kinds == 3)
			return text[last];
		if (seps > 1)
			return first == '.' ? ',' : '.';
		if (seps && (n.end - last - 1 != 3 || last - n.at > 3 || text[n.at] == '0'))
			return text[last];
	}
	return english ? '.' : ',';
}

// The value of a number, or false if it is a date or has too many digits.
static int value(const char *s, struct num n, char point, i64 *out)
{
	i64 v = 0;
	int whole = 0, part = -1, group = -1;
	for (int i = n.at; i < n.end; i++) {
		if (s[i] == point) {
			if (part >= 0 || (group >= 0 && group != 3))
				return 0;
			part = 0;
		} else if (!digit(s[i])) {
			if (part >= 0 || (group >= 0 ? group != 3 : whole > 3))
				return 0;
			group = 0;
		} else if (part >= 0) {
			if (part < 4)
				v = v * 10 + (s[i] - '0');
			else if (s[i] != '0')
				return 0;  // Rounding would make a sum that is not right.
			part++;
		} else {
			if (++whole > 13)
				return 0;
			v = v * 10 + (s[i] - '0');
			group += group >= 0;
		}
	}
	if (part < 0 && group >= 0 && group != 3)
		return 0;
	for (int i = MAX(part, 0); i < 4; i++)
		v *= 10;
	*out = v;
	return 1;
}

static void sum_text(i64 v, char point, char *out, int max)
{
	char d[32], s[48];
	int k = 0, n;
	u64 u = v < 0 ? -(u64)v : (u64)v;
	n = fmt(d, sizeof d, "%lu", u / SCALE);
	if (v < 0)
		s[k++] = '-';
	for (int i = 0; i < n; i++) {
		if (i && (n - i) % 3 == 0)
			s[k++] = point == '.' ? ',' : '.';
		s[k++] = d[i];
	}
	u64 rest = u % SCALE;
	if (rest) {
		int width = 4;
		while (rest % 10 == 0 && width > 2)
			rest /= 10, width--;
		s[k++] = point;
		for (int i = width - 1; i >= 0; i--, rest /= 10)
			s[k + i] = (char)('0' + rest % 10);
		k += width;
	}
	s[k] = 0;
	strlcpy(out, s, (u64)max);
}

// Copies n bytes without the spaces and signs around them, and never half a letter.
static void piece(char *out, int max, const char *s, int n)
{
	while (n && strchr(" \t:;=,|*-\"\r", *s))
		s++, n--;
	while (n && strchr(" \t:;=,|\"\r", s[n - 1]))
		n--;
	if (n >= max) {
		n = max - 1;
		while (n && ((u8)s[n] & 0xC0) == 0x80)
			n--;
	}
	memcpy(out, s, (u64)n), out[n] = 0;
}

void view_numbers(struct view *v, const char *text, int chart, int english)
{
	char point = point_of(text, english), unit[16] = "";
	i64 sum = 0;
	v->kind = chart ? VIEW_CHART : VIEW_TABLE;
	v->nrows = v->lines = v->more = v->skipped = v->minus = v->several = 0, v->one_unit = 1, v->most = 0;
	for (const char *l = text; *l;) {
		const char *e = strchr(l, '\n');
		int n = e ? (int)(e - l) : (int)strlen(l), k = 0, at = 0, found = 0;
		char line[400];
		struct num one, last = {0, 0};
		i64 val = 0, x;
		piece(line, sizeof line, l, n);
		if (n && l[0] == '-' && digit(l[1]))  // Not the mark of a list.
			line[0] = '-', piece(line + 1, sizeof line - 1, l + 1, n - 1);
		l += n + (e != NULL);
		if (!line[0])
			continue;
		for (; next_number(line, at, &one); at = one.end)
			if (value(line, one, point, &x))
				last = one, val = x, found++;
		if (!found) {
			v->skipped++;
			continue;
		}
		int sign = last.at && line[last.at - 1] == '-' && (last.at == 1 || line[last.at - 2] == ' ' || line[last.at - 2] == ':');
		if (sign)
			val = -val, last.at--;
		char name[120], u[120], num[100];
		piece(name, sizeof name, line, last.at);
		piece(u, sizeof u, line + last.end, (int)strlen(line + last.end));
		if (!name[0] && strlen(u) > 0)  // "500 rent": the name comes after the number.
			strlcpy(name, u, sizeof name), u[0] = 0;
		if (strlen(u) >= sizeof unit)
			u[0] = 0;
		memcpy(num, line + last.at, (u64)MIN(last.end - last.at, 60)), num[MIN(last.end - last.at, 60)] = 0;
		if (!v->lines)
			strlcpy(unit, u, sizeof unit);
		v->one_unit &= !strcmp(unit, u);
		v->several += found > 1, v->minus |= val < 0, v->lines++, sum += val, v->most = MAX(v->most, val);
		k = v->nrows;
		if (chart)  // The largest first, and equal ones as in the file.
			for (k = 0; k < v->nrows && v->row[k].v >= val; k++)
				;
		if (k == VIEW_ROWS) {
			v->more++;
			continue;
		}
		if (v->nrows == VIEW_ROWS)
			v->more++;
		else
			v->nrows++;
		memmove(&v->row[k + 1], &v->row[k], (u64)(v->nrows - 1 - k) * sizeof v->row[0]);
		v->row[k].how = ROW_SAME, v->row[k].n = 0, v->row[k].v = val;
		strlcpy(v->row[k].a, name, sizeof v->row[k].a);
		fmt(v->row[k].b, sizeof v->row[k].b, u[0] ? u[0] == '%' ? "%s%s" : "%s %s" : "%s%s", num, u);
	}
	if (chart && v->minus) {  // A bar cannot be shorter than nothing.
		view_numbers(v, text, 0, english);
		v->minus = 2;
		return;
	}
	char t[40];
	sum_text(sum, point, t, sizeof t);
	fmt(v->total, sizeof v->total, unit[0] ? unit[0] == '%' ? "%s%s" : "%s %s" : "%s%s", t, unit);
	if (!v->lines)
		strlcpy(v->error, L("Bu dosyada sayı olan bir satır yok"), sizeof v->error);
}

// Two texts, line by line. The longest list of lines that both have, in the same order, stays as it is.
#define LINES 600
struct part { const char *s; int n; };

static int split(const char *t, struct part *p)
{
	int n = 0;
	while (*t) {
		const char *e = strchr(t, '\n');
		int k = e ? (int)(e - t) : (int)strlen(t);
		if (n == LINES)
			return -1;
		p[n].s = t, p[n++].n = k - (k && t[k - 1] == '\r');
		t += k + (e != NULL);
	}
	return n;
}

static int equal(struct part a, struct part b) { return a.n == b.n && !memcmp(a.s, b.s, (u64)a.n); }

static void copy(char *out, struct part p)
{
	int n = MIN(p.n, 119);
	while (n < p.n && n && ((u8)p.s[n] & 0xC0) == 0x80)
		n--;
	memcpy(out, p.s, (u64)n), out[n] = 0;
}

static void put(struct view *v, int how, const struct part *a, const struct part *b, int n)
{
	if (v->nrows == VIEW_ROWS) {
		v->more += how != ROW_FOLD && how != ROW_SAME;
		return;
	}
	int k = v->nrows++;
	v->row[k].how = how, v->row[k].n = n, v->row[k].v = 0, v->row[k].a[0] = v->row[k].b[0] = 0;
	if (a)
		copy(v->row[k].a, *a);
	if (b)
		copy(v->row[k].b, *b);
}

// Lines that are the same: the one before and the one after a change are shown, the others are counted.
static void put_same(struct view *v, const struct part *a, int n, int first, int last)
{
	int head = first ? 0 : 1, tail = last ? 0 : 1;
	if (n <= head + tail + 1) {
		for (int i = 0; i < n; i++)
			put(v, ROW_SAME, &a[i], &a[i], 1);
		return;
	}
	if (head)
		put(v, ROW_SAME, &a[0], &a[0], 1);
	put(v, ROW_FOLD, NULL, NULL, n - head - tail);
	if (tail)
		put(v, ROW_SAME, &a[n - 1], &a[n - 1], 1);
}

void view_compare(struct view *v, const char *ta, const char *tb)
{
	static struct part a[LINES], b[LINES];
	static u16 t[LINES + 1][LINES + 1];  // The longest common list from here to the end.
	int na = split(ta, a), nb = split(tb, b), i = 0, j = 0;
	v->kind = VIEW_COMPARE;
	v->nrows = v->more = v->changed = v->added = v->removed = 0;
	if (na < 0 || nb < 0) {
		fmt(v->error, sizeof v->error, L("Dosyalar uzun: en çok %d satır karşılaştırılabilir"), LINES);
		return;
	}
	for (int x = na; x >= 0; x--)
		for (int y = nb; y >= 0; y--)
			t[x][y] = x == na || y == nb ? 0 : equal(a[x], b[y]) ? (u16)(t[x + 1][y + 1] + 1) : MAX(t[x + 1][y], t[x][y + 1]);
	while (i < na || j < nb) {
		int same = 0, x = i, y = j;
		while (i + same < na && j + same < nb && equal(a[i + same], b[j + same]))
			same++;
		if (same) {
			put_same(v, a + i, same, !i && !j, i + same == na && j + same == nb);
			i += same, j += same;
			continue;
		}
		while ((x < na || y < nb) && !(x < na && y < nb && equal(a[x], b[y]))) {
			if (y == nb || (x < na && t[x + 1][y] >= t[x][y + 1]))
				x++;
			else
				y++;
		}
		int gone = x - i, come = y - j, both = MIN(gone, come);  // What stands in the same place was changed.
		v->changed += both, v->removed += gone - both, v->added += come - both;
		for (int k = 0; k < both; k++)
			put(v, ROW_CHANGED, &a[i + k], &b[j + k], 1);
		for (int k = both; k < gone; k++)
			put(v, ROW_REMOVED, &a[i + k], NULL, 1);
		for (int k = both; k < come; k++)
			put(v, ROW_ADDED, NULL, &b[j + k], 1);
		i = x, j = y;
	}
}

static const char *base(const char *p)
{
	const char *n = p;
	for (; *p; p++)
		if (*p == '/')
			n = p + 1;
	return n;
}

void view_head(const struct view *v, char *out, int max)
{
	int n[3] = {v->changed, v->added, v->removed}, k = 0;
	const char *say[3] = {L("%d satır değişti"), L("%d satır eklendi"), L("%d satır çıktı")};
	if (v->error[0]) {
		strlcpy(out, v->error, (u64)max);
		return;
	}
	if (v->kind != VIEW_COMPARE) {
		fmt(out, (u64)max, v->kind == VIEW_CHART ? L("%s, büyükten küçüğe:") : L("%s, %d satır:"), base(v->file[0]), v->lines);
		return;
	}
	for (int i = 0; i < 3; i++)
		if (n[i]) {
			k += fmt(out + k, (u64)(max - k), k ? ", " : ""), k += fmt(out + k, (u64)(max - k), say[i], n[i]);
			k = MIN(k, max - 1);
		}
	strlcpy(out + k, k ? ":" : L("İki dosya aynı."), (u64)(max - k));
}

void view_note(const struct view *v, char *out, int max)
{
	int k = 0;
	out[0] = 0;
	if (v->error[0])
		return;
	if (v->more)
		k = fmt(out, (u64)max, v->kind == VIEW_COMPARE ? L("%d fark daha var") : v->one_unit && v->kind == VIEW_TABLE ? L("%d satır daha var, toplama girdi") : L("%d satır daha var"), v->more);
	k = MIN(k, max - 1);
	if (v->kind != VIEW_COMPARE && v->skipped)
		k += fmt(out + k, (u64)(max - k), k ? ". " : ""), k += fmt(out + MIN(k, max - 1), (u64)(max - MIN(k, max - 1)), L("%d satırda sayı yok"), v->skipped);
	k = MIN(k, max - 1);
	if (v->kind != VIEW_COMPARE && v->several)
		k += fmt(out + k, (u64)(max - k), k ? ". " : ""), k += fmt(out + MIN(k, max - 1), (u64)(max - MIN(k, max - 1)), L("%d satırda birden çok sayı var, sonuncusu alındı"), v->several);
	k = MIN(k, max - 1);
	if (v->minus == 2)
		k += fmt(out + k, (u64)(max - k), k ? ". " : ""), k += fmt(out + MIN(k, max - 1), (u64)(max - MIN(k, max - 1)), "%s", L("Eksi sayı var, bu yüzden tablo"));
	k = MIN(k, max - 1);
	if (v->kind == VIEW_TABLE && !v->one_unit)
		k += fmt(out + k, (u64)(max - k), k ? ". " : ""), fmt(out + MIN(k, max - 1), (u64)(max - MIN(k, max - 1)), "%s", L("Birimler farklı, bu yüzden toplam yok"));
}

int view_wish(const char *q, const char *before, struct view *v)
{
	static const char *const BOTH[] = {"karsilastir", " fark", "ne degis", "compare", "difference", "differ", "what changed"};
	static const char *const TABLE[] = {" tablo", " table "}, *const CHART[] = {" grafi", " chart", " graph"};
	static const char *const OTHER[] = {" yaz ", " ekle ", " sil ", "write", "delete", "uygulama", " app ", "olustur"};
	char t[200];
	int n = 0, kind = VIEW_NONE;
	if (strlen(q) > 150 || strchr(q, '\n'))
		return 0;
	plain(q, t, sizeof t);
	for (int i = 0; i < LEN(OTHER); i++)
		if (strstr(t, OTHER[i]))
			return 0;
	for (int i = 0; i < LEN(BOTH); i++)
		kind = strstr(t, BOTH[i]) ? VIEW_COMPARE : kind;
	for (int i = 0; i < LEN(TABLE); i++)
		kind = strstr(t, TABLE[i]) ? VIEW_TABLE : kind;
	for (int i = 0; i < LEN(CHART); i++)
		kind = strstr(t, CHART[i]) ? VIEW_CHART : kind;
	if (!kind)
		return 0;
	memset(v, 0, sizeof *v);
	for (const char *p = q; *p;) {  // The names of files, as they were written: "bütçe.txt'yi" is bütçe.txt.
		static const char *const END[] = {".txt", ".csv", ".md"};
		char one[PATH_MAX];
		u64 l = 0;
		while (*p == ' ')
			p++;
		while (p[l] && p[l] != ' ')
			l++;
		if (l && l < sizeof one - 12) {
			memcpy(one, p, l), one[l] = 0;
			for (int i = 0; i < LEN(END); i++) {
				char *e = strstr(one, END[i]);
				u64 m = strlen(END[i]);
				if (!e || e == one || (e[m] >= 'a' && e[m] <= 'z') || digit(e[m]))
					continue;
				e[m] = 0;
				if (n == 2)
					return 0;
				fmt(v->file[n++], PATH_MAX, one[0] == '/' ? "%s" : "/documents/%s", one);
				break;
			}
		}
		p += l;
	}
	if (!n && kind != VIEW_COMPARE && before && before[0])
		strlcpy(v->file[n++], before, PATH_MAX);
	v->kind = kind;
	return n == (kind == VIEW_COMPARE ? 2 : 1);
}
