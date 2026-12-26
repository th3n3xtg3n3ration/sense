// The file system. The disk holds a log: every change is added to its end as
// one record, and nothing is changed in place. So a power cut loses at most the
// change being written, and the older versions of a file stay readable.
//
// The disk is split into two halves. When one is full, what is still needed is
// copied to the other, and the superblock then names that one.
#include "kernel.h"

#define SUPER_MAGIC 0x31534653495A4553ull  // "SEZISFS1"
#define REC_MAGIC 0x43455253u
#define LOG_START 8
#define KEEP 5  // Versions of a file that survive a cleaning.

struct super { u64 magic, epoch; u32 half, crc; u8 pad[488]; };
struct record {
	u32 magic, kind;
	u64 epoch, seq, size, mtime;
	char path[PATH_MAX], from[PATH_MAX];
	u32 data_crc, crc;
	u8 pad[208];
};
_Static_assert(sizeof(struct super) == 512, "a superblock is one sector");
_Static_assert(sizeof(struct record) == 512, "a record header is one sector");

static struct node **nodes;
static int nnodes, cap;
static u64 half_len, base, head, epoch, seq;
static int mounted;

static u64 sectors_of(u64 bytes) { return (bytes + 511) / 512; }

static struct node *find(const char *path)
{
	for (int i = 0; i < nnodes; i++)
		if (!strcmp(nodes[i]->path, path))
			return nodes[i];
	return NULL;
}

static struct node *find_or_add(const char *path)
{
	struct node *n = find(path);
	if (n)
		return n;
	if (nnodes == cap) {
		int c = cap ? cap * 2 : 64;
		struct node **a = kmalloc((u64)c * sizeof *a);
		if (!a)
			return NULL;
		memcpy(a, nodes, (u64)nnodes * sizeof *a);
		kfree(nodes);
		nodes = a, cap = c;
	}
	n = kmalloc(sizeof *n);
	if (!n)
		return NULL;
	strlcpy(n->path, path, PATH_MAX);
	return nodes[nnodes++] = n;
}

static int alive(const struct node *n) { return n && n->head && n->head->kind != KIND_DEL; }

static int under(const char *path, const char *dir)
{
	u64 n = strlen(dir);
	return !strncmp(path, dir, n) && path[n] == '/';
}

static int push(const char *path, u32 kind, u64 s, u64 size, u64 mtime, u64 sector)
{
	struct node *n = find_or_add(path);
	struct version *v = n ? kmalloc(sizeof *v) : NULL;
	if (!v)
		return E_NOMEM;
	*v = (struct version){n->head, s, size, mtime, sector, kind};
	n->head = v;
	return 0;
}

// A move changes only names: the new name points to the data of the old one.
static int apply_move(const char *from, const char *to, u64 s, u64 mtime)
{
	int count = nnodes;
	u64 n = strlen(from);
	for (int i = 0; i < count; i++) {
		struct node *o = nodes[i];
		if (!alive(o) || (strcmp(o->path, from) && !under(o->path, from)))
			continue;
		char path[PATH_MAX * 2];
		strlcpy(path, to, PATH_MAX);
		strlcpy(path + strlen(path), o->path + n, PATH_MAX);
		struct version v = *o->head;
		int r = push(path, v.kind, s, v.size, mtime, v.sector);
		if (!r)
			r = push(o->path, KIND_DEL, s, 0, mtime, 0);
		if (r)
			return r;
	}
	return 0;
}

#define KIND_MOVE 100

static int apply(const struct record *r, u64 sector)
{
	if (r->kind == KIND_MOVE)
		return apply_move(r->from, r->path, r->seq, r->mtime);
	return push(r->path, r->kind, r->seq, r->size, r->mtime, sector);
}

static u32 crc_of(struct record *r)
{
	u32 old = r->crc;
	r->crc = 0;
	u32 c = crc32(0, r, sizeof *r);
	r->crc = old;
	return c;
}

// The data is on the disk before the header that makes it count.
static int append_raw(struct record *r, const void *data, u64 at_base, u64 *at)
{
	u64 n = sectors_of(r->size), pos = at_base + *at;
	if (*at + 1 + n > half_len)
		return E_NOSPC;
	r->data_crc = crc32(0, data, r->size);
	r->crc = crc_of(r);
	if (n) {
		u8 *b = kmalloc(n * 512);
		if (!b)
			return E_NOMEM;
		memcpy(b, data, r->size);
		int e = disk_rw(pos + 1, b, (u32)n, 1);
		kfree(b);
		if (e || disk_flush())
			return E_IO;
	}
	if (disk_rw(pos, r, 1, 1) || disk_flush())
		return E_IO;
	*at += 1 + n;
	return 0;
}

static int write_super(u64 ep, u32 half)
{
	static struct super s;
	memset(&s, 0, sizeof s);
	s.magic = SUPER_MAGIC, s.epoch = ep, s.half = half;
	s.crc = crc32(0, &s, sizeof s);
	return disk_rw(ep & 1, &s, 1, 1) || disk_flush() ? E_IO : 0;
}

