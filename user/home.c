// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The machines at home. "home add" makes two of them known to each other, "home stay" waits in
// the background and keeps the documents of all of them the same. There is no server and no cloud:
// each machine calls the others, and the kernel lets only the own network through.
//
// After the meeting (pair.h) the one that called asks, and the other does what it is told:
//   L             the list of files (sync.h)
//   G path        a file
//   P line, file  this file, with its line for the list. Refused when the file here has a change
//                 that the line does not know
//   E line        only the line: the same file with other changes, or a deleted one
//   Q             that was all
//
// A machine without a language model asks one that has it. The kernel starts "home think" for each
// program that wants to ask, and gives it the two pipes that else lead to the model. On the other side
// "home mind" waits and starts "home line" for each caller, with two pipes to the model there. These two
// only carry what comes, so neither the one who asks nor the model knows of the way between.
#include "pair.h"
#include "sync.h"

enum { PORT_TALK = 7474, PORT_PAIR = 7475, PORT_MIND = 7476, PEERS = 16, BLOB_MAX = 25 << 20, WAIT_MS = 15000, PAIR_MS = 120000 };
#define DIR_HOME "/settings/home"
#define DOCS "/documents"

struct peer { u8 key[32]; u32 ip, mb; u64 last; char name[40]; };
static struct peer peers[PEERS];
static int npeers, raw;
static u8 secret[32];
static u64 my_id;
static char my_name[40];

struct line { int fd; struct talk out, in; struct pair pair; char name[40]; u32 ip, mb; };

static int fail(const char *what, i64 e)
{
	eprint("%s: %s\n", what, error_text(e));
	return 1;
}

static u64 unix_now(void)
{
	struct sz_time t;
	SYS(SYS_TIME, &t);
	return t.unix_s;
}

// ---- What is kept ----

static void hex(char *out, const u8 *b, int n)
{
	for (int i = 0; i < n; i++)
		fmt(out + 2 * i, 3, "%c%c", "0123456789abcdef"[b[i] >> 4], "0123456789abcdef"[b[i] & 15]);
}

static int unhex(const char *s, u8 *b, int n)
{
	for (int i = 0; i < 2 * n; i++) {
		int d = s[i] >= '0' && s[i] <= '9' ? s[i] - '0' : s[i] >= 'a' && s[i] <= 'f' ? s[i] - 'a' + 10 : -1;
		if (d < 0)
			return 0;
		b[i / 2] = (u8)(i % 2 ? b[i / 2] | d : d << 4);
	}
	return 1;
}

static u64 figure(const char **p)
{
	u64 n = 0;
	for (; **p >= '0' && **p <= '9'; ++*p)
		n = n * 10 + (u64)(**p - '0');
	*p += **p == ' ';
	return n;
}

// A name comes from another machine and stands on the screen and in the names of files.
static void name_set(char out[40], const char *s)
{
	int k = 0;
	for (; *s && k < 32; s++)
		if ((u8)*s >= 32 && *s != 127 && *s != '/' && *s != '(' && *s != ')')
			out[k++] = *s;
	if (*s)  // It was cut, perhaps in the middle of a letter.
		while (k && (u8)out[k - 1] >= 0x80)
			k--;
	out[k] = 0;
	if (!k)
		strlcpy(out, "sense", 40);
}

static void ip_text(char out[16], u32 a) { fmt(out, 16, "%u.%u.%u.%u", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255); }

static int ip_read(const char *s, u32 *ip)
{
	u32 a = 0;
	for (int i = 0; i < 4; i++) {
		u32 n = 0;
		int k = 0;
		for (; *s >= '0' && *s <= '9' && k < 3; s++, k++)
			n = n * 10 + (u32)(*s - '0');
		if (!k || n > 255 || *s++ != (i < 3 ? '.' : 0))
			return 0;
		a = a << 8 | n;
	}
	*ip = a;
	return 1;
}

// Who belongs to this home is in one file, which only "add" and "forget" write. Where each was seen
// last is in a file of its own. So a talk that ends after a machine was forgotten does not bring it back.
static void seen_path(char out[PATH_MAX], const u8 key[32])
{
	char h[33];
	hex(h, key, 16);
	fmt(out, PATH_MAX, DIR_HOME "/seen-%s", h);
}

static void peers_read(void)
{
	char *t = read_file(DIR_HOME "/peers", NULL), file[PATH_MAX];
	npeers = 0;
	for (char *l = t, *e; l && (e = strchr(l, '\n')) && npeers < PEERS; l = e + 1) {
		struct peer *p = &peers[npeers];
		*p = (struct peer){0};
		if (e - l != 64 || !unhex(l, p->key, 32))
			continue;
		seen_path(file, p->key);
		char *seen_at = read_file(file, NULL);
		const char *q = seen_at ? seen_at : "";
		p->ip = (u32)figure(&q), p->last = figure(&q), p->mb = (u32)figure(&q);
		name_set(p->name, q);
		free(seen_at);
		npeers++;
	}
	free(t);
}

static int peers_write(void)
{
	char t[PEERS * 65 + 1];
	int k = 0;
	for (int i = 0; i < npeers; i++)
		hex(t + k, peers[i].key, 32), k += 64, t[k++] = '\n';
	return write_file(DIR_HOME "/peers", t, (u64)k);
}

