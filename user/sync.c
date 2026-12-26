// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "sync.h"

struct sync_file *sync_find(const struct sync_list *l, const char *path)
{
	for (int a = 0, b = l->n; a < b;) {
		int m = (a + b) / 2, d = strcmp(path, l->f[m].path);
		if (!d)
			return &l->f[m];
		if (d < 0)
			b = m;
		else
			a = m + 1;
	}
	return NULL;
}

int sync_there(const struct sync_file *f)
{
	u8 d = 0;
	for (int i = 0; f && i < 32; i++)
		d |= f->hash[i];
	return d != 0;
}

struct sync_file *sync_add(struct sync_list *l, const char *path)
{
	struct sync_file *f = sync_find(l, path);
	if (f || l->n == SYNC_FILES)
		return f;
	int i = l->n++;
	for (; i && strcmp(l->f[i - 1].path, path) > 0; i--)
		l->f[i] = l->f[i - 1];
	memset(&l->f[i], 0, sizeof *f);
	strlcpy(l->f[i].path, path, PATH_MAX);
	return &l->f[i];
}

static struct sync_seen *seen_by(struct sync_file *f, u64 id)
{
	for (int i = 0; i < SYNC_SEEN; i++)
		if (f->seen[i].id == id || !f->seen[i].n) {
			f->seen[i].id = id;
			return &f->seen[i];
		}
	return NULL;
}

// The number is the time, or one more than before. So a machine that lost its list does not use a
// number again that the others know already.
int sync_touch(struct sync_file *f, u64 id, u64 now)
{
	struct sync_seen *s = seen_by(f, id);
	if (s)
		s->n = MAX(s->n + 1, now);
	return !!s;
}

int sync_update(struct sync_list *l, const struct sync_list *files, u64 id, u64 now)
{
	int ok = 1;
	for (int i = 0; i < l->n; i++)
		if (sync_there(&l->f[i]) && !sync_find(files, l->f[i].path)) {
			memset(l->f[i].hash, 0, 32), l->f[i].mtime = now;
			ok &= sync_touch(&l->f[i], id, now);
		}
	for (int i = 0; i < files->n; i++) {
		struct sync_file *f = sync_add(l, files->f[i].path);
		if (!f)
			return 0;
		if (memcmp(f->hash, files->f[i].hash, 32)) {
			memcpy(f->hash, files->f[i].hash, 32), f->mtime = files->f[i].mtime;
			ok &= sync_touch(f, id, now);
		}
	}
	return ok;
}

int sync_covers(const struct sync_file *a, const struct sync_file *b)
{
	for (int i = 0; b && i < SYNC_SEEN && b->seen[i].n; i++) {
		int k = 0;
		while (a && k < SYNC_SEEN && a->seen[k].n && a->seen[k].id != b->seen[i].id)
			k++;
		if (!a || k == SYNC_SEEN || a->seen[k].n < b->seen[i].n)
			return 0;
	}
	return 1;
}

int sync_what(const struct sync_file *m, const struct sync_file *t, u64 id, u64 now, struct sync_file *out)
{
	int have = sync_covers(m, t), they = sync_covers(t, m);
	int alike = m && t ? !memcmp(m->hash, t->hash, 32) : 0, what;
	if (have != they) {
		*out = have ? *m : *t;
		return alike ? SYNC_JOIN : have ? SYNC_MINE : SYNC_THEIRS;
	}
	if (have && alike)
		return SYNC_SAME;
	if (alike)
		what = SYNC_JOIN;
	else if (!sync_there(m) || !sync_there(t))  // What was changed is worth more than that it was deleted.
		what = sync_there(m) ? SYNC_MINE : SYNC_THEIRS;
	else if (m->mtime != t->mtime)
		what = m->mtime > t->mtime ? SYNC_MINE_WINS : SYNC_THEIRS_WIN;
	else
		what = memcmp(m->hash, t->hash, 32) > 0 ? SYNC_MINE_WINS : SYNC_THEIRS_WIN;
	const struct sync_file *less = what == SYNC_THEIRS || what == SYNC_THEIRS_WIN ? m : t;
	*out = less == m ? *t : *m;
	for (int i = 0; i < SYNC_SEEN && less->seen[i].n; i++) {
		struct sync_seen *s = seen_by(out, less->seen[i].id);
		if (!s)
			return -1;
		s->n = MAX(s->n, less->seen[i].n);
	}
	return what == SYNC_JOIN || sync_touch(out, id, now) ? what : -1;
}

int sync_path(const char *p)
{
	u64 n = strlen(p);
	if (n >= PATH_MAX || strncmp(p, "/documents/", 11) || p[n - 1] == '/')
		return 0;
	for (const char *q = p; *q; q++)
		if ((u8)*q < 32 || *q == 127 || (*q == '/' && (q[1] == '/' || (q[1] == '.' && (!q[2] || q[2] == '/' || (q[2] == '.' && (!q[3] || q[3] == '/')))))))
			return 0;
	return 1;
}