static int load(u64 sector, u64 size, void **out)
{
	u8 *b = kmalloc(MAX(sectors_of(size) * 512, 512));
	if (!b)
		return E_NOMEM;
	if (size && disk_rw(sector, b, (u32)sectors_of(size), 0)) {
		kfree(b);
		return E_IO;
	}
	*out = b;
	return 0;
}

static void drop_index(void)
{
	for (int i = 0; i < nnodes; i++) {
		for (struct version *v = nodes[i]->head, *o; v; v = o) {
			o = v->older;
			kfree(v);
		}
		kfree(nodes[i]);
	}
	nnodes = 0;
}

static int scan(void)
{
	static struct record r;
	for (head = 0, seq = 0; head < half_len;) {
		if (disk_rw(base + head, &r, 1, 0))
			return E_IO;
		if (r.magic != REC_MAGIC || r.epoch != epoch || (head && r.seq != seq + 1) || crc_of(&r) != r.crc)
			break;
		int e = apply(&r, base + head + 1);
		if (e)
			return e;
		seq = r.seq;
		head += 1 + sectors_of(r.size);
	}
	return 0;
}

// Copies the newest `keep` versions of every file to the other half, in the
// order in which they were written.
static int clean(int keep)
{
	u64 other = base == LOG_START ? LOG_START + half_len : LOG_START, at = 0, last = 0;
	u64 s = seq;  // The numbers go on, so an old number never means another version.
	static struct record r;
	for (;;) {
		struct version *bv = NULL;
		for (int i = 0; i < nnodes; i++) {
			if (keep == 1 && !alive(nodes[i]))
				continue;
			int k = 0;
			for (struct version *v = nodes[i]->head; v && k < keep; v = v->older, k++)
				if (v->seq > last && (!bv || v->seq < bv->seq))
					bv = v;
		}
		if (!bv)
			break;
		u64 now = bv->seq;
		// A move gives several names the same number, so all of that number go.
		for (int i = 0; i < nnodes; i++) {
			if (keep == 1 && !alive(nodes[i]))
				continue;
			int k = 0;
			for (struct version *v = nodes[i]->head; v && k < keep; v = v->older, k++) {
				if (v->seq != now)
					continue;
				void *data = NULL;
				int e = load(v->sector, v->size, &data);
				if (e)
					return e;
				memset(&r, 0, sizeof r);
				r.magic = REC_MAGIC, r.kind = v->kind, r.epoch = epoch + 1, r.seq = ++s;
				r.size = v->size, r.mtime = v->mtime;
				strlcpy(r.path, nodes[i]->path, PATH_MAX);
				e = append_raw(&r, data, other, &at);
				kfree(data);
				if (e)
					return e;
			}
		}
		last = now;
	}
	int e = write_super(epoch + 1, other != LOG_START);
	if (e)
		return e;
	epoch++;
	base = other;
	drop_index();
	return scan();
}

static int commit(u32 kind, const char *path, const char *from, const void *data, u64 size)
{
	static struct record r;
	if (!mounted)
		return E_IO;
	u64 need = 1 + sectors_of(size);
	for (int keep = KEEP; head + need > half_len; keep = 1) {
		int e = clean(keep);
		if (e && e != E_NOSPC)
			return e;
		if (head + need > half_len && keep == 1)
			return E_NOSPC;
	}
	memset(&r, 0, sizeof r);
	r.magic = REC_MAGIC, r.kind = kind, r.epoch = epoch, r.seq = seq + 1;
	r.size = size, r.mtime = now_unix();
	strlcpy(r.path, path, PATH_MAX);
	if (from)
		strlcpy(r.from, from, PATH_MAX);
	u64 sector = base + head + 1;
	int e = append_raw(&r, data, base, &head);
	if (e)
		return e;
	seq++;
	return apply(&r, sector);
}

int fs_format(u64 sectors)
{
	static u8 zero[512];
	half_len = (sectors - LOG_START) / 2;
	base = LOG_START, head = 0, seq = 0;
	epoch = now_unix() * 2;  // Never the epoch of a file system that was here before.
	drop_index();
	if (disk_rw(0, zero, 1, 1) || disk_rw(1, zero, 1, 1))
		return E_IO;
	int e = write_super(epoch, 0);
	mounted = !e;
	return e;
}

int fs_mount(u64 sectors)
{
	static struct super s, best;
	mounted = 0;
	if (sectors < 1024)
		return E_IO;
	best.magic = 0, best.epoch = 0;
	for (u64 i = 0; i < 2; i++) {
		if (disk_rw(i, &s, 1, 0))
			return E_IO;
		u32 c = s.crc;
		s.crc = 0;
		if (s.magic == SUPER_MAGIC && crc32(0, &s, sizeof s) == c && s.epoch >= best.epoch)
			best = s;
	}
	if (!best.magic)
		return E_NOENT;
	drop_index();
	half_len = (sectors - LOG_START) / 2;
	epoch = best.epoch;
	base = LOG_START + (best.half ? half_len : 0);
	int e = scan();
	mounted = !e;
	return e;
}