static struct peer *peer_of(const u8 key[32])
{
	for (int i = 0; i < npeers; i++)
		if (same(peers[i].key, key, 32))
			return &peers[i];
	return NULL;
}

// Asked before each file, so that forgetting a machine holds at once, also in the middle of a talk.
static int still_known(const u8 key[32])
{
	peers_read();
	return peer_of(key) != NULL;
}

static int peer_seen(const u8 key[32], const char *name, u32 ip, u32 mb, u64 last)
{
	char t[128], file[PATH_MAX];
	peers_read();
	const struct peer *p = peer_of(key);
	if (!p)
		return 0;
	int n = fmt(t, sizeof t, "%u %lu %u %s", ip ? ip : p->ip, MAX(p->last, last), name ? mb : p->mb, name ? name : p->name);
	seen_path(file, key);
	return write_file(file, t, (u64)n);
}

static int peer_add(const u8 key[32])
{
	peers_read();
	if (peer_of(key))
		return 0;
	if (npeers == PEERS)
		return E_NOSPC;
	memcpy(peers[npeers++].key, key, 32);
	return peers_write();
}

static int start(void)
{
	u64 n = 0;
	SYS(SYS_MKDIR, DIR_HOME);
	char *k = read_file(DIR_HOME "/key", &n);
	if (k && n == 32) {
		memcpy(secret, k, 32);
	} else {
		struct sz_stat st;
		// An unreadable key is no reason to become somebody else.
		if (k || stat(DIR_HOME "/key", &st) >= 0)
			return E_IO;
		int e = random_bytes(secret, 32);
		if (e < 0 || (e = write_file(DIR_HOME "/key", secret, 32)) < 0)
			return e;
	}
	free(k);
	u8 pub[32];
	pair_public(secret, pub);
	memcpy(&my_id, pub, 8);
	char *s = read_file(DIR_HOME "/name", NULL);
	if (s) {
		name_set(my_name, s);
	} else {
		fmt(my_name, sizeof my_name, "sense-%d", (pub[0] << 8 | pub[1]) % 900 + 100);
	}
	free(s);
	peers_read();
	return 0;
}

static u32 my_ip(void)
{
	struct sz_net n = {0};
	SYS(SYS_NET, &n);
	return n.ip;
}

static u32 my_model(void)
{
	struct sz_info i = {0};
	SYS(SYS_INFO, &i);
	return i.model_mb;
}

// ---- The line ----

static int get(int fd, u8 *b, u32 n, int ms)
{
	u64 end = now_us() + (u64)ms * 1000;
	while (n) {
		i64 left = (i64)(end - now_us()) / 1000;
		if (left <= 0)
			return E_TIMEOUT;
		i64 k = read_wait(fd, b, n, (int)left);
		if (k <= 0)
			return k ? (int)k : E_PIPE;
		b += k, n -= (u32)k;
	}
	return 0;
}

static int put(int fd, const u8 *b, u32 n)
{
	i64 k = write(fd, b, n);
	return k == n ? 0 : k < 0 ? (int)k : E_PIPE;
}

static int say(struct line *l, const void *d, u32 n)
{
	static u8 b[TALK_MAX + TALK_MORE];
	return put(l->fd, b, talk_seal(&l->out, d, n, b));
}

// The size of the message, or an error. The buffer has room for TALK_MAX + 16 and a zero.
static int hear(struct line *l, u8 *b, int ms)
{
	u8 head[18];
	int e = get(l->fd, head, 18, ms);
	if (e)
		return e;
	int n = talk_length(&l->in, head);
	if (n < 0)
		return E_PERM;
	if ((e = get(l->fd, b, (u32)n, WAIT_MS)))
		return e;
	if ((n = talk_open(&l->in, b, (u32)n)) < 0)
		return E_PERM;
	b[n] = 0;
	return n;
}

static u8 message[TALK_MAX + 17];

static int say_blob(struct line *l, const u8 *d, u32 n)
{
	int e = say(l, &n, 4);
	for (u32 at = 0; !e && at < n; at += TALK_MAX)
		e = say(l, d + at, MIN(n - at, TALK_MAX));
	return e;
}

static u8 *hear_blob(struct line *l, u32 *size, int *err)
{
	u32 n = 0;
	*err = hear(l, message, WAIT_MS);
	if (*err == 4)
		memcpy(&n, message, 4);
	if (*err != 4 || n > BLOB_MAX) {
		*err = *err < 0 ? *err : E_INVAL;
		return NULL;
	}
	u8 *b = malloc((u64)n + TALK_MAX + 17);
	if (!b) {
		*err = E_NOMEM;
		return NULL;
	}
	for (u32 at = 0; at < n;) {
		int k = hear(l, b + at, WAIT_MS);
		if (k <= 0 || (u32)k > n - at) {
			free(b);
			*err = k < 0 ? k : E_INVAL;
			return NULL;
		}
		at += (u32)k;
	}
	b[n] = 0, *size = n, *err = 0;
	return b;
}

