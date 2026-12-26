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

int fs_layer;
static struct { int used; u64 bytes; } layers[LAYERS + 1];
static int scanning;

static struct over *over_of(const struct node *n, int layer)
{
	for (struct over *o = n->top; o; o = o->next)
		if (o->layer == layer)
			return o;
	return NULL;
}

// The newest version as the caller sees it.
static const struct version *seen(const struct node *n)
{
	const struct over *o = fs_layer ? over_of(n, fs_layer) : NULL;
	return o ? &o->v : n->head;
}

static int alive(const struct node *n)
{
	const struct version *v = n ? seen(n) : NULL;
	return v && v->kind != KIND_DEL;
}

static int under(const char *path, const char *dir)
{
	u64 n = strlen(dir);
	return !strncmp(path, dir, n) && path[n] == '/';
}

u64 fs_newest;  // The time of the newest file.
static int push(const char *path, u32 kind, u64 s, u64 size, u64 mtime, u64 sector)
{
	fs_newest = MAX(fs_newest, mtime);
	struct node *n = find_or_add(path);
	struct version *v = n ? kmalloc(sizeof *v) : NULL;
	if (!v)
		return E_NOMEM;
	*v = (struct version){n->head, s, size, mtime, sector, kind};
	n->head = v;
	for (struct over *o = n->top; o && !scanning; o = o->next)
		o->stale = 1;
	return 0;
}

// The moments that are held, the oldest first. A moment is the number of its own record: what a
// file was then is its newest version with a smaller number.
static struct sz_moment moments[MOMENTS];
static int nmoments;

static int moment_at(const char *name)
{
	for (int i = 0; i < nmoments; i++)
		if (!strcmp(moments[i].name, name))
			return i;
	return -1;
}

static const struct version *version_at(const struct node *n, u64 s)
{
	const struct version *v = n->head;
	while (v && v->seq > s)
		v = v->older;
	return v;
}

// Memory that held a file is wiped before anybody else can get it.
static void wipe(u8 *data, u64 size)
{
	for (volatile u8 *p = data; size--; p++)
		*p = 0;
	kfree(data);
}

// Puts a version into the layer. The data is copied.
static int put_over(const char *path, u32 kind, const void *data, u64 size)
{
	int l = fs_layer;
	if (l < 1 || l > LAYERS || !layers[l].used)
		return E_IO;  // It was thrown away while the program still ran.
	struct node *n = find_or_add(path);
	if (!n)
		return E_NOMEM;
	struct over *o = over_of(n, l);
	u64 old = o ? o->v.size : 0;
	if (layers[l].bytes - old + size > LAYER_MAX)
		return E_NOSPC;
	u8 *d = NULL;
	if (size && !(d = kmalloc(size)))
		return E_NOMEM;
	if (!o) {
		if (!(o = kmalloc(sizeof *o))) {
			kfree(d);
			return E_NOMEM;
		}
		*o = (struct over){.next = n->top, .layer = l};
		n->top = o;
	}
	memcpy(d, data, size);
	if (o->data)
		wipe(o->data, old);
	layers[l].bytes += size - old;
	o->data = d;
	o->v = (struct version){NULL, 0, size, now_unix(), 0, kind};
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

static int load(u64 sector, u64 size, void **out);

static int read_version(const struct node *n, const struct version *v, void **out)
{
	const struct over *o = fs_layer ? over_of(n, fs_layer) : NULL;
	if (!o || v != &o->v)
		return load(v->sector, v->size, out);
	u8 *b = kmalloc(MAX(v->size, 1));
	if (!b)
		return E_NOMEM;
	memcpy(b, o->data, v->size);
	*out = b;
	return 0;
}

static int move_over(const char *from, const char *to)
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
		const struct version *v = seen(o);
		u32 kind = v->kind;
		u64 size = v->size;
		void *data = NULL;
		int e = read_version(o, v, &data);
		if (!e)
			e = put_over(path, kind, data, size);
		if (data)
			wipe(data, size);
		if (!e)
			e = put_over(o->path, KIND_DEL, NULL, 0);
		if (e)
			return e;
	}
	return 0;
}

#define KIND_MOVE 100
#define KIND_BATCH 101  // Its data is a row of records, each with its data. They all count, or none.
#define KIND_HOLD 102   // A moment is held. Its path is the name.
#define KIND_FREE 103   // It is let go.
#define KIND_WIPED 104  // A version that is gone for good. Its data is zeros.