int fs_kind(const char *path)
{
	if (!strcmp(path, "/"))
		return KIND_DIR;
	struct node *n = find(path);
	return alive(n) ? (int)n->head->kind : KIND_NONE;
}

static void fill(const struct node *n, struct sz_stat *st)
{
	const char *name = n->path;
	for (const char *p = n->path; *p; p++)
		if (*p == '/')
			name = p + 1;
	*st = (struct sz_stat){.kind = n->head->kind, .size = n->head->size, .mtime = n->head->mtime};
	for (struct version *v = n->head; v; v = v->older)
		st->versions++;
	strlcpy(st->name, name, NAME_MAX);
}

int fs_stat(const char *path, struct sz_stat *st)
{
	struct node *n = find(path);
	if (!strcmp(path, "/")) {
		*st = (struct sz_stat){.kind = KIND_DIR, .name = "/"};
		return 0;
	}
	if (!alive(n))
		return E_NOENT;
	fill(n, st);
	return 0;
}

int fs_list(const char *dir, int index, struct sz_stat *st)
{
	const char *d = strcmp(dir, "/") ? dir : "";
	u64 n = strlen(d);
	for (int i = 0; i < nnodes; i++) {
		const char *p = nodes[i]->path;
		if (!alive(nodes[i]) || !under(p, d))
			continue;
		int deep = 0;
		for (const char *q = p + n + 1; *q; q++)
			deep |= *q == '/';
		if (!deep && index-- == 0) {
			fill(nodes[i], st);
			return 0;
		}
	}
	return E_NOENT;
}

static int parent_ok(const char *path)
{
	char dir[PATH_MAX];
	strlcpy(dir, path, PATH_MAX);
	u64 n = strlen(dir);
	while (n && dir[n - 1] != '/')
		n--;
	dir[n > 1 ? n - 1 : 1] = 0;
	int k = fs_kind(dir);
	return k == KIND_DIR ? 0 : k ? E_NOTDIR : E_NOENT;
}

int fs_read(const char *path, u64 want, void **data, u64 *size)
{
	struct node *n = find(path);
	if (!n || (!want && !alive(n)))
		return E_NOENT;
	struct version *v = n->head;
	while (v && want && v->seq != want)
		v = v->older;
	if (!v || v->kind == KIND_DEL)
		return E_NOENT;
	if (v->kind == KIND_DIR)
		return E_ISDIR;
	*size = v->size;
	return load(v->sector, v->size, data);
}

int fs_write(const char *path, const void *data, u64 size)
{
	if (fs_kind(path) == KIND_DIR)
		return E_ISDIR;
	int e = parent_ok(path);
	return e ? e : commit(KIND_FILE, path, NULL, data, size);
}

int fs_mkdir(const char *path)
{
	if (fs_kind(path))
		return E_EXIST;
	int e = parent_ok(path);
	return e ? e : commit(KIND_DIR, path, NULL, NULL, 0);
}

int fs_remove(const char *path)
{
	struct sz_stat st;
	int k = fs_kind(path);
	if (!k)
		return E_NOENT;
	if (!strcmp(path, "/"))
		return E_PERM;
	if (k == KIND_DIR && !fs_list(path, 0, &st))
		return E_NOTEMPTY;
	return commit(KIND_DEL, path, NULL, NULL, 0);
}

int fs_rename(const char *from, const char *to)
{
	if (!fs_kind(from))
		return E_NOENT;
	if (!strcmp(from, "/") || under(to, from))
		return E_INVAL;
	if (fs_kind(to))
		return E_EXIST;
	int e = parent_ok(to);
	if (e)
		return e;
	for (int i = 0; i < nnodes; i++)
		if (alive(nodes[i]) && under(nodes[i]->path, from) &&
		    strlen(nodes[i]->path) - strlen(from) + strlen(to) >= PATH_MAX)
			return E_INVAL;
	return commit(KIND_MOVE, to, from, NULL, 0);
}

int fs_history(const char *path, struct sz_version *out, int max)
{
	struct node *n = find(path);
	int c = 0;
	if (!n)
		return E_NOENT;
	for (struct version *v = n->head; v && c < max; v = v->older)
		out[c++] = (struct sz_version){v->seq, v->size, v->mtime, v->kind, 0};
	return c;
}

int fs_restore(const char *path, u64 want)
{
	void *data;
	u64 size;
	int e = fs_read(path, want, &data, &size);
	if (e)
		return e;
	e = fs_write(path, data, size);
	kfree(data);
	return e;
}

u64 fs_used(void) { return head * 512; }
u64 fs_total(void) { return half_len * 512; }