static int hello(struct line *l, char kind)
{
	u8 b[64];
	u32 ip = my_ip(), mb = my_model();
	b[0] = (u8)kind;
	memcpy(b + 1, &ip, 4), memcpy(b + 5, &mb, 4);
	strlcpy((char *)b + 9, my_name, 40);
	return say(l, b, 9 + (u32)strlen(my_name));
}

static int hear_hello(struct line *l, char kind, int ms)
{
	int n = hear(l, message, ms);
	if (n < 0)
		return n;
	if (n < 9 || message[0] != kind)
		return E_REFUSED;
	memcpy(&l->ip, message + 1, 4), memcpy(&l->mb, message + 5, 4);
	name_set(l->name, (char *)message + 9);
	return 0;
}

// The five messages of the meeting.
static int meet(struct line *l, int caller)
{
	u8 chance[64], b[PAIR_MAX];
	int e = random_bytes(chance, 64);
	if (e < 0)
		return e;
	pair_begin(&l->pair, caller, secret, chance);
	for (int t; (t = pair_turn(&l->pair)) >= 0;) {
		u32 n = (u32)pair_length(&l->pair);
		if (t)
			pair_say(&l->pair, b), e = put(l->fd, b, n);
		else if (!(e = get(l->fd, b, n, 5000)) && !pair_hear(&l->pair, b))
			e = E_PERM;
		if (e)
			return e;
	}
	talk_begin(&l->pair, &l->out, &l->in);
	return 0;
}

// ---- The files ----

// The whole file, or NULL with the reason. A file that is not there is no mistake: E_NOENT.
static u8 *file_get(const char *path, u32 *size, int *err)
{
	int fd = open(path, O_READ);
	if (fd < 0) {
		*err = fd;
		return NULL;
	}
	i64 n = SYS(SYS_POLL, fd);
	u8 *b = n < 0 || n > BLOB_MAX ? NULL : malloc((u64)n + 1);
	*err = n < 0 ? (int)n : n > BLOB_MAX ? E_NOSPC : b ? 0 : E_NOMEM;
	for (i64 at = 0; !*err && at < n;) {
		i64 k = read(fd, b + at, (u64)(n - at));
		if (k <= 0)
			*err = k ? (int)k : E_IO;
		at += k;
	}
	close(fd);
	if (*err) {
		free(b);
		return NULL;
	}
	*size = (u32)n;
	return b;
}

static int hash_now(const char *path, u8 h[32])
{
	int e;
	u32 n;
	u8 *b = file_get(path, &n, &e);
	memset(h, 0, 32);
	if (b)
		sha(256, b, n, h), free(b);
	return e == E_NOENT ? 0 : e;
}

// Puts a file in the place of what the list has, or deletes it. When somebody changed it since, it stays.
static int file_put(const char *path, const struct sync_file *was, int there, const u8 *b, u32 n)
{
	static const u8 none[32];
	u8 h[32];
	char dir[PATH_MAX];
	int e = hash_now(path, h);
	if (e)
		return e;
	if (memcmp(h, was ? was->hash : none, 32))
		return E_EXIST;
	if (!there)
		return sync_there(was) ? (int)SYS(SYS_REMOVE, path) : 0;
	strlcpy(dir, path, sizeof dir);
	for (char *p = dir + sizeof DOCS; (p = strchr(p, '/')); *p++ = '/')
		*p = 0, SYS(SYS_MKDIR, dir);
	return write_file(path, b, n);
}

// What was read once is not read again while the file stays as it is.
static struct seen { char path[PATH_MAX]; u64 size, mtime; u32 versions, used; u8 hash[32]; } *seen;
static struct sync_list files, mine, theirs;  // What is there, the list of it, and that of the other.
static u64 marks;

static int list_dir(const char *dir, int depth, int hashes)
{
	struct sz_stat st;
	i64 e;
	for (int i = 0; (e = SYS(SYS_LIST, dir, i, &st)) >= 0; i++) {
		char path[PATH_MAX];
		if (strlen(dir) + strlen(st.name) + 2 > PATH_MAX)
			continue;
		fmt(path, sizeof path, "%s/%s", dir, st.name);
		if (st.kind == KIND_DIR) {
			int d = depth > 12 ? E_NOSPC : list_dir(path, depth + 1, hashes);
			if (d)
				return d;
			continue;
		}
		if (st.kind != KIND_FILE || !sync_path(path))
			continue;
		for (const char *p = path; *p; p++)
			marks = (marks ^ (u8)*p) * 1099511628211u;
		marks = (marks ^ st.size ^ st.mtime << 20 ^ (u64)st.versions << 50) * 1099511628211u;
		if (!hashes)
			continue;
		if (files.n == SYNC_FILES)  // A list that is cut would look as if files were deleted.
			return E_NOSPC;
		struct sync_file *f = &files.f[files.n++];
		memset(f, 0, sizeof *f);
		strlcpy(f->path, path, sizeof f->path);
		f->mtime = st.mtime;
		u64 h = 5381;
		for (const char *p = path; *p; p++)
			h = h * 33 + (u8)*p;
		struct seen *s = &seen[h % SYNC_FILES];
		if (!s->used || strcmp(s->path, path) || s->size != st.size || s->mtime != st.mtime || s->versions != st.versions) {
			int k = hash_now(path, f->hash);
			if (k)
				return k;
			*s = (struct seen){.size = st.size, .mtime = st.mtime, .versions = st.versions, .used = 1};
			strlcpy(s->path, path, sizeof s->path), memcpy(s->hash, f->hash, 32);
		}
		memcpy(f->hash, s->hash, 32);
	}
	return e == E_NOENT ? 0 : (int)e;
}

