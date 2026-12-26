// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Two and three machines change files at random and come together again. Nothing that somebody
// wrote may be lost, and in the end all have the same.
#include "../user/sync.h"

int printf(const char *, ...), rand(void), vsnprintf(char *, unsigned long, const char *, __builtin_va_list);
_Noreturn void exit(int);
#define CHECK(c) do { if (!(c)) { printf("sync_test.c:%d: %s\n", __LINE__, #c); exit(1); } } while (0)

int fmt(char *out, u64 size, const char *f, ...)
{
	__builtin_va_list v;
	__builtin_va_start(v, f);
	int n = vsnprintf(out, size, f, v);
	__builtin_va_end(v);
	return MIN(n, (int)size - 1);
}

// A file is its path and one number, which is what it says. `disk` is what is there, `known` the list.
struct side { struct sync_file f[600], k[SYNC_FILES]; struct sync_list disk, known; };
static struct side s[3];
static int next = 1, wanted[60000];  // Is this text the newest of somebody's work?

static int text_of(const struct sync_file *f)
{
	int t = 0;
	if (f)
		memcpy(&t, f->hash, 4);
	return t;
}

static void set(struct side *a, const char *path, int text, u64 when)
{
	struct sync_file *f = sync_find(&a->disk, path);
	if (!text) {
		if (f)
			*f = a->f[--a->disk.n], sync_sort(&a->disk);
		return;
	}
	CHECK(a->disk.n < 600);
	f = sync_add(&a->disk, path);
	memset(f->hash, 0, 32), memcpy(f->hash, &text, 4), f->mtime = when;
}

static int has(const struct side *a, int text)
{
	for (int i = 0; i < a->disk.n; i++)
		if (text_of(&a->f[i]) == text)
			return 1;
	return 0;
}

// The same steps as in home.c. It may break off after any of them.
static int together(int x, int y, u64 now, int breaks)
{
	static struct sync_file mf[SYNC_FILES], tf[SYNC_FILES];
	struct side *a = &s[x], *b = &s[y];
	CHECK(sync_update(&a->known, &a->disk, (u64)x + 1, now) && sync_update(&b->known, &b->disk, (u64)y + 1, now));
	struct sync_list m = {mf, a->known.n}, t = {tf, b->known.n};
	memcpy(mf, a->k, sizeof *mf * (u64)m.n), memcpy(tf, b->k, sizeof *tf * (u64)t.n);
	int changed = 0;
	for (int i = 0; i < m.n + t.n; i++) {
		const char *p = i < m.n ? m.f[i].path : t.f[i - m.n].path;
		const struct sync_file *f = sync_find(&m, p), *g = sync_find(&t, p);
		struct sync_file out;
		if (i >= m.n && f)
			continue;
		int what = sync_what(f, g, (u64)x + 1, now, &out), n = 1;
		CHECK(what >= 0);
		if (what == SYNC_SAME)
			continue;
		changed++;
		if (breaks && !(rand() % breaks))
			return -1;
		if (what == SYNC_MINE_WINS || what == SYNC_THEIRS_WIN) {
			char other[PATH_MAX];
			do
				sync_other_name(other, p, what == SYNC_THEIRS_WIN ? "a" : "b", n++);
			while (sync_find(&a->known, other) || sync_find(&b->known, other));
			CHECK(sync_path(other));
			int text = text_of(what == SYNC_THEIRS_WIN ? f : g);
			set(a, other, text, now);
			struct sync_file *o = sync_add(&a->known, other);
			memcpy(o->hash, sync_find(&a->disk, other)->hash, 32), o->mtime = now, sync_touch(o, (u64)x + 1, now);
			if (breaks && !(rand() % breaks))
				return -1;
			set(b, other, text, now), *sync_add(&b->known, other) = *o;
		}
		if (what != SYNC_JOIN)
			set(what == SYNC_THEIRS || what == SYNC_THEIRS_WIN ? a : b, p, text_of(&out), now);
		if (breaks && !(rand() % breaks))  // The file is there, and the list does not know it.
			return -1;
		*sync_add(&a->known, p) = out;
		if (breaks && !(rand() % breaks))
			return -1;
		*sync_add(&b->known, p) = out;
	}
	CHECK(a->disk.n == b->disk.n);
	for (int i = 0; i < a->disk.n; i++)
		CHECK(!strcmp(a->f[i].path, b->f[i].path) && text_of(&a->f[i]) == text_of(&b->f[i]));
	return changed;
}

