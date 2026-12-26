// Runs the kernel's file system on the host, against a disk that is a piece of
// memory and that can lose power after any write.
#include <stdio.h>
#include <stdlib.h>
#undef NULL
#include "../kernel/kernel.h"

#define SECTORS 4096
static u8 disk[SECTORS * 512];
static int writes_left = -1, dead;
static u64 clock_s = 1000;

void *kmalloc(u64 n) { return calloc(1, n ? n : 1); }
void kfree(void *p) { free(p); }
u64 now_unix(void) { return clock_s++; }
void uart_putc(char c) { putchar(c); }
int limits_file(const char *path) { return !strcmp(path, "/settings/rights"); }
int disk_flush(void) { return dead ? E_IO : 0; }
int disk_rw(u64 s, void *b, u32 n, int write)
{
	if (s + n > SECTORS)
		return E_IO;
	if (!write) {
		memcpy(b, disk + s * 512, n * 512ull);
		return 0;
	}
	for (u32 i = 0; i < n; i++) {
		if (writes_left == 0)
			dead = 1;
		if (dead)
			return E_IO;
		if (writes_left > 0)
			writes_left--;
		memcpy(disk + (s + i) * 512, (u8 *)b + i * 512, 512);
	}
	return 0;
}

#define CHECK(c) do { if (!(c)) { printf("fs_test.c:%d: %s\n", __LINE__, #c); exit(1); } } while (0)

static int is(const char *path, const char *want)
{
	void *d;
	u64 n;
	if (fs_read(path, 0, &d, &n))
		return want == NULL;
	int ok = want && n == strlen(want) && !memcmp(d, want, n);
	kfree(d);
	return ok;
}

static void basics(void)
{
	struct sz_stat st;
	struct sz_version v[8];
	CHECK(fs_mount(SECTORS) == E_NOENT);
	CHECK(!fs_format(SECTORS));
	CHECK(!fs_mkdir("/a"));
	CHECK(fs_mkdir("/a") == E_EXIST);
	CHECK(fs_mkdir("/yok/b") == E_NOENT);
	CHECK(!fs_write("/a/x", "bir", 3));
	CHECK(!fs_write("/a/x", "iki", 3));
	CHECK(fs_write("/a", "x", 1) == E_ISDIR);
	CHECK(fs_write("/a/x/y", "x", 1) == E_NOTDIR);
	CHECK(is("/a/x", "iki"));
	CHECK(fs_history("/a/x", v, 8) == 2);
	CHECK(!fs_restore("/a/x", v[1].seq));
	CHECK(is("/a/x", "bir"));
	CHECK(fs_remove("/a") == E_NOTEMPTY);
	CHECK(fs_rename("/a", "/a/b") == E_INVAL);
	CHECK(!fs_rename("/a", "/b"));
	CHECK(is("/b/x", "bir") && is("/a/x", NULL) && fs_kind("/a") == KIND_NONE);
	CHECK(!fs_list("/", 0, &st) && !strcmp(st.name, "b") && fs_list("/", 1, &st));
	CHECK(!fs_remove("/b/x") && is("/b/x", NULL));
	CHECK(fs_history("/b/x", v, 8) == 2 && v[0].kind == KIND_DEL);
	CHECK(!fs_restore("/b/x", v[1].seq) && is("/b/x", "bir"));
	CHECK(!fs_mount(SECTORS) && is("/b/x", "bir") && is("/a/x", NULL));
}

// Writes for a long time on a small disk, so that the log is cleaned often.
static void cleaning(void)
{
	static char big[100000], got[32];
	char path[16], want[8][32] = {{0}};
	CHECK(!fs_format(SECTORS));
	for (int i = 0; i < 3000; i++) {
		int k = rand() % 8;
		snprintf(path, sizeof path, "/d%d", k);
		if (rand() % 10 == 0) {
			int e = fs_remove(path);
			CHECK(e == (want[k][0] ? 0 : E_NOENT));
			want[k][0] = 0;
		} else {
			snprintf(want[k], sizeof want[k], "%d surum", i);
			memcpy(big, want[k], 32);
			CHECK(!fs_write(path, big, (u64)(100 + rand() % 60000)));
		}
		if (i % 97 == 0)
			CHECK(!fs_mount(SECTORS));
		void *d;
		u64 n;
		int e = fs_read(path, 0, &d, &n);
		CHECK(!e == !!want[k][0]);
		if (!e) {
			memcpy(got, d, 32);
			CHECK(!strcmp(got, want[k]));
			kfree(d);
		}
	}
	CHECK(fs_write("/buyuk", big, SECTORS * 512) == E_NOSPC);
	CHECK(!fs_mount(SECTORS));
}

