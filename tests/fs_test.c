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

int main(void)
{
	basics();
	cleaning();
	numbers();
	power_cuts();
	printf("fs: ok\n");
}