static void run(int machines, int rounds, int breaks)
{
	memset(wanted, 0, sizeof wanted), next = 1;
	for (int i = 0; i < 3; i++)
		s[i].disk = (struct sync_list){s[i].f, 0}, s[i].known = (struct sync_list){s[i].k, 0};
	for (int r = 1; r <= rounds; r++) {
		for (int i = rand() % 5; i; i--) {
			int m = rand() % machines;
			char p[PATH_MAX];
			fmt(p, sizeof p, "/documents/%s%d.txt", rand() % 2 ? "" : "sub/", rand() % 6);
			// Whoever writes over a text or deletes it has seen it.
			wanted[text_of(sync_find(&s[m].disk, p))] = 0;
			if (rand() % 4)
				wanted[next] = 1, set(&s[m], p, next++, (u64)r * 1000);
			else
				set(&s[m], p, 0, 0);
		}
		if (breaks && !(rand() % 40))
			s[rand() % machines].known.n = 0;  // The list was lost.
		int x = rand() % machines;
		together(x, (x + 1 + rand() % (machines - 1)) % machines, (u64)r * 1000, breaks);
	}
	int still = 1;
	for (int k = 0; k < 4 && still; k++)
		for (int i = still = 0; i < machines; i++)
			still += together(i, (i + 1) % machines, (u64)(rounds + 1) * 1000, 0);
	CHECK(!still);  // Nothing goes round and round.
	for (int t = 1; t < next; t++)
		for (int i = 0; i < machines && wanted[t]; i++)
			if (!has(&s[i], t)) { printf("breaks %d machines %d text %d of %d side %d\n", breaks, machines, t, next, i); exit(1); }
}

int main(void)
{
	char o[PATH_MAX], longer[PATH_MAX];
	sync_other_name(o, "/documents/plan.txt", "salon", 1);
	CHECK(!strcmp(o, "/documents/plan (salon).txt"));
	sync_other_name(o, "/documents/a.b/plan", "sa/lon", 2);
	CHECK(!strcmp(o, "/documents/a.b/plan (sa-lon 2)"));
	sync_other_name(o, "/documents/.gizli", "x", 1);
	CHECK(!strcmp(o, "/documents/.gizli (x)"));
	strlcpy(longer, "/documents/", sizeof longer);
	while (strlen(longer) < PATH_MAX - 3)
		strlcpy(longer + strlen(longer), "ğ", 3);
	sync_other_name(o, longer, "salon", 1);
	CHECK(sync_path(o) && strstr(o, "ğ (salon)"));
	static const char *const bad[] = {"/documents", "/documents/", "/settings/x", "/documents/../settings/x", "/documents/a/..", "/documents/./a", "/documents//a", "/documents/a/", "/documents/a\nb", "/documentsx/a", ""};
	for (int i = 0; i < LEN(bad); i++)
		CHECK(!sync_path(bad[i]));
	CHECK(sync_path("/documents/..a") && sync_path("/documents/a..b/c.txt") && sync_path("/documents/ğ ü.txt"));

	for (int i = 0; i < 300; i++)
		run(2, 30, 0), run(3, 30, 0), run(2, 30, 6), run(3, 30, 6);

	// The list as text, and damaged lists.
	static struct sync_file f[SYNC_FILES];
	struct sync_list l = {f, 0}, *k0 = &s[0].known;
	u32 n;
	char *t = sync_write(k0, &n);
	CHECK(k0->n > 2 && sync_read(&l, SYNC_FILES, t, n) && l.n == k0->n && !sync_read(&l, 2, t, n) && sync_read(&l, SYNC_FILES, t, n));
	for (int i = 0; i < l.n; i++)
		CHECK(!strcmp(f[i].path, k0->f[i].path) && !memcmp(&f[i], &k0->f[i], 40 + sizeof f->seen));
	for (int i = 0; i < 20000; i++) {
		u32 k = (u32)rand() % (n + 1);
		char *c = malloc(k + 1);
		memcpy(c, t, k), c[k] = 0;
		for (int j = rand() % 3; j && k; j--)
			c[(u32)rand() % k] = (char)rand();
		if (sync_read(&l, SYNC_FILES, c, k))
			for (int j = 0; j < l.n; j++)
				CHECK(sync_path(f[j].path));
		free(c);
	}
	free(t);
	printf("sync: ok\n");
	return 0;
}