static int room(void)
{
	struct sync_list *l[] = {&files, &mine, &theirs};
	for (int i = 0; i < LEN(l); i++)
		if (!l[i]->f && !(l[i]->f = malloc(SYNC_FILES * sizeof *l[i]->f)))
			return E_NOMEM;
	if (!seen && (seen = malloc(SYNC_FILES * sizeof *seen)))
		memset(seen, 0, SYNC_FILES * sizeof *seen);
	return seen ? 0 : E_NOMEM;
}

// Changes when any document does.
static u64 documents_mark(void)
{
	marks = 14695981039346656037u;
	return list_dir(DOCS, 0, 0) ? 0 : marks;
}

#define FILE_LIST DIR_HOME "/list"

static int list_save(void)
{
	u32 n;
	char *t = sync_write(&mine, &n);
	int e = t ? write_file(FILE_LIST, t, n) : E_NOMEM;
	free(t);
	return e < 0 ? e : 0;
}

// The list of this machine, as the files are now.
static int list_mine(void)
{
	struct sz_stat st;
	u64 n = 0;
	int e = room();
	if (e || (e = stat(DOCS, &st)) < 0)  // Without the folder every file would look deleted.
		return e;
	files.n = 0;
	if ((e = list_dir(DOCS, 0, 1)))
		return e;
	sync_sort(&files);
	char *old = read_file(FILE_LIST, &n);
	if (!old || !sync_read(&mine, SYNC_FILES, old, n))
		mine.n = 0;  // Nothing is lost by that: two files that differ are both kept.
	free(old);
	return sync_update(&mine, &files, my_id, unix_now()) ? list_save() : E_NOSPC;
}

// ---- The one that is asked ----

// The line of an order, and what the list has under this path. NULL when it is not wanted here.
static struct sync_file *line_of(const char *text, int n, struct sync_file *f, const struct sync_file **was)
{
	struct sync_list one = {f, 0};
	if (!sync_read(&one, 1, text, (u64)n) || one.n != 1)
		return NULL;
	*was = sync_find(&mine, f->path);
	return sync_covers(f, *was) ? f : NULL;
}

static int note(const struct sync_file *f)
{
	struct sync_file *to = sync_add(&mine, f->path);
	if (to)
		*to = *f;
	return to ? 0 : E_NOSPC;
}

static int orders(struct line *l)
{
	static struct sync_file f;
	const struct sync_file *was;
	int e = 0, n, listed = 0;
	while (!e && (n = hear(l, message, WAIT_MS)) > 0) {
		u8 *b = NULL, h[32];
		u32 size = 0;
		int bad = 0;
		const char what = (char)message[0], *rest = (char *)message + 1;
		if (what == 'Q')
			return 0;
		if (!still_known(l->pair.theirs + 32))
			return E_PERM;
		if (what == 'L') {
			if ((e = list_mine()))
				break;
			listed = 1;
			b = (u8 *)sync_write(&mine, &size);
			e = b ? say_blob(l, b, size) : E_NOMEM;
		} else if (what == 'G' && sync_path(rest)) {
			b = file_get(rest, &size, &bad);
			e = say(l, b ? "y" : "n", 1);
			if (b && !e)
				e = say_blob(l, b, size);
		} else if (what == 'P' && listed) {
			struct sync_file *to = line_of(rest, n - 1, &f, &was);
			if (!(b = hear_blob(l, &size, &e)))
				break;
			sha(256, b, size, h);
			bad = !to || memcmp(h, f.hash, 32) || file_put(f.path, was, 1, b, size) < 0 || note(&f);
			e = say(l, bad ? "n" : "y", 1);
		} else if (what == 'E' && listed) {
			bad = !line_of(rest, n - 1, &f, &was) || (was ? memcmp(was->hash, f.hash, 32) != 0 : sync_there(&f));
			if (bad && was && !sync_there(&f) && sync_covers(&f, was))
				bad = file_put(f.path, was, 0, NULL, 0) < 0;
			if (!bad)
				bad = note(&f);
			e = say(l, bad ? "n" : "y", 1);
		} else {
			e = E_INVAL;
		}
		free(b);
	}
	return e ? e : n;
}

static int serve(struct line *l)
{
	int e = room();
	mine.n = 0;
	if (!e) {
		e = orders(l);
		if (mine.n)  // Also when it broke off: what came is there.
			list_save();
	}
	return e;
}

// ---- The one that asks ----

static int yes(struct line *l)
{
	int n = hear(l, message, WAIT_MS);
	return n < 0 ? n : n == 1 && message[0] == 'y';
}