void sync_other_name(char *out, const char *path, const char *from, int number)
{
	char add[64], who[40];
	int dot = -1, n = (int)strlen(path), slash = 0;
	strlcpy(who, from, sizeof who);
	for (char *w = who; *w; w++)
		if (*w == '/' || (u8)*w < 32)
			*w = '-';
	for (int i = 0; i < n; i++)
		if (path[i] == '/')
			slash = i, dot = -1;
		else if (path[i] == '.' && i > slash + 1)
			dot = i;
	const char *end = dot < 0 ? "" : path + dot;
	if (strlen(end) > 16)
		end = "";
	int stem = n - (int)strlen(end);
	if (number > 1)
		fmt(add, sizeof add, " (%s %d)%s", who, number, end);
	else
		fmt(add, sizeof add, " (%s)%s", who, end);
	stem = MIN(stem, PATH_MAX - 1 - (int)strlen(add));
	while (stem && ((u8)path[stem] & 0xC0) == 0x80)  // Not in the middle of a letter.
		stem--;
	memcpy(out, path, (u64)stem);
	strlcpy(out + stem, add, (u64)(PATH_MAX - stem));
}

void sync_sort(struct sync_list *l)
{
	struct sync_file t;
	for (int gap = l->n / 2; gap; gap /= 2)
		for (int i = gap; i < l->n; i++) {
			int k = i;
			t = l->f[i];
			for (; k >= gap && strcmp(l->f[k - gap].path, t.path) > 0; k -= gap)
				l->f[k] = l->f[k - gap];
			l->f[k] = t;
		}
}

int sync_line(const struct sync_file *f, char *out)
{
	char *p = out;
	for (int k = 0; k < 32; k++)
		*p++ = "0123456789abcdef"[f->hash[k] >> 4], *p++ = "0123456789abcdef"[f->hash[k] & 15];
	p += fmt(p, 24, " %lu ", f->mtime);
	for (int i = 0; i < SYNC_SEEN && f->seen[i].n; i++)
		p += fmt(p, 48, "%s%lu:%lu", i ? "," : "", f->seen[i].id, f->seen[i].n);
	p += fmt(p, PATH_MAX + 2, " %s\n", f->path);
	return (int)(p - out);
}

char *sync_write(const struct sync_list *l, u32 *size)
{
	u64 room = 65536, k = 0;
	char *b = malloc(room);
	for (int i = 0; b && i < l->n; i++) {
		if (room - k < SYNC_LINE + 64) {
			char *more = realloc(b, room *= 2);
			if (!more)
				free(b);
			b = more;
		}
		if (b)
			k += (u64)sync_line(&l->f[i], b + k);
	}
	if (b)
		b[k] = 0;
	*size = (u32)k;
	return b;
}

static int digit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

// A number that ends with this letter.
static int number(const char **t, const char *end, char stop, u64 *out)
{
	const char *p = *t;
	u64 n = 0;
	for (; p < end && *p >= '0' && *p <= '9'; p++) {
		if (n > (~0ull - 9) / 10)
			return 0;
		n = n * 10 + (u64)(*p - '0');
	}
	if (p == *t || p == end || *p != stop)
		return 0;
	*t = p + 1, *out = n;
	return 1;
}

int sync_read(struct sync_list *l, int max, const char *t, u64 n)
{
	const char *end = t + n;
	l->n = 0;
	while (t < end) {
		if (l->n == max || end - t < 67)
			return 0;
		struct sync_file *f = &l->f[l->n];
		memset(f, 0, sizeof *f);
		for (int k = 0; k < 32; k++, t += 2) {
			if (digit(t[0]) < 0 || digit(t[1]) < 0)
				return 0;
			f->hash[k] = (u8)(digit(t[0]) << 4 | digit(t[1]));
		}
		if (*t++ != ' ' || !number(&t, end, ' ', &f->mtime))
			return 0;
		int k = 0;
		do {
			if (k == SYNC_SEEN || !number(&t, end, ':', &f->seen[k].id))
				return 0;
			for (int i = 0; i < k; i++)
				if (f->seen[i].id == f->seen[k].id)
					return 0;
			if (!number(&t, end, ',', &f->seen[k].n) && !number(&t, end, ' ', &f->seen[k].n))
				return 0;
		} while (f->seen[k].n && t[-1] == ',' && ++k);
		if (!f->seen[k].n)
			return 0;
		for (k = 0; t < end && *t != '\n'; t++)
			if (k == PATH_MAX - 1)
				return 0;
			else
				f->path[k++] = *t;
		if (t++ == end || !sync_path(f->path) || (l->n && strcmp(f[-1].path, f->path) >= 0))
			return 0;
		l->n++;
	}
	return 1;
}