// Cuts the power after every possible number of written sectors. Each file must
// then hold its old text or its new text, and every finished write must stay.
// A version that was named by its number is that version or gone, also after the log was
// cleaned: the way back of a change is kept as such a number.
static void numbers(void)
{
	static u8 big[SECTORS * 512 / 16];
	struct sz_version h[4];
	CHECK(!fs_format(SECTORS));
	CHECK(!fs_write("/n", "first", 5) && fs_history("/n", h, 4) == 1);
	u64 first = h[0].seq, top = first;
	CHECK(!fs_write("/n", "second", 6));
	for (int i = 0; i < 100; i++) {
		CHECK(!fs_write("/big", big, sizeof big) && fs_history("/big", h, 4) > 0 && h[0].seq > top);
		top = h[0].seq;
		if (i % 7 == 0)
			CHECK(!fs_mount(SECTORS));
	}
	int e = fs_restore("/n", first);
	CHECK(e ? is("/n", "second") : is("/n", "first"));
}

static void power_cuts(void)
{
	static char old[4000], new[4000];
	int cuts = 0;
	for (int cut = 0; cut < 700; cut++) {
		dead = 0, writes_left = -1;
		CHECK(!fs_format(SECTORS));
		srand(7);
		for (int i = 0; i < 190; i++)
			CHECK(!fs_write(i % 2 ? "/p" : "/q", old, sizeof old));
		memset(old, 'e', sizeof old);
		CHECK(!fs_write("/f", old, sizeof old));
		writes_left = cut;
		int done = 0;
		for (int i = 0; i < 40; i++) {
			memset(new, 'A' + i % 26, sizeof new);
			if (fs_write("/f", new, sizeof new))
				break;
			done = i + 1;
		}
		cuts += dead;
		dead = 0, writes_left = -1;
		CHECK(!fs_mount(SECTORS));
		char *d;
		u64 n;
		CHECK(!fs_read("/f", 0, (void **)&d, &n) && n == sizeof old);
		for (u64 i = 1; i < n; i++)
			CHECK(d[i] == d[0]);
		char last = done ? (char)('A' + (done - 1) % 26) : 'e', next = (char)('A' + done % 26);
		CHECK(d[0] == last || d[0] == next);
		kfree(d);
		CHECK(!fs_write("/f", "tamam", 5) && is("/f", "tamam"));
	}
	CHECK(cuts > 300);
}

// What a layer writes is seen by the layer alone, until it is kept as a whole or thrown away.
static int on_disk(const char *word)
{
	u64 n = strlen(word);
	for (u64 i = 0; i + n <= sizeof disk; i++)
		if (!memcmp(disk + i, word, n))
			return 1;
	return 0;
}