static u8 *fetch(struct line *l, const char *path, u32 *size, int *err)
{
	u8 b[1 + PATH_MAX] = "G";
	strlcpy((char *)b + 1, path, PATH_MAX);
	*err = say(l, b, 1 + (u32)strlen(path));
	int y = *err ? *err : yes(l);
	if (y <= 0) {
		*err = y;
		return NULL;
	}
	return hear_blob(l, size, err);
}

// 1: the other side has it now, 0: it did not want it, or an error of the line. Without a file it is only the line.
static int give(struct line *l, const struct sync_file *f, const u8 *b, u32 n)
{
	static char o[SYNC_LINE + 1];
	o[0] = b ? 'P' : 'E';
	int e = say(l, o, 1 + (u32)sync_line(f, o + 1));
	if (!e && b)
		e = say_blob(l, b, n);
	return e ? e : yes(l);
}

// The file that has to step aside gets a name of its own, on both machines.
static int keep_beside(struct line *l, const char *path, const char *from, const u8 *b, u32 n)
{
	static struct sync_file f;
	int i = 1;
	do
		sync_other_name(f.path, path, from, i++);
	while ((sync_find(&mine, f.path) || sync_find(&theirs, f.path)) && i < 1000);
	memset(f.seen, 0, sizeof f.seen);
	sha(256, b, n, f.hash), f.mtime = unix_now(), sync_touch(&f, my_id, f.mtime);
	if (file_put(f.path, NULL, 1, b, n) < 0 || note(&f))
		return 0;
	int y = give(l, &f, b, n);
	struct sync_file *t = y > 0 ? sync_add(&theirs, f.path) : NULL;
	if (t)
		*t = f;
	return y;
}

// One file that differs. 1: done, 0: not this time, or an error of the line.
static int settle(struct line *l, const struct sync_file *m, const struct sync_file *t, int what, const struct sync_file *out)
{
	const char *path = out->path;
	u8 *ours = NULL, *other = NULL, h[32];
	u32 on = 0, tn = 0;
	int e = 0, y = 0, here = what == SYNC_THEIRS || what == SYNC_THEIRS_WIN, both = what == SYNC_MINE_WINS || what == SYNC_THEIRS_WIN;
	if ((both || what == SYNC_MINE) && sync_there(m)) {
		if (!(ours = file_get(path, &on, &e)))
			return 0;
		sha(256, ours, on, h);
		if (memcmp(h, m->hash, 32))  // It is being written just now.
			goto end;
	}
	if ((both || here) && sync_there(t)) {
		if (!(other = fetch(l, path, &tn, &e))) {
			y = e;
			goto end;
		}
		sha(256, other, tn, h);
		if (memcmp(h, t->hash, 32))
			goto end;
	}
	y = !both ? 1 : what == SYNC_MINE_WINS ? keep_beside(l, path, l->name, other, tn) : keep_beside(l, path, my_name, ours, on);
	if (y > 0 && here)
		y = file_put(path, sync_find(&mine, path), sync_there(out), other, tn) >= 0;
	if (y > 0 && here)
		y = !note(out);
	// The other side has to know when more is in the file now than it had.
	if (y > 0 && !(here && sync_covers(t, out)))
		y = give(l, out, here || what == SYNC_JOIN ? NULL : ours, on);
	if (y > 0 && !here)
		y = !note(out);
end:
	free(ours), free(other);
	return y;
}

struct result { int changed, left; };

static int bring_together(struct line *l, struct result *r)
{
	static struct sync_file m, o, out;  // The list moves while files are added to it.
	static char path[PATH_MAX];
	u32 n;
	*r = (struct result){0};
	int e = list_mine();
	if (e || (e = say(l, "L", 1)))
		return e;
	u8 *b = hear_blob(l, &n, &e);
	if (!b)
		return e;
	e = sync_read(&theirs, SYNC_FILES, (char *)b, n) ? 0 : E_INVAL;
	free(b);
	if (e)
		return e;
	// Both lists are in order, and what is added here gets into both.
	for (path[0] = 0;;) {
		const struct sync_file *a = NULL, *t = NULL;
		for (int i = 0; i < mine.n && !a; i++)
			a = strcmp(mine.f[i].path, path) > 0 ? &mine.f[i] : NULL;
		for (int i = 0; i < theirs.n && !t; i++)
			t = strcmp(theirs.f[i].path, path) > 0 ? &theirs.f[i] : NULL;
		if (!a && !t)
			break;
		int d = !a ? 1 : !t ? -1 : strcmp(a->path, t->path);
		a = d <= 0 ? a : NULL, t = d >= 0 ? t : NULL;
		strlcpy(path, a ? a->path : t->path, sizeof path);
		if (a)
			m = *a;
		if (t)
			o = *t;
		int what = sync_what(a ? &m : NULL, t ? &o : NULL, my_id, unix_now(), &out);
		if (what == SYNC_SAME)
			continue;
		int y = !still_known(l->pair.theirs + 32) ? E_PERM : what < 0 ? 0 : settle(l, a ? &m : NULL, t ? &o : NULL, what, &out);
		if (y < 0) {
			list_save();
			return y;
		}
		r->changed += y && what != SYNC_JOIN, r->left += !y;
	}
	e = list_save();
	return e ? e : say(l, "Q", 1);
}

