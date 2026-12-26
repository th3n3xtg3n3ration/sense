// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The ready views: numbers in lines, and two texts side by side, checked against a slow second way.
#include "../user/view.c"

int printf(const char *, ...), vsnprintf(char *, unsigned long, const char *, __builtin_va_list);
void abort(void);
#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); abort(); } } while (0)
static u32 seed = 7;
static u32 rnd(u32 n) { seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5; return seed % n; }

int fmt(char *o, u64 n, const char *f, ...)
{
	__builtin_va_list a;
	__builtin_va_start(a, f);
	int k = vsnprintf(o, n, f, a);
	__builtin_va_end(a);
	return k;
}
const char *L(const char *s) { return s; }
const char *const MONTHS[12];  // For user/wish.c, which is here for the plain letters.
struct date today(void) { return (struct date){0}; }

static struct view v;

static void table(const char *t, int english, const char *total, int lines)
{
	memset(&v, 0, sizeof v);
	view_numbers(&v, t, 0, english);
	if (strcmp(v.total, total) || v.lines != lines)
		printf("%s: %s, %d\n", t, v.total, v.lines);
	CHECK(!strcmp(v.total, total) && v.lines == lines);
}

int main(void)
{
	table("kira 12.000\nmarket 4.500\nelektrik 850\n", 0, "17.350", 3);
	CHECK(!strcmp(v.row[0].a, "kira") && !strcmp(v.row[0].b, "12.000") && v.most == 12000ll * SCALE);
	table("rent 12,000\nfood 4,500.50\n", 0, "16,500.50", 2);  // The numbers say how they are written.
	table("rent 1.250\nfood 2.5\n", 0, "3.75", 2);
	table("a 1.250\nb 1\n", 0, "1.251", 2);
	table("a 1.250\nb 1\n", 1, "2.25", 2);
	table("- kira: 100 TL\n- su: 50 TL\n\nnot yok\n", 0, "150 TL", 2);
	CHECK(v.skipped == 1 && v.one_unit && !strcmp(v.row[1].a, "su") && !strcmp(v.row[1].b, "50 TL"));
	table("elma 3 kg\nsut 2 litre\n", 0, "5 kg", 2);
	CHECK(!v.one_unit);
	table("toplanti 26.12.2026\nsaat 10:30\nbugun 2026-12-26\n", 0, "0", 0);  // Dates and times are no numbers.
	CHECK(v.error[0]);
	table("gelir 500\ngider -200\n", 0, "300", 2);
	CHECK(v.minus && !strcmp(v.row[1].b, "-200"));
	table("500 kira\n20 su\n", 0, "520", 2);
	CHECK(!strcmp(v.row[0].a, "kira"));
	table("kira 100 ocak 5\n", 0, "5", 1);
	CHECK(v.several == 1);
	table("a 0,1\nb 0,2\n", 0, "0,30", 2);
	table("a 99999999999999999999\n", 0, "0", 0);
	table("a;5\nb;6\n", 0, "11", 2);
	memset(&v, 0, sizeof v);
	view_numbers(&v, "a 1\nb 5\nc 3\nd 5\n", 1, 0);
	CHECK(v.row[0].a[0] == 'b' && v.row[1].a[0] == 'd' && v.row[2].a[0] == 'c' && v.row[3].a[0] == 'a');
	char big[4000];
	int k = 0;
	for (int i = 1; i <= 40; i++)
		k += fmt(big + k, sizeof big - (u64)k, "x%d %d\n", i, i);
	table(big, 0, "820", 40);
	CHECK(v.nrows == VIEW_ROWS && v.more == 40 - VIEW_ROWS);
	view_numbers(&v, big, 1, 0);
	CHECK(v.nrows == VIEW_ROWS && v.more == 40 - VIEW_ROWS && !strcmp(v.row[0].b, "40") && !strcmp(v.row[VIEW_ROWS - 1].b, "27"));

	memset(&v, 0, sizeof v);
	view_compare(&v, "kira 12\nmarket 4\na\nb\nc\ntelefon 3\n", "kira 13\nmarket 4\na\nb\nc\ntelefon 3\nspor 9\n");
	CHECK(v.changed == 1 && v.added == 1 && v.removed == 0 && v.nrows == 5);
	CHECK(v.row[0].how == ROW_CHANGED && v.row[1].how == ROW_SAME && v.row[2].how == ROW_FOLD && v.row[2].n == 3 && v.row[4].how == ROW_ADDED);
	view_compare(&v, "a\nb\n", "a\nb");
	CHECK(!v.changed && !v.added && !v.removed);
	for (int round = 0; round < 20000; round++) {  // As many lines stay as the longest common list has.
		char a[64], b[64];
		int na = (int)rnd(12), nb = (int)rnd(12), best = 0;
		for (int i = 0; i < na; i++)
			a[2 * i] = (char)('a' + rnd(3)), a[2 * i + 1] = '\n';
		for (int i = 0; i < nb; i++)
			b[2 * i] = (char)('a' + rnd(3)), b[2 * i + 1] = '\n';
		a[2 * na] = b[2 * nb] = 0;
		for (int m = 0; m < 1 << na; m++) {
			int at = 0, n = 0;
			for (int i = 0; i < na && at >= 0; i++) {
				if (!(m >> i & 1))
					continue;
				while (at < nb && b[2 * at] != a[2 * i])
					at++;
				at = at < nb ? at + 1 : -1, n++;
			}
			best = at >= 0 ? MAX(best, n) : best;
		}
		view_compare(&v, a, b);
		CHECK(na - v.changed - v.removed == best && nb - v.changed - v.added == best);
	}
	for (int round = 0; round < 200000; round++) {  // Rubbish.
		static const char C[] = "0123456789.,-: \n\nab%;\"\xC4\xB1";
		char a[200], out[300];
		int n = (int)rnd(sizeof a);
		for (int i = 0; i < n; i++)
			a[i] = C[rnd(sizeof C - 1)];
		a[n ? n - 1 : 0] = 0;
		memset(&v, 0, sizeof v);
		view_numbers(&v, a, (int)rnd(2), (int)rnd(2));
		view_head(&v, out, sizeof out), view_note(&v, out, sizeof out);
		CHECK(v.nrows <= VIEW_ROWS && v.nrows + v.more == v.lines);
	}
	struct { const char *q; int kind; const char *a, *b; } Q[] = {
		{"bütçe.txt ile yeni.txt arasında ne değişti?", VIEW_COMPARE, "/documents/bütçe.txt", "/documents/yeni.txt"},
		{"compare a.txt and /documents/b.md", VIEW_COMPARE, "/documents/a.txt", "/documents/b.md"},
		{"bütçe.txt'yi tablo yap", VIEW_TABLE, "/documents/bütçe.txt", ""}, {"show a.csv as a chart", VIEW_CHART, "/documents/a.csv", ""},
		{"grafik olarak göster", VIEW_CHART, "/documents/x.txt", ""}, {"compare a.txt", 0, "", ""}, {"tablo diye bir dosya yaz", 0, "", ""},
		{"bana bir grafik uygulaması yap", 0, "", ""}, {"a.txt dosyasını sil", 0, "", ""},
	};
	for (int i = 0; i < LEN(Q); i++) {
		int is = view_wish(Q[i].q, i == 4 ? "/documents/x.txt" : "", &v);
		if (is != !!Q[i].kind)
			printf("%s\n", Q[i].q);
		CHECK(is == !!Q[i].kind && (!is || (v.kind == Q[i].kind && !strcmp(v.file[0], Q[i].a) && !strcmp(v.file[1], Q[i].b))));
	}
	printf("view: ok, 20000 pairs of texts, 200000 broken ones\n");
	return 0;
}