static void layers_(void)
{
	struct sz_change c;
	struct sz_stat st;
	static char big[LAYER_MAX];
	CHECK(!fs_format(SECTORS) && !fs_mkdir("/d") && !fs_write("/d/a", "old", 3) && !fs_write("/d/b", "bbb", 3) && !fs_write("/c", "ccc", 3));
	u64 used = fs_used();
	int l = fs_layer_new(), m = fs_layer_new();
	CHECK(l > 0 && m > 0 && l != m);
	fs_layer = l;
	CHECK(is("/d/a", "old") && !fs_write("/d/a", "SECRETWORD", 10) && is("/d/a", "SECRETWORD"));
	CHECK(!fs_mkdir("/SECRETDIR") && !fs_write("/SECRETDIR/x", "x", 1) && !fs_remove("/d/b") && is("/d/b", NULL));
	CHECK(!fs_rename("/c", "/moved") && is("/moved", "ccc") && is("/c", NULL));
	CHECK(!fs_write("/gone", "1", 1) && !fs_remove("/gone") && fs_remove("/gone") == E_NOENT);
	CHECK(fs_write("/none/x", "1", 1) == E_NOENT && fs_write("/big", big, sizeof big) == E_NOSPC);
	fs_layer = m;
	CHECK(is("/d/a", "old") && is("/c", "ccc") && is("/SECRETDIR/x", NULL));
	fs_layer = 0;
	CHECK(is("/d/a", "old") && is("/d/b", "bbb") && fs_stat("/moved", &st) == E_NOENT && fs_used() == used);
	int n = 0, kinds = 0;
	for (; !fs_layer_change(l, n, &c); n++)
		kinds += (c.before != KIND_NONE) * 10 + (c.after != KIND_NONE);
	CHECK(n == 6 && kinds == 34);  // Changed: a. Gone: b, c. New: the folder, x in it, moved.
	CHECK(!on_disk("SECRETWORD") && !on_disk("SECRETDIR"));
	// Thrown away: nothing has happened.
	fs_layer_drop(l);
	fs_layer = l;
	CHECK(fs_write("/d/a", "late", 4) == E_IO);
	fs_layer = 0;
	CHECK(is("/d/a", "old") && !on_disk("SECRET") && !fs_mount(SECTORS) && is("/d/a", "old"));
	// Kept: all of it, also after a restart and after the log was cleaned.
	fs_layer = m;
	CHECK(!fs_write("/d/a", "new", 3) && !fs_remove("/d/b") && !fs_rename("/c", "/d/c") && !fs_write("/empty", "", 0));
	fs_layer = 0;
	for (int i = 0; i < 60; i++)
		CHECK(!fs_write("/fill", big, 60000));
	CHECK(is("/d/a", "old") && !fs_layer_keep(m));
	for (int k = 0; k < 3; k++) {
		CHECK(is("/d/a", "new") && is("/d/b", NULL) && is("/c", NULL) && is("/d/c", "ccc") && is("/empty", ""));
		if (k == 0)
			CHECK(!fs_mount(SECTORS));
		for (int i = 0; k == 1 && i < 60; i++)
			CHECK(!fs_write("/fill", big, 60000));
	}
	struct sz_version h[4];
	CHECK(fs_history("/d/a", h, 4) == 2 && !fs_restore("/d/a", h[1].seq) && is("/d/a", "old"));
	// Somebody else was quicker, or the folder is gone or in use: nothing at all is written.
	for (int k = 0; k < 3; k++) {
		CHECK(!fs_format(SECTORS) && !fs_mkdir("/d") && !fs_mkdir("/e") && !fs_write("/a", "1", 1));
		CHECK((l = fs_layer_new()) > 0);
		fs_layer = l;
		CHECK(!fs_write("/a", "2", 1) && !fs_write("/d/x", "2", 1) && !fs_remove("/e"));
		fs_layer = 0;
		CHECK(!(k == 0 ? fs_write("/a", "3", 1) : k == 1 ? fs_remove("/d") : fs_write("/e/y", "3", 1)));
		used = fs_used();
		CHECK(fs_layer_keep(l) == (k == 0 ? E_AGAIN : k == 1 ? E_NOENT : E_NOTEMPTY) && fs_used() == used);
		fs_layer_drop(l);
	}
}

// Cuts the power at every sector while a layer is kept: all of its changes are there, or none.
static void layer_cuts(void)
{
	static char x[3000];
	int all = 0, none = 0;
	memset(x, 'n', sizeof x);
	for (int cut = 0; cut < 40; cut++) {
		dead = 0, writes_left = -1;
		CHECK(!fs_format(SECTORS) && !fs_write("/a", "old", 3) && !fs_write("/b", "old", 3));
		int l = fs_layer_new();
		fs_layer = l;
		CHECK(!fs_write("/a", x, sizeof x) && !fs_remove("/b") && !fs_mkdir("/d") && !fs_write("/d/c", x, sizeof x));
		fs_layer = 0;
		writes_left = cut;
		int e = fs_layer_keep(l);
		dead = 0, writes_left = -1;
		fs_layer_drop(l);
		CHECK(!fs_mount(SECTORS));
		int fresh = fs_kind("/d/c") == KIND_FILE;
		CHECK(is("/a", "old") == !fresh && is("/b", fresh ? NULL : "old") && (fs_kind("/d") == KIND_DIR) == fresh && (e || fresh));
		all += fresh, none += !fresh;
		CHECK(!fs_write("/z", "z", 1) && is("/z", "z"));
	}
	CHECK(all > 5 && none > 5);
}

// Each file of a held moment comes back as it was, however often the log is cleaned meanwhile.
static void back(const char *name)
{
	int l = fs_layer_new();
	fs_layer = l;
	CHECK(!fs_moment_into(name));
	fs_layer = 0;
	CHECK(!fs_layer_keep(l));
	// Once there, nothing is left to change.
	struct sz_change c;
	l = fs_layer_new(), fs_layer = l;
	CHECK(!fs_moment_into(name));
	fs_layer = 0;
	CHECK(fs_layer_change(l, 0, &c) == E_NOENT);
	fs_layer_drop(l);
}