// ---- Calling and waiting ----

static int call(const struct peer *to, struct result *r)
{
	static struct line l;
	const struct peer copy = *to, *p = &copy;  // The list is read again on the way.
	int e = E_REFUSED;
	u8 chance = 0;
	*r = (struct result){0};
	// The other one is not listening for a moment after each talk.
	for (int i = 0; i < 4 && (e == E_REFUSED || e == E_RESET); i++) {
		if (i)
			random_bytes(&chance, 1), sleep_ms(200 + chance * 3);
		e = (int)SYS(SYS_CONNECT, NET_TCP, p->ip, PORT_TALK, 3000);
	}
	if (e < 0)
		return e;
	l = (struct line){.fd = e};
	if (!(e = meet(&l, 1)) && (!same(l.pair.theirs + 32, p->key, 32) || !still_known(p->key)))
		e = E_PERM;  // Another machine has this address now, or it was forgotten.
	if (!e && !(e = hello(&l, 'H')) && !(e = hear_hello(&l, 'H', WAIT_MS)) && !(e = bring_together(&l, r)))
		e = peer_seen(l.pair.theirs + 32, l.name, 0, l.mb, unix_now());
	close(l.fd);
	return e;
}

static int answer(int ms)
{
	static struct line l;
	int e = (int)SYS(SYS_ANSWER, PORT_TALK, ms);
	if (e < 0)
		return e;
	l = (struct line){.fd = e};
	if (!(e = meet(&l, 0)))
		e = still_known(l.pair.theirs + 32) ? 0 : E_PERM;
	if (!e && !(e = hear_hello(&l, 'H', WAIT_MS)) && !(e = hello(&l, 'H')) && !(e = serve(&l)))
		e = peer_seen(l.pair.theirs + 32, l.name, l.ip, l.mb, unix_now());
	close(l.fd);
	return 0;
}

// ---- A question to another machine ----

// Carries what comes from one side to the other, until one of them ends it. An empty message says that
// this side is still there: a machine that lost its power says nothing at all.
static int carry(struct line *l, int from, int to)
{
	static u8 b[4096], wait[TALK_MAX];
	u64 heard = now_us(), said = heard, moved = heard, asked = heard;
	int nwait = 0, at = 0;
	for (;;) {
		u64 t = now_us();
		i64 k = SYS(SYS_POLL, from, 0);
		if (k < 0)
			return 0;
		if (k > 0) {
			if ((k = read(from, b, MIN((u64)k, sizeof b))) <= 0 || say(l, b, (u32)k))
				return 0;
			said = moved = t;
		} else if (t - said > 5000000) {
			if (say(l, b, 0))
				return 0;
			said = t;
		}
		if (t - asked > 2000000) {
			if (!still_known(l->pair.theirs + 32))
				return 0;
			asked = t;
		}
		if (at < nwait) {  // The model listens to somebody else. The rest waits here, and nothing waits in a write.
			i64 full = SYS(SYS_POLL, to, 0);
			if (full < 0)
				return 0;
			u64 n = MIN((u64)(8192 - full), (u64)(nwait - at));
			if (n && write(to, wait + at, n) != (i64)n)
				return 0;
			at += (int)n, heard = moved = t;
			if (!n)
				sleep_ms(10);
			continue;
		}
		k = SYS(SYS_POLL, l->fd, t - moved < 20000000 ? 10 : 100);
		if (k < 0 || t - heard > 20000000)
			return 0;
		if (!k)
			continue;
		if ((nwait = hear(l, message, WAIT_MS)) < 0)
			return 0;
		memcpy(wait, message, (u64)nwait), at = 0, heard = now_us();
	}
}

// For one program that wants to ask: finds the machine with the largest model that answers.
static int think(void)
{
	static struct line l;
	int fd[2], tried[PEERS] = {0};
	if (SYS(SYS_SERVE, fd, 1000) < 0)
		return 1;
	for (;;) {
		int best = -1;
		for (int i = 0; i < npeers; i++)
			if (!tried[i] && peers[i].mb && (best < 0 || peers[i].mb > peers[best].mb))
				best = i;
		if (best < 0)
			return 1;  // The pipes close, and the program says that the model stopped.
		tried[best] = 1;
		struct peer p = peers[best];
		int e = (int)SYS(SYS_CONNECT, NET_TCP, p.ip, PORT_MIND, 3000);
		if (e < 0)
			continue;
		l = (struct line){.fd = e};
		if (!meet(&l, 1) && same(l.pair.theirs + 32, p.key, 32) && !hello(&l, 'M') && !hear_hello(&l, 'M', WAIT_MS))
			return carry(&l, fd[0], fd[1]);
		close(l.fd);
	}
}

static int mind_line(void)
{
	static struct line l;
	int fd[2];
	l.fd = 0;
	if (meet(&l, 0) || !still_known(l.pair.theirs + 32) || hear_hello(&l, 'M', WAIT_MS) || SYS(SYS_DIAL, fd) < 0 || hello(&l, 'M'))
		return 1;
	return carry(&l, fd[1], fd[0]);
}