static int apply(const struct record *r, u64 sector)
{
	if (r->kind == KIND_MOVE)
		return apply_move(r->from, r->path, r->seq, r->mtime);
	if (r->kind == KIND_HOLD) {
		if (nmoments == MOMENTS)
			return E_IO;
		moments[nmoments] = (struct sz_moment){.seq = r->seq, .mtime = r->mtime};
		strlcpy(moments[nmoments++].name, r->path, sizeof moments->name);
		return 0;
	}
	if (r->kind == KIND_FREE) {
		int i = moment_at(r->path);
		if (i >= 0)
			memmove(moments + i, moments + i + 1, (u64)(--nmoments - i) * sizeof *moments);
		return 0;
	}
	if (r->kind == KIND_WIPED)
		return 0;
	if (r->kind == KIND_BATCH) {
		static struct record in;
		for (u64 at = 0, all = sectors_of(r->size); at < all; at += 1 + sectors_of(in.size)) {
			if (disk_rw(sector + at, &in, 1, 0))
				return E_IO;
			if (in.magic != REC_MAGIC || in.kind >= KIND_MOVE)
				return E_IO;
			int e = push(in.path, in.kind, r->seq, in.size, in.mtime, sector + at + 1);
			if (e)
				return e;
		}
		return 0;
	}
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

// The list of what the person opens has no past. When it is written again or removed, what it was
// before is overwritten on the disk, so that a list that was deleted is gone.
#define NO_PAST "/settings/habits.txt"

static int wipe_sectors(u64 sector, u64 size)
{
	u64 n = sectors_of(size);
	u8 *zero = n ? kmalloc(n * 512) : NULL;
	if (!zero)
		return n ? E_NOMEM : 0;
	memset(zero, 0, n * 512);
	int e = disk_rw(sector, zero, (u32)n, 1) || disk_flush() ? E_IO : 0;
	kfree(zero);
	return e;
}

static int has_other_name(const struct node *me, u64 sector)  // After a move two names share the data.
{
	for (int i = 0; i < nnodes; i++)
		for (const struct version *v = nodes[i] == me ? NULL : nodes[i]->head; v; v = v->older)
			if (v->sector == sector && v->kind == KIND_FILE)
				return 1;
	return 0;
}

// The data goes first and the header is marked then. If the power goes between them, the next
// start finds the version again and does the rest.
static void forget_past(void)
{
	static struct record r;
	struct node *n = find(NO_PAST);
	while (n && n->head && n->head->older) {
		struct version *v = n->head->older;
		if (v->kind == KIND_FILE && v->sector && !has_other_name(n, v->sector) && !wipe_sectors(v->sector, v->size) &&
		    !disk_rw(v->sector - 1, &r, 1, 0) && r.magic == REC_MAGIC && r.kind == KIND_FILE && r.epoch == epoch && crc_of(&r) == r.crc) {
			r.kind = KIND_WIPED, r.crc = crc_of(&r);
			disk_rw(v->sector - 1, &r, 1, 1);
		}
		n->head->older = v->older;
		kfree(v);
	}
}

// Forgets what the disk holds. What the layers hold stays.
static void drop_index(void)
{
	int left = 0;
	nmoments = 0;
	for (int i = 0; i < nnodes; i++) {
		for (struct version *v = nodes[i]->head, *o; v; v = o) {
			o = v->older;
			kfree(v);
		}
		nodes[i]->head = NULL;
		if (nodes[i]->top)
			nodes[left++] = nodes[i];
		else
			kfree(nodes[i]);
	}
	nnodes = left;
}

static int scan_log(void)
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

static int scan(void)
{
	scanning = 1;
	int e = scan_log();
	scanning = 0;
	if (!e)
		forget_past();
	return e;
}

// Must a cleaning copy this version, which is number k of its file, the newest being 0?
static int needed(const struct node *n, const struct version *v, int k, int keep)
{
	int gone = keep == 1 && n->head->kind == KIND_DEL;
	if (k < keep && !gone)
		return 1;
	for (int i = 0; i < nmoments; i++) {
		const struct version *then = version_at(n, moments[i].seq);
		// The end of a file is needed as well when a moment has the file. Without it the file would be back.
		if (then && (then == v || (gone && !k && then->kind != KIND_DEL)))
			return 1;
	}
	return 0;
}

// Copies the newest `keep` versions of every file, and those of the held moments, to the
// other half, in the order in which they were written.
static int clean(int keep)
{
	u64 other = base == LOG_START ? LOG_START + half_len : LOG_START, at = 0, last = 0;
	u64 s = seq;  // The numbers go on, so an old number never means another version.
	int held = 0;
	static struct record r;
	for (;;) {
		struct version *bv = NULL;
		for (int i = 0; i < nnodes; i++) {
			int k = 0;
			for (struct version *v = nodes[i]->head; v; v = v->older, k++)
				if (v->seq > last && (!bv || v->seq < bv->seq) && needed(nodes[i], v, k, keep))
					bv = v;
		}
		for (; held < nmoments && (!bv || moments[held].seq < bv->seq); held++) {
			memset(&r, 0, sizeof r);
			r.magic = REC_MAGIC, r.kind = KIND_HOLD, r.epoch = epoch + 1, r.seq = ++s, r.mtime = moments[held].mtime;
			strlcpy(r.path, moments[held].name, PATH_MAX);
			int e = append_raw(&r, NULL, other, &at);
			if (e)
				return e;
		}
		if (!bv)
			break;
		u64 now = bv->seq;
		// A move gives several names the same number, so all of that number go.
		for (int i = 0; i < nnodes; i++) {
			int k = 0;
			for (struct version *v = nodes[i]->head; v; v = v->older, k++) {
				if (v->seq != now || !needed(nodes[i], v, k, keep))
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
	struct node *list = find(NO_PAST);  // Its copy in the half that is left behind goes too.
	if (list && list->head && list->head->kind == KIND_FILE)
		wipe_sectors(list->head->sector, list->head->size);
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
	e = apply(&r, sector);
	forget_past();
	return e;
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
	return alive(n) ? (int)seen(n)->kind : KIND_NONE;
}

static void fill(const struct node *n, struct sz_stat *st)
{
	const char *name = n->path;
	for (const char *p = n->path; *p; p++)
		if (*p == '/')
			name = p + 1;
	const struct version *now = seen(n);
	*st = (struct sz_stat){.kind = now->kind, .size = now->size, .mtime = now->mtime, .versions = now != n->head};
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
	const struct version *v = want ? n->head : seen(n);
	while (v && want && v->seq != want)
		v = v->older;
	if (!v || v->kind == KIND_DEL)
		return E_NOENT;
	if (v->kind == KIND_DIR)
		return E_ISDIR;
	*size = v->size;
	return read_version(n, v, data);
}

int fs_write(const char *path, const void *data, u64 size)
{
	if (fs_kind(path) == KIND_DIR)
		return E_ISDIR;
	int e = parent_ok(path);
	return e ? e : fs_layer ? put_over(path, KIND_FILE, data, size) : commit(KIND_FILE, path, NULL, data, size);
}

int fs_mkdir(const char *path)
{
	if (fs_kind(path))
		return E_EXIST;
	int e = parent_ok(path);
	return e ? e : fs_layer ? put_over(path, KIND_DIR, NULL, 0) : commit(KIND_DIR, path, NULL, NULL, 0);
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
	return fs_layer ? put_over(path, KIND_DEL, NULL, 0) : commit(KIND_DEL, path, NULL, NULL, 0);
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
	return fs_layer ? move_over(from, to) : commit(KIND_MOVE, to, from, NULL, 0);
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

// Layers.

int fs_layer_new(void)
{
	for (int l = 1; l <= LAYERS; l++)
		if (!layers[l].used) {
			layers[l].used = 1, layers[l].bytes = 0;
			return l;
		}
	return E_AGAIN;
}

void fs_layer_drop(int layer)
{
	if (layer < 1 || layer > LAYERS)
		return;
	for (int i = 0; i < nnodes; i++)
		for (struct over **at = &nodes[i]->top, *o; (o = *at);) {
			if (o->layer != layer) {
				at = &o->next;
				continue;
			}
			*at = o->next;
			if (o->data)
				wipe(o->data, o->v.size);
			wipe((u8 *)o, sizeof *o);
		}
	layers[layer].used = 0;
	// A name that only the layer had is a trace as well.
	int left = 0;
	for (int i = 0; i < nnodes; i++)
		if (nodes[i]->head || nodes[i]->top)
			nodes[left++] = nodes[i];
		else
			wipe((u8 *)nodes[i], sizeof *nodes[i]);
	nnodes = left;
}

// A file that the layer made and removed again is no change.
static int is_change(const struct node *n, const struct over *o)
{
	return o && (o->v.kind != KIND_DEL || (n->head && n->head->kind != KIND_DEL));
}

int fs_layer_change(int layer, int index, struct sz_change *out)
{
	if (layer < 1 || layer > LAYERS || !layers[layer].used)
		return E_INVAL;
	for (int i = 0; i < nnodes; i++) {
		const struct node *n = nodes[i];
		const struct over *o = over_of(n, layer);
		if (!is_change(n, o) || index--)
			continue;
		const struct version *h = n->head && n->head->kind != KIND_DEL ? n->head : NULL;
		*out = (struct sz_change){.before = h ? h->kind : KIND_NONE, .after = o->v.kind == KIND_DEL ? KIND_NONE : o->v.kind,
					  .old_size = h ? h->size : 0, .size = o->v.size, .stale = (u32)o->stale};
		strlcpy(out->path, n->path, sizeof out->path);
		return 0;
	}
	return E_NOENT;
}

// Do the changes still fit to what the disk holds now?
static int fits(int layer)
{
	int e = 0, was = fs_layer;
	struct sz_stat st;
	fs_layer = layer;
	for (int i = 0; i < nnodes && !e; i++) {
		struct over *o = over_of(nodes[i], layer);
		if (!is_change(nodes[i], o))
			continue;
		if (o->stale)
			e = E_AGAIN;
		else if (o->v.kind != KIND_DEL)
			e = parent_ok(nodes[i]->path);
		else if (nodes[i]->head->kind == KIND_DIR && !fs_list(nodes[i]->path, 0, &st))
			e = E_NOTEMPTY;  // Somebody has put a file into the folder that the layer removes.
	}
	fs_layer = was;
	return e;
}

int fs_layer_keep(int layer)
{
	if (layer < 1 || layer > LAYERS || !layers[layer].used)
		return E_INVAL;
	int e = fits(layer), any = 0;
	if (e)
		return e;
	u64 size = 0, at = 0;
	for (int i = 0; i < nnodes; i++) {
		const struct over *o = over_of(nodes[i], layer);
		if (is_change(nodes[i], o))
			size += 512 * (1 + sectors_of(o->v.size)), any = 1;
	}
	if (any) {
		u8 *b = kmalloc(size);
		if (!b)
			return E_NOMEM;
		memset(b, 0, size);
		for (int i = 0; i < nnodes; i++) {
			const struct over *o = over_of(nodes[i], layer);
			if (!is_change(nodes[i], o))
				continue;
			struct record *r = (struct record *)(b + at);
			r->magic = REC_MAGIC, r->kind = o->v.kind, r->size = o->v.size, r->mtime = o->v.mtime;
			strlcpy(r->path, nodes[i]->path, PATH_MAX);
			memcpy(b + at + 512, o->data, o->v.size);
			at += 512 * (1 + sectors_of(o->v.size));
		}
		e = commit(KIND_BATCH, "", NULL, b, size);
		wipe(b, size);
	}
	if (!e)
		fs_layer_drop(layer);
	return e;
}

// Moments.

int fs_hold(const char *name)
{
	if (!name[0] || strlen(name) >= sizeof moments->name)
		return E_INVAL;
	if (moment_at(name) >= 0)
		return E_EXIST;
	return nmoments == MOMENTS ? E_AGAIN : commit(KIND_HOLD, name, NULL, NULL, 0);
}

int fs_free(const char *name) { return moment_at(name) < 0 ? E_NOENT : commit(KIND_FREE, name, NULL, NULL, 0); }

int fs_moment(int i, struct sz_moment *out)
{
	if (i < 0 || i >= nmoments)
		return E_NOENT;
	*out = moments[i];
	return 0;
}

int fs_moment_into(const char *name)
{
	int m = moment_at(name), e = 0;
	if (m < 0)
		return E_NOENT;
	for (int i = 0; i < nnodes && !e; i++) {
		const struct node *n = nodes[i];
		const struct version *then = version_at(n, moments[m].seq), *now = n->head;
		int was = then && then->kind != KIND_DEL, is = now && now->kind != KIND_DEL;
		if (then == now || (!was && !is) || limits_file(n->path) || !strcmp(n->path, NO_PAST))
			continue;
		if (!was) {
			e = put_over(n->path, KIND_DEL, NULL, 0);
			continue;
		}
		if (is && then->kind == KIND_DIR && now->kind == KIND_DIR)
			continue;
		void *data = NULL;
		int same = 0;
		if (!(e = load(then->sector, then->size, &data))) {
			// A file that came back once is another version with the same text. That is no change.
			void *here = NULL;
			if (is && now->kind == then->kind && now->size == then->size && !load(now->sector, now->size, &here))
				same = !memcmp(here, data, now->size);
			if (here)
				wipe(here, now->size);
			if (!same)
				e = put_over(n->path, then->kind, data, then->size);
		}
		if (data)
			wipe(data, then->size);
	}
	return e;
}