static void moments_(void)
{
	static char x[60000];
	struct sz_moment m;
	struct sz_version v[32];
	CHECK(!fs_format(SECTORS) && fs_moment(0, &m) == E_NOENT);
	CHECK(!fs_write("/a", "a1", 2) && !fs_mkdir("/d") && !fs_write("/d/b", "b1", 2) && !fs_write("/gone", "g", 1) && !fs_remove("/gone"));
	CHECK(!fs_hold("one") && fs_hold("one") == E_EXIST && fs_hold("") == E_INVAL && fs_free("two") == E_NOENT);
	CHECK(!fs_write("/a", "a2", 2) && !fs_rename("/d", "/e") && !fs_write("/gone", "back", 4) && !fs_write("/new", "n", 1));
	CHECK(!fs_hold("two"));
	CHECK(!fs_remove("/a") && !fs_remove("/e/b") && !fs_remove("/e"));
	for (int round = 0; round < 3; round++) {
		for (int i = 0; i < 200; i++)
			CHECK(!fs_write("/big", x, sizeof x) && (i % 50 || !fs_mount(SECTORS)));
		CHECK(!fs_moment(0, &m) && !strcmp(m.name, "one") && !fs_moment(1, &m) && !strcmp(m.name, "two") && fs_moment(2, &m) == E_NOENT);
		CHECK(is("/a", round ? "a2" : NULL));  // A file that was deleted does not come back by itself.
		back("one");
		CHECK(is("/a", "a1") && is("/d/b", "b1") && is("/gone", NULL) && is("/new", NULL) && is("/big", NULL) && fs_kind("/e") == KIND_NONE);
		back("two");
		CHECK(is("/a", "a2") && is("/e/b", "b1") && is("/gone", "back") && is("/new", "n") && is("/big", NULL) && fs_kind("/d") == KIND_NONE);
	}
	// What only a moment needed goes with it.
	CHECK(!fs_free("one") && !fs_free("two"));
	for (int i = 0; i < 40; i++)
		CHECK(!fs_write("/a", "z", 1));
	for (int i = 0; i < 100; i++)
		CHECK(!fs_write("/big", x, sizeof x));
	CHECK(fs_history("/a", v, 32) <= 5 && !fs_mount(SECTORS) && fs_moment(0, &m) == E_NOENT);
	for (int i = 0; i < MOMENTS; i++) {
		char n[8];
		snprintf(n, sizeof n, "m%d", i);
		CHECK(!fs_hold(n));
	}
	CHECK(fs_hold("more") == E_AGAIN);
	CHECK(!fs_format(SECTORS) && fs_moment(0, &m) == E_NOENT);
}

// The list of habits has no past: what was in it is nowhere on the disk after the next writing.
static void no_past(void)
{
	static char x[60000], text[3000];
	struct sz_version v[8];
	const char *const H = "/settings/habits.txt";
	CHECK(!fs_format(SECTORS) && !fs_mkdir("/settings"));
	memcpy(text, "secret-one", 10), memset(text + 10, 'x', sizeof text - 20), memcpy(text + sizeof text - 10, "secret-end", 10);
	CHECK(!fs_write(H, text, sizeof text) && on_disk("secret-one") && !fs_hold("before"));
	CHECK(!fs_write(H, "secret-two", 10) && !on_disk("secret-one") && !on_disk("secret-end") && fs_history(H, v, 8) == 1);
	for (int i = 0; i < 300; i++)  // The log is cleaned several times.
		CHECK(!fs_write("/big", x, sizeof x));
	CHECK(is(H, "secret-two") && !fs_mount(SECTORS) && is(H, "secret-two"));
	CHECK(!fs_remove(H) && !on_disk("secret-two") && is(H, NULL) && !fs_mount(SECTORS) && is(H, NULL));
	CHECK(!fs_write(H, "now", 3));  // Going back to a moment does not touch it.
	back("before");
	CHECK(is(H, "now"));
	// Under another name it is a file like the others.
	CHECK(!fs_rename(H, "/mine") && is("/mine", "now") && !fs_write(H, "new", 3) && !fs_write(H, "newer", 5) && is("/mine", "now") && !fs_mount(SECTORS) && is("/mine", "now") && is(H, "newer"));
	int cuts = 0;
	for (int cut = 0; cut < 40; cut++) {
		dead = 0, writes_left = -1;
		CHECK(!fs_format(SECTORS) && !fs_mkdir("/settings") && !fs_write("/a", "a", 1) && !fs_write(H, text, sizeof text));
		writes_left = cut;
		int e = fs_remove(H);
		cuts += dead;
		dead = 0, writes_left = -1;
		CHECK(!fs_mount(SECTORS) && is("/a", "a"));
		if (fs_kind(H) == KIND_NONE)
			CHECK(!on_disk("secret-one") && !on_disk("secret-end"));
		else
			CHECK(e);
		CHECK(!fs_write("/z", "z", 1) && !fs_mount(SECTORS) && is("/z", "z") && is("/a", "a"));
	}
	CHECK(cuts > 5);
}

int main(void)
{
	basics();
	cleaning();
	numbers();
	power_cuts();
	layers_();
	layer_cuts();
	moments_();
	no_past();
	printf("fs: ok\n");
}