static int mind(void)
{
	int line[6] = {0};
	for (;;) {
		int free_ = -1;
		for (int i = 0; i < LEN(line); i++) {
			if (line[i] && SYS(SYS_WAIT, line[i], 0) != E_AGAIN)
				line[i] = 0;
			if (!line[i])
				free_ = i;
		}
		peers_read();
		if (!npeers)
			return 0;
		if (free_ < 0) {
			sleep_ms(300);
			continue;
		}
		int fd = (int)SYS(SYS_ANSWER, PORT_MIND, 5000);
		if (fd == E_EXIST || fd == E_PERM)
			return 0;
		if (fd < 0 && fd != E_TIMEOUT)
			sleep_ms(2000);
		if (fd < 0)
			continue;
		int p = spawn("/programs/home", (const char *[]){"home", "line", NULL}, (int[]){fd, -1, -1}, 0);
		line[free_] = p > 0 ? p : 0;
		close(fd);
	}
}

// The strongest of the others that was there a moment ago.
static const struct peer *strongest(void)
{
	const struct peer *best = NULL;
	u64 now = unix_now();
	for (int i = 0; i < npeers; i++)
		if (peers[i].mb && now - MIN(now, peers[i].last) < 150 && (!best || peers[i].mb > best->mb))
			best = &peers[i];
	return best;
}

static int stay(void)
{
	int listener = 0;
	u64 last = 0, at = 0;
	int missed = 0;
	u8 r = 0;
	for (;;) {
		peers_read();
		const struct peer *best = strongest();
		if (!my_model())
			SYS(SYS_SERVE, 0, best ? best->mb : 0);
		else if (npeers && (!listener || SYS(SYS_WAIT, listener, 0) != E_AGAIN))
			listener = spawn("/programs/home", (const char *[]){"home", "mind", NULL}, (int[]){-1, -1, -1}, 0);
		if (!npeers)
			return 0;
		int e = answer(3000);
		if (e == E_EXIST || e == E_PERM)  // Somebody does it already, or it is not allowed.
			return 0;
		if (e < 0 && e != E_TIMEOUT)
			sleep_ms(3000);
		u64 m = documents_mark();
		if (!my_ip() || (m == last && now_us() < at))
			continue;
		last = m;
		random_bytes(&r, 1);  // Two that call each other at the same time would miss each other every time.
		int away = 0;
		for (int i = 0; i < npeers; i++) {
			struct result got;
			u8 key[32];
			memcpy(key, peers[i].key, 32);
			away |= call(&peers[i], &got) < 0 || got.left;
			if (i >= npeers || !same(key, peers[i].key, 32))
				break;  // The list has changed.
		}
		// Soon again when somebody was busy, and less and less often when somebody is off.
		missed = away ? MIN(missed + 1, 5) : 0;
		at = now_us() + (u64)(missed ? (2 << missed) + r % 4 : 40 + r % 40) * 1000000;
	}
}

static void start_stay(void) { spawn("/programs/home", (const char *[]){"home", "stay", NULL}, (int[]){-1, -1, -1}, SPAWN_DETACH); }

// ---- The commands ----

static int report(const struct result *r, const char *name)
{
	if (raw)
		print("T%d %s\n", r->changed, name);
	else
		print(r->changed ? L("%s ile eşitlendi, %d dosya değişti\n") : L("%s ile zaten aynı\n"), name, r->changed);
	if (r->left && !raw)
		print(L("%d dosya bu kez kaldı, birazdan yine denenecek\n"), r->left);
	return 0;
}

static int gone(const char *why)
{
	if (raw)
		print("F%s\n", why);
	else
		eprint("%s\n", why);
	return 1;
}

static int add(const char *to)
{
	static struct line l;
	char a[16], w[16];
	u32 ip = 0;
	int fd, e;
	if (to && !ip_read(to, &ip))
		return gone(L("Adres 192.168.1.20 gibi dört sayıdır"));
	if (to && ip == my_ip())
		return gone(L("Bu, bu bilgisayarın kendi adresi"));
	for (int i = 0; i < 50 && !my_ip(); i++)
		sleep_ms(100);
	if (!my_ip())
		return gone(L("Ağ bağlantısı yok"));
	ip_text(a, my_ip());
	if (raw)
		print("W%s\n", a);
	else if (!to)
		print(L("Bu bilgisayarın adresi %s. Öbür bilgisayarda yaz: home add %s\n"), a, a);
	if (!to) {
		fd = (int)SYS(SYS_ANSWER, PORT_PAIR, PAIR_MS);
	} else {
		u64 end = now_us() + 20000000;
		do
			if ((fd = (int)SYS(SYS_CONNECT, NET_TCP, ip, PORT_PAIR, 3000)) < 0)
				sleep_ms(500);
		while (fd < 0 && fd != E_PERM && now_us() < end);
	}
	if (fd == E_PERM)
		return gone(L("Bu adres ev ağında değil"));
	if (fd < 0)
		return gone(to ? L("Orada bekleyen bir bilgisayar yok. Önce orada home add yaz") : L("Kimse bağlanmadı"));
	l = (struct line){.fd = fd};
	if ((e = meet(&l, !!to))) {
		close(fd);
		return gone(L("Bilgisayarlar anlaşamadı"));
	}
	if (raw)
		print("C%s\n", l.pair.code);
	else
		print(L("İki ekranda da %c%c%c %c%c%c yazıyor mu? (evet/hayır) "), l.pair.code[0], l.pair.code[1], l.pair.code[2], l.pair.code[3], l.pair.code[4], l.pair.code[5]);
	int k = 0;
	char ch = 0;
	u64 end = now_us() + PAIR_MS * 1000ull;
	while (now_us() < end && read_wait(0, &ch, 1, 1000) != 0 && ch != '\n' && ch != '\r')
		if (ch && k < LEN(w) - 1)
			w[k++] = ch, ch = 0;
	w[k] = 0;
	int ok = !strcmp(w, "y") || !strcmp(w, "yes") || !strcmp(w, "evet") || !strcmp(w, "e");
	if (!ok) {
		say(&l, "N", 1), close(fd);
		return gone(L("Eklenmedi"));
	}
	if (!raw)
		print("%s\n", L("Öbür ekrandaki cevap bekleniyor"));
	if ((e = hello(&l, 'Y')) || (e = hear_hello(&l, 'Y', PAIR_MS))) {
		close(fd);
		return gone(L("Öbür bilgisayar kabul etmedi"));
	}
	if ((e = peer_add(l.pair.theirs + 32)) < 0 || (e = peer_seen(l.pair.theirs + 32, l.name, to ? ip : l.ip, l.mb, 0)) < 0) {
		close(fd);
		return gone(error_text(e));
	}
	struct result r = {0};
	e = to ? bring_together(&l, &r) : serve(&l);
	close(fd);
	if (!e)
		peer_seen(l.pair.theirs + 32, NULL, 0, 0, unix_now());
	start_stay();
	if (e)
		return gone(L("Tanıştılar, ama dosyalar henüz eşitlenemedi. Birazdan yine denenecek"));
	return to ? report(&r, l.name) : (print(raw ? "T0 %s\n" : L("%s eklendi, belgeler iki bilgisayarda da aynı\n"), l.name), 0);
}

static int show(void)
{
	char a[16];
	u64 now = unix_now();
	if (!raw) {
		ip_text(a, my_ip());
		print(L("Bu bilgisayar %s, adresi %s\n"), my_name, a);
		if (!npeers)
			print("%s\n", L("Başka bilgisayar yok. Eklemek için: home add"));
	}
	for (int i = 0; i < npeers; i++) {
		u64 s = peers[i].last ? now - MIN(now, peers[i].last) : 0;
		if (raw)
			print("P%lu %s\n", peers[i].last ? s + 1 : 0, peers[i].name);
		else if (!peers[i].last)
			print(L("%s  henüz eşitlenmedi\n"), peers[i].name);
		else if (s < 120)
			print(L("%s  şimdi eşitlendi\n"), peers[i].name);
		else if (s < 7200)
			print(L("%s  %d dakika önce eşitlendi\n"), peers[i].name, (int)(s / 60));
		else
			print(L("%s  %d saat önce eşitlendi\n"), peers[i].name, (int)(s / 3600));
	}
	if (!raw && !my_model() && strongest())
		print(L("Sorular %s bilgisayarına gidiyor\n"), strongest()->name);
	return 0;
}

int main(int c, char **v)
{
	if (c > 1 && !strcmp(v[c - 1], "--raw"))
		raw = 1, c--;
	const char *w = c > 1 ? v[1] : "", *x = c > 2 ? v[2] : NULL;
	int e = start(), bad = 0;
	if (e < 0)
		return fail("home", e);
	if (!w[0])
		return show();
	if (!strcmp(w, "add") && c <= 3)
		return add(x);
	if (!strcmp(w, "stay"))
		return stay();
	if (!strcmp(w, "think"))
		return think();
	if (!strcmp(w, "mind"))
		return mind();
	if (!strcmp(w, "line"))
		return mind_line();
	if (!strcmp(w, "sync")) {
		if (!npeers)
			return gone(L("Başka bilgisayar yok. Eklemek için: home add"));
		for (int i = 0; i < npeers; i++) {
			struct result r;
			char name[40];
			strlcpy(name, peers[i].name, sizeof name);
			if ((e = call(&peers[i], &r)) < 0)
				bad = fail(name, e);
			else
				report(&r, name);
		}
		return bad;
	}
	if (!strcmp(w, "name") && c == 3) {
		name_set(my_name, x);
		return (e = write_file(DIR_HOME "/name", my_name, strlen(my_name))) < 0 ? fail("home", e) : 0;
	}
	if (!strcmp(w, "forget") && c == 3) {
		for (int i = 0; i < npeers; i++)
			if (!strcmp(peers[i].name, x)) {
				char file[PATH_MAX];
				seen_path(file, peers[i].key);
				peers[i] = peers[--npeers];
				e = peers_write(), SYS(SYS_REMOVE, file);
				return e < 0 ? fail("home", e) : 0;
			}
		return fail(x, E_NOENT);
	}
	return fail("home [add ADRES | sync | name AD | forget AD]", E_INVAL);
}
