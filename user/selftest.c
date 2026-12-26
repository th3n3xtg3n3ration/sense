// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Tries the system from the inside. Started as "broken" it misbehaves on
// purpose, to show that the rest of the system does not care.
#include "sense.h"

static int bad;
#define CHECK(c) do { if (!(c)) { print("ERROR line %d: %s\n", __LINE__, #c); bad++; } } while (0)

// Keeps every part of the kernel busy, and checks that nothing gets mixed up with
// the same work of the other processes. Returns the number of a step that failed.
static int work(const char *id)
{
	char path[32], s[64], t[64];
	int fd[2];
	fmt(path, sizeof path, "/is-%s", id);
	double x = id[0] * 1.25;
	asm volatile("fmov d9, %d0" : : "w"(x) : "v9");
	for (int i = 0; i < 40; i++) {
		int n = fmt(s, sizeof s, "%s %d", id, i);
		if (i % 8 == 0) {
			char *d;
			if (write_file(path, s, (u64)n) < 0)
				return 1;
			d = read_file(path, NULL);
			if (!d || strcmp(d, s))
				return 2;
			free(d);
		}
		if (SYS(SYS_PIPE, fd) < 0 || write(fd[1], s, (u64)n + 1) != n + 1 || read(fd[0], t, sizeof t) != n + 1 || strcmp(s, t))
			return 3;
		close(fd[0]), close(fd[1]);
		u32 *m = malloc(300000);
		if (!m)
			return 4;
		for (int k = 0; k < 75000; k++)
			m[k] = (u32)(k * id[0] + i);
		if (i % 10 == 3) {
			int p = spawn("/programs/broken", (const char *[]){"broken", "nothing", NULL}, (int[]){-1, -1, -1}, 0);
			if (p < 0 || SYS(SYS_WAIT, p, -1) != 0)
				return 5;
		}
		SYS(SYS_SLEEP, i % 3);
		for (int k = 0; k < 75000; k++)
			if (m[k] != (u32)(k * id[0] + i))
				return 6;
		free(m);
	}
	asm volatile("fmov %d0, d9" : "=w"(x));
	return x != id[0] * 1.25 ? 7 : SYS(SYS_REMOVE, path) < 0 ? 8 : 0;
}

// Threads count together, and wait for each other in turns.
static volatile u32 turn_, sum_, done_;
static void counter(u64 me)
{
	for (int i = 0; i < 200; i++) {
		for (u32 t; (t = __atomic_load_n(&turn_, __ATOMIC_ACQUIRE)) % 3 != me;)
			SYS(SYS_HOLD, &turn_, t, 1000);
		sum_ = sum_ * 3 + (u32)me;  // Only right when nobody else is here.
		__atomic_fetch_add(&turn_, 1, __ATOMIC_RELEASE);
		SYS(SYS_RELEASE, &turn_);
	}
	__atomic_fetch_add(&done_, 1, __ATOMIC_RELEASE);
	SYS(SYS_RELEASE, &done_);
	SYS(SYS_EXIT, 0);
}
static int threads(void)
{
	u32 want = 0;
	for (u32 i = 0; i < 600; i++)
		want = want * 3 + i % 3;
	for (u64 i = 0; i < 3; i++) {
		char *stack = malloc(16384);
		if (!stack || SYS(SYS_THREAD, counter, i, stack + 16384) < 0)
			return 1;
	}
	u64 end = now_us() + 20000000;
	for (u32 d; (d = __atomic_load_n(&done_, __ATOMIC_ACQUIRE)) < 3 && now_us() < end;)
		SYS(SYS_HOLD, &done_, d, 100);
	return done_ != 3 ? 2 : sum_ != want ? 3 : 0;
}
static void forever(void) { for (;;) sum_++; }
static void wild(void) { *(volatile int *)8 = 1; }

static int start(const char *path, const char *a, const char *b)
{
	int p = spawn(path, (const char *[]){"broken", a, b, NULL}, (int[]){-1, -1, -1}, 0);
	return p < 0 ? p : (int)SYS(SYS_WAIT, p, -1);
}

// Runs as a program from the disk that nobody has given anything, opened with
// one file. Returns the number of the first thing that it could do and should not.
static int locked_in(const char *mine)
{
	static struct sz_proc list[64];
	struct sz_stat st;
	struct sz_version h;
	struct sz_event ev;
	char b[8];
	char *d = read_file(mine, NULL);
	int step = 1;
#define NOT(c) do { if ((c) != E_PERM) return step; step++; } while (0)
	if (!d || strcmp(d, "acik") || write_file(mine, "yazdim", 6) < 0)
		return 100;
	d = read_file("/settings/../settings/settings.txt", NULL);
	if (!d && open("/settings/settings.txt", O_READ) != E_NOENT)
		return 101;
	NOT(open("/sinama/gizli", O_READ));
	NOT(open("/sinama/acik/../gizli", O_READ));
	NOT(open("/sinama/gizli", O_WRITE));
	NOT(open("/sinama/gizli", O_WRITE | O_APPEND));
	NOT(open("/settings/settings.txt", O_WRITE));
	NOT(stat("/sinama/gizli", &st));
	NOT(SYS(SYS_LIST, "/", 0, &st));
	NOT(SYS(SYS_LIST, "/sinama", 0, &st));
	NOT(SYS(SYS_CHDIR, "/documents"));
	NOT(SYS(SYS_MKDIR, "/documents/x"));
	NOT(SYS(SYS_REMOVE, "/sinama/gizli"));
	NOT(SYS(SYS_RENAME, "/sinama/gizli", mine));
	NOT(SYS(SYS_RENAME, mine, "/sinama/yeni"));
	NOT(SYS(SYS_HISTORY, "/sinama/gizli", &h, 1));
	NOT(SYS(SYS_RESTORE, "/sinama/gizli", 1));
	NOT(SYS(SYS_CLIP_GET, b, 8));
	NOT(SYS(SYS_CLIP_SET, b, 1));
	NOT(SYS(SYS_KILL, 2));
	NOT(SYS(SYS_DESK_OPEN));
	NOT(SYS(SYS_DESK_SEND, 1, &ev));
	NOT(SYS(SYS_DESK_INPUT, &ev, 1, 0));
	NOT(SYS(SYS_SERVE, b, 0));  // Nobody but the model gets what is asked of the model.
	NOT(SYS(SYS_EVENTS, b, 1));  // What went wrong is for those who may see the programs.
	NOT(start("/sinama/program", mine, "ic"));
	NOT(SYS(SYS_POWER, POWER_OFF));
	NOT(SYS(SYS_CONNECT, NET_TCP, 0x0A000202, 80, 100));
	NOT(SYS(SYS_CONNECT, NET_UDP, 0x0A000203, 53, 100));
	if (SYS(SYS_PROCS, list, 64) != 1)
		return 102;
	// A mighty program that it starts is as weak as itself.
	int p = spawn("/programs/rm", (const char *[]){"rm", "/sinama/gizli", NULL}, (int[]){-1, -1, -1}, 0);
	if (p < 0 || SYS(SYS_WAIT, p, -1) == 0)
		return 103;
	if (start("/programs/broken", "/sinama/gizli", "ic") != 1 || start("/programs/broken", mine, "ic") != 0)
		return 104;
	return 0;
}

// Eight programs spin, and this one sleeps for 1 ms again and again. How late it
// wakes up is how long a person waits when a key is pressed.
static int latency(void)
{
	int kids[8], n = 0;
	for (int i = 0; i < 8; i++) {
		int p = spawn("/programs/broken", (const char *[]){"broken", "loop", NULL}, (int[]){-1, -1, -1}, 0);
		if (p > 0)
			kids[n++] = p;
	}
	i64 sum = 0, worst = 0;
	for (int i = 0; i < 200; i++) {
		u64 t = now_us();
		SYS(SYS_SLEEP, 1);
		i64 late = (i64)(now_us() - t) - 1000;
		sum += late;
		if (late > worst)
			worst = late;
	}
	for (int i = 0; i < n; i++)
		SYS(SYS_KILL, kids[i]), SYS(SYS_WAIT, kids[i], -1);
	print("%d spinning: a 1 ms sleep wakes late by %ld us on average, %ld us at worst\n", n, (long)(sum / 200), (long)worst);
	return 0;
}

static int break_things(int c, char **v)
{
	const char *how = c > 1 ? v[1] : "null";
	if (how[0] == '/')
		return c > 2 ? open(how, O_READ) < 0 : locked_in(how);
	if (!strcmp(how, "kernel"))
		*(volatile u64 *)0xFFFFFF8040400000 = 1;
	else if (!strcmp(how, "code"))
		*(volatile u32 *)(u64)&break_things = 0;
	else if (!strcmp(how, "stack")) {
		static u32 page[1024] = {0xD65F03C0};
		((void (*)(void))(u64)page)();
	} else if (!strcmp(how, "work"))
		return work(c > 2 ? v[2] : "0");
	else if (!strcmp(how, "about")) {  // The window of another program: its text is refused.
		i64 id = 0;
		for (const char *d = c > 2 ? v[2] : "0"; *d >= '0' && *d <= '9'; d++)
			id = id * 10 + (*d - '0');
		return SYS(SYS_WIN_ABOUT, id, "changed") == E_BADF ? 0 : 1;
	}
	else if (!strcmp(how, "count")) {  // A fixed amount of work, to measure the speed.
		for (u64 i = 0; i < 1500000000; i++)
			asm volatile("");
		return 0;
	} else if (!strcmp(how, "threads")) {
		return threads();
	} else if (!strcmp(how, "leave") || !strcmp(how, "wild")) {  // Ends while its threads still run.
		for (int i = 0; i < 3; i++) {
			char *stack = malloc(16384);
			if (SYS(SYS_THREAD, how[0] == 'w' && i == 1 ? wild : forever, 0, stack + 16384) < 0)
				return 1;
		}
		SYS(SYS_SLEEP, how[0] == 'w' ? 3000 : 20);
		return 0;
	} else if (!strcmp(how, "settings")) {  // Writes the settings, and removes them again if it could.
		int e = write_file("/settings/docs.txt", "x", 1);
		if (!e)
			SYS(SYS_REMOVE, "/settings/docs.txt");
		return e == E_PERM ? 0 : 1;
	} else if (!strcmp(how, "cause")) {
		exit(SYS(SYS_CAUSE, "the person wants it") == E_PERM && SYS(SYS_TRAIL, 0, 0) == E_PERM ? 0 : 1);
	} else if (!strcmp(how, "documents")) {
		int e = write_file("/documents/docs.txt", "x", 1);
		if (!e)
			SYS(SYS_REMOVE, "/documents/docs.txt");
		return e ? 1 : 0;
	} else if (!strcmp(how, "child")) {  // Starts another one without the flag, which inherits the limit.
		int p = spawn("/programs/broken", (const char *[]){"broken", "settings", NULL}, (int[]){-1, -1, -1}, 0);
		return p < 0 ? 1 : (int)SYS(SYS_WAIT, p, -1);
	} else if (!strcmp(how, "latency"))
		return latency();
	else if (!strcmp(how, "echo")) {  // Gives back each byte until there are no more.
		char b;
		while (read(0, &b, 1) == 1)
			write(1, &b, 1);
	} else if (!strcmp(how, "chatter")) {  // Two programs that wake each other without end.
		int there[2], back[2];
		char b = 'x';
		if (SYS(SYS_PIPE, there) < 0 || SYS(SYS_PIPE, back) < 0)
			return 1;
		spawn("/programs/broken", (const char *[]){"broken", "echo", NULL}, (int[]){there[0], back[1], -1}, 0);
		close(there[0]), close(back[1]);
		while (write(there[1], &b, 1) == 1 && read(back[0], &b, 1) == 1)
			;
	} else if (!strcmp(how, "greedy")) {  // Asks for memory without end, and holds what it got.
		while (SYS(SYS_MEM, 1 << 20) >= 0)
			;
		SYS(SYS_SLEEP, 2000);
	} else if (!strcmp(how, "grab")) {  // Takes some memory, which comes back when it ends.
		SYS(SYS_MEM, 4 << 20);
	} else if (!strcmp(how, "fork")) {  // Starts programs without end, and stops them again.
		int kids[64], n = 0, p;
		while (n < 64 && (p = spawn("/programs/broken", (const char *[]){"broken", "loop", NULL}, (int[]){-1, -1, -1}, 0)) > 0)
			kids[n++] = p;
		for (int i = 0; i < n; i++)
			SYS(SYS_KILL, kids[i]), SYS(SYS_WAIT, kids[i], -1);
		return n;
	} else if (!strcmp(how, "loop"))
		for (;;)
			;
	else if (strcmp(how, "nothing"))
		*(volatile int *)8 = 1;
	return 0;
}

// Starts the "broken" program in a mode, with flags. Returns its number, or the error.
static int spawn_as(const char *how, int flags)
{
	int p = spawn("/programs/broken", (const char *[]){"broken", how, NULL}, (int[]){-1, -1, -1}, flags);
	return p < 0 ? p : (int)SYS(SYS_WAIT, p, -1);
}

static int run(const char *how, i64 ms)
{
	int p = spawn("/programs/broken", (const char *[]){"broken", how, NULL}, (int[]){-1, -1, -1}, 0);
	if (!ms)
		return (int)SYS(SYS_WAIT, p, -1);
	i64 r = SYS(SYS_WAIT, p, ms);
	SYS(SYS_KILL, p);
	return r == E_AGAIN && SYS(SYS_WAIT, p, -1) == 137 ? 0 : 1;
}

static int start_some(int *kids, int n, const char *how)
{
	int k = 0;
	for (int i = 0; i < n; i++)
		if ((kids[k] = spawn("/programs/broken", (const char *[]){"broken", how, NULL}, (int[]){-1, -1, -1}, 0)) > 0)
			k++;
	return k;
}

static void end_all(const int *kids, int n)
{
	for (int i = 0; i < n; i++)
		SYS(SYS_KILL, kids[i]), SYS(SYS_WAIT, kids[i], -1);
}

static u64 cpu_of_me(void)
{
	static struct sz_proc p[64];
	i64 n = SYS(SYS_PROCS, p, 64);
	for (i64 i = 0; i < n; i++)
		if (!strcmp(p[i].name, "selftest"))
			return p[i].cpu_us;
	return 0;
}

// How much of a processor this program gets beside three that only compute.
static int share(void)
{
	int kids[3], n = start_some(kids, 3, "loop");
	u64 t = now_us(), c = cpu_of_me();
	while (now_us() - t < 3000000)
		;
	u64 got = cpu_of_me() - c, all = now_us() - t;
	end_all(kids, n);
	print("share %lu\n", got * 100 / all);
	return 0;
}

// Sleeps and wakes for some seconds beside programs that wake each other without end.
static int crowd(void)
{
	int kids[6], n = start_some(kids, 6, "chatter");
	for (u64 t = now_us(); now_us() - t < 9000000;)
		SYS(SYS_SLEEP, 1);
	end_all(kids, n);
	return 0;
}

int main(int c, char **v)
{
	struct sz_stat st;
	struct sz_info a, b;
	struct sz_version h[4];
	int fd[2];
	char s[64], *big;
	if (!strcmp(v[0], "broken"))
		return break_things(c, v);
	if (c > 1 && !strcmp(v[1], "share"))
		return share();
	if (c > 1 && !strcmp(v[1], "crowd"))
		return crowd();

	// A program cannot reach outside itself, and an endless loop holds nobody up.
	CHECK(run("null", 0) == 139);
	CHECK(run("kernel", 0) == 139);
	CHECK(run("code", 0) == 139);
	CHECK(run("stack", 0) == 139);
	CHECK(run("loop", 60) == 0);

	// Addresses and numbers that make no sense are refused.
	CHECK(SYS(SYS_WRITE, 1, 0xFFFFFF8040400000, 8) == E_FAULT);
	CHECK(SYS(SYS_READ, 99, s, 8) == E_BADF);
	CHECK(SYS(SYS_TIME, 0xFFFFFF8040800000) == E_FAULT);
	CHECK(SYS(SYS_TIME, &main) == E_FAULT);
	CHECK(SYS(SYS_WRITE, 99, s, 1) == E_BADF);
	CHECK(SYS(SYS_WRITE, -1, s, 1) == E_BADF);
	CHECK(SYS(9999, 0) < 0);
	CHECK(SYS(SYS_MEM, ~0ull) == E_NOMEM);
	CHECK(SYS(SYS_DESK_LIST, s, 1) == E_PERM);
	CHECK(SYS(SYS_KILL, 1) == E_PERM);

	// What a window is about: only for its own window, and a text of at most 255 bytes.
	i64 win = SYS(SYS_WIN_CREATE, 64, 64, "t");
	CHECK(win > 0);
	char long_text[300];
	memset(long_text, 'p', sizeof long_text - 1), long_text[sizeof long_text - 1] = 0;
	CHECK(SYS(SYS_WIN_ABOUT, win, "/documents/a.txt") == 0);
	CHECK(SYS(SYS_WIN_ABOUT, win, long_text) == E_INVAL);
	CHECK(SYS(SYS_WIN_ABOUT, win, 0xFFFFFF8040800000) == E_FAULT);
	CHECK(SYS(SYS_WIN_ABOUT, 0, "x") == E_BADF);
	CHECK(SYS(SYS_WIN_ABOUT, 1000000, "x") == E_BADF);
	// Another program's window is not its to change: the window here belongs to this one.
	char id[16];
	fmt(id, sizeof id, "%d", (int)win);
	CHECK(start("/programs/broken", "about", id) == 0);
	CHECK(SYS(SYS_WIN_CLOSE, win) == 0);
	CHECK(SYS(SYS_WIN_ABOUT, win, "x") == E_BADF);

	// The record of what went wrong: a bad pointer and a wild count are refused.
	static struct sz_record rec[EVENTS_MAX];
	CHECK(SYS(SYS_EVENTS, rec, EVENTS_MAX) > 0);
	CHECK(SYS(SYS_EVENTS, 0xFFFFFF8040800000, 4) == E_FAULT);
	CHECK(SYS(SYS_EVENTS, rec, EVENTS_MAX + 1) == E_INVAL);
	CHECK(SYS(SYS_EVENTS, rec, ~0ull) == E_INVAL);

	// Files, their older versions, and paths.
	CHECK(SYS(SYS_MKDIR, "/sinama") == 0 || stat("/sinama", &st) >= 0);
	CHECK(write_file("/sinama/a", "bir", 3) == 0);
	CHECK(write_file("/sinama/../sinama/./a", "iki", 3) == 0);
	CHECK(SYS(SYS_HISTORY, "/sinama/a", h, 4) >= 2);
	CHECK(SYS(SYS_RESTORE, "/sinama/a", h[1].seq) == 0);
	big = read_file("/sinama/a", NULL);
	CHECK(big && !strcmp(big, "bir"));
	CHECK(SYS(SYS_REMOVE, "/sinama") == E_NOTEMPTY);
	CHECK(write_file("/yok/a", "x", 1) == E_NOENT);
	CHECK(write_file("/programs/a", "x", 1) == E_PERM);
	CHECK(open("/yok", O_READ) == E_NOENT);
	CHECK(SYS(SYS_REMOVE, "/sinama/a") == 0 && SYS(SYS_REMOVE, "/sinama") == 0);

	// A program that starts with SPAWN_DOCS writes only under the documents, and so does
	// its child. Without the flag the same program may write the settings.
	struct sz_stat none;
	CHECK(spawn_as("settings", 0) == 1 && stat("/settings/docs.txt", &none) < 0);
	CHECK(spawn_as("settings", SPAWN_DOCS) == 0 && stat("/settings/docs.txt", &none) < 0);
	CHECK(spawn_as("child", SPAWN_DOCS) == 0 && stat("/settings/docs.txt", &none) < 0);
	CHECK(spawn_as("documents", SPAWN_DOCS) == 0);
	CHECK(spawn_as("documents", 0) == 0);
	// What a program writes in a layer over the files stays there, and nobody gets into a layer
	// of somebody else, or writes past it through an open file.
	struct sz_change ch;
	int layer = (int)SYS(SYS_LAYER, LAYER_NEW), other = layer == 1 ? 2 : 1;
	CHECK(layer > 0);
	CHECK(spawn_as("settings", SPAWN_IN(layer)) == 1 && stat("/settings/docs.txt", &none) < 0);
	CHECK(SYS(SYS_LAYER, LAYER_LIST, layer, 0, &ch) == E_NOENT);  // It has removed its file again.
	CHECK(SYS(SYS_LAYER, LAYER_LIST, other, 0, &ch) == E_INVAL && SYS(SYS_LAYER, LAYER_KEEP, other) == E_INVAL && SYS(SYS_LAYER, LAYER_DROP, 99) == E_INVAL);
	CHECK(spawn("/programs/broken", (const char *[]){"broken", "settings", NULL}, (int[]){-1, -1, -1}, SPAWN_IN(other)) == E_PERM);
	CHECK(SYS(SYS_LAYER, LAYER_ENTER, layer) == 0 && write_file("/documents/in_layer.txt", "x", 1) == 0 && stat("/documents/in_layer.txt", &none) == 0);
	CHECK(SYS(SYS_LAYER, LAYER_KEEP, layer) == E_AGAIN && SYS(SYS_LAYER, LAYER_NEW) == E_PERM);
	CHECK(SYS(SYS_LAYER, LAYER_LEAVE, layer) == 0 && stat("/documents/in_layer.txt", &none) < 0);
	CHECK(SYS(SYS_LAYER, LAYER_LIST, layer, 0, &ch) == 0 && !strcmp(ch.path, "/documents/in_layer.txt") && ch.before == KIND_NONE && ch.after == KIND_FILE);
	int past = open("/documents/past.txt", O_WRITE);
	CHECK(past >= 0 && spawn("/programs/broken", (const char *[]){"broken", "settings", NULL}, (int[]){past, -1, -1}, SPAWN_IN(layer)) == E_PERM);
	close(past), SYS(SYS_REMOVE, "/documents/past.txt");
	CHECK(SYS(SYS_LAYER, LAYER_DROP, layer) == 0 && SYS(SYS_LAYER, LAYER_LIST, layer, 0, &ch) == E_INVAL);
	// A program without the right to start others cannot say that a person asked for its work.
	CHECK(spawn_as("cause", 0) == 0);
	// Nor may it get a file that it writes through, whatever path that file has.
	int wfd = open("/documents/docs_fd.txt", O_WRITE);
	CHECK(wfd >= 0);
	CHECK(spawn("/programs/broken", (const char *[]){"broken", "settings", NULL}, (int[]){wfd, -1, -1}, SPAWN_DOCS) == E_PERM);
	close(wfd);
	SYS(SYS_REMOVE, "/documents/docs_fd.txt");

	// A program from the disk can only touch the file that it is opened with.
	u64 size = 0;
	SYS(SYS_MKDIR, "/sinama");
	big = read_file("/programs/broken", &size);
	CHECK(big && write_file("/sinama/program", big, size) == 0);
	free(big);
	// The name of a part of the system gives it no more memory.
	CHECK(SYS(SYS_RENAME, "/sinama/program", "/sinama/browser") == 0);
	int named = spawn("/sinama/browser", (const char *[]){"broken", "loop", NULL}, (int[]){-1, -1, -1}, 0);
	static struct sz_proc all[64];
	i64 seen = SYS(SYS_PROCS, all, 64);
	int held = 0;
	for (i64 i = 0; i < seen; i++)
		held |= all[i].pid == named && all[i].limit == 48 * 256;
	CHECK(named > 0 && held);
	SYS(SYS_KILL, named), SYS(SYS_WAIT, named, 1000);
	CHECK(SYS(SYS_RENAME, "/sinama/browser", "/sinama/program") == 0);
	CHECK(write_file("/sinama/acik", "acik", 4) == 0 && write_file("/sinama/gizli", "gizli", 5) == 0);
	int step = start("/sinama/program", "/sinama/acik", NULL);
	if (step)
		print("HATA izin: adım %d\n", step), bad++;
	big = read_file("/sinama/acik", NULL);
	CHECK(big && !strcmp(big, "yazdim"));
	big = read_file("/sinama/gizli", NULL);
	CHECK(big && !strcmp(big, "gizli"));
	CHECK(SYS(SYS_POWER, POWER_OFF) == E_PERM);
	CHECK(SYS(SYS_REMOVE, "/sinama/program") == 0 && SYS(SYS_REMOVE, "/sinama/acik") == 0);
	CHECK(SYS(SYS_REMOVE, "/sinama/gizli") == 0 && SYS(SYS_REMOVE, "/sinama") == 0);

	// Pipes.
	CHECK(SYS(SYS_PIPE, fd) == 0 && write(fd[1], "selam", 5) == 5);
	CHECK(read(fd[0], s, sizeof s) == 5 && !memcmp(s, "selam", 5));
	close(fd[1]);
	CHECK(read(fd[0], s, sizeof s) == 0);
	close(fd[0]);

	// Vector registers survive while other programs run.
	double x = 1.5;
	asm volatile("fmov d8, %d0" : : "w"(x) : "v8");
	for (int i = 0; i < 20; i++)
		CHECK(run("nothing", 0) == 0);
	asm volatile("fmov %d0, d8" : "=w"(x));
	CHECK(x == 1.5);

	// What a program took comes back when it ends.
	SYS(SYS_INFO, &a);
	for (int i = 0; i < 100; i++)
		run("nothing", 0);
	SYS(SYS_INFO, &b);
	CHECK(a.mem_free - b.mem_free < 65536 || b.mem_free > a.mem_free);

	// With several processors two programs run at the same moment. This one runs
	// while it looks, so a second one that runs is on another processor.
	static struct sz_proc list[64];
	int p = spawn("/programs/broken", (const char *[]){"broken", "loop", NULL}, (int[]){-1, -1, -1}, 0), both = 0;
	for (u64 end = now_us() + (a.cpus > 1 ? 3000000 : 100000); !both && now_us() < end;) {
		i64 n = SYS(SYS_PROCS, list, 64);
		for (i64 i = 0; i < n; i++)
			both |= list[i].pid == p && list[i].state == PROC_RUNNING;
	}
	CHECK(both == (a.cpus > 1));
	SYS(SYS_KILL, p);
	CHECK(SYS(SYS_WAIT, p, -1) == 137);

	// A program that asks for memory without end is stopped at its limit. The others
	// still get memory, and can still start while it holds what it got.
	static struct sz_proc mine_list[64];
	int g = spawn("/programs/broken", (const char *[]){"broken", "greedy", NULL}, (int[]){-1, -1, -1}, 0);
	struct sz_proc gr = {0};
	for (int i = 0; i < 300 && gr.state != PROC_SLEEPING; i++) {
		i64 n = SYS(SYS_PROCS, mine_list, 64);
		for (i64 k = 0; k < n; k++)
			if (mine_list[k].pid == g)
				gr = mine_list[k];
		SYS(SYS_SLEEP, 10);
	}
	CHECK(gr.state == PROC_SLEEPING && gr.limit > 0 && gr.pages <= gr.limit && gr.pages + 256 > gr.limit);
	CHECK(run("nothing", 0) == 0);
	CHECK(SYS(SYS_WAIT, g, -1) == 0);

	// Programs that wake each other go first, but not always: another one still gets its turn.
	int chat = spawn("/programs/broken", (const char *[]){"broken", "chatter", NULL}, (int[]){-1, -1, -1}, 0);
	SYS(SYS_SLEEP, 50);
	int calm = spawn("/programs/broken", (const char *[]){"broken", "nothing", NULL}, (int[]){-1, -1, -1}, 0);
	CHECK(SYS(SYS_WAIT, calm, 5000) == 0);
	SYS(SYS_KILL, chat);
	CHECK(SYS(SYS_WAIT, chat, -1) == 137);
	SYS(SYS_SLEEP, 50);

	// Two hundred rounds of starting, allocating, and stopping leave the memory as it was.
	SYS(SYS_INFO, &a);
	for (int i = 0; i < 200; i++) {
		CHECK(run("nothing", 0) == 0);
		CHECK(run("grab", 0) == 0);
		CHECK(run("loop", 2) == 0);
	}
	SYS(SYS_INFO, &b);
	CHECK(a.mem_free - b.mem_free < 65536 || b.mem_free > a.mem_free);

	// A program that starts programs without end is stopped by how many it may have
	// in all. Here the tree holds this program, the one it started, and 30 others.
	CHECK(spawn_as("fork", 0) == 30);

	// Threads work together, and are gone with their program. When one of them
	// does something forbidden, all of them end.
	SYS(SYS_INFO, &a);
	CHECK(run("threads", 0) == 0);
	for (int i = 0; i < 10; i++)
		CHECK(run("leave", 0) == 0);
	CHECK(run("wild", 0) == 137);
	SYS(SYS_INFO, &b);
	CHECK(a.procs == b.procs && (a.mem_free - b.mem_free < 65536 || b.mem_free > a.mem_free));
	CHECK(SYS(SYS_HOLD, 0x10, 0, 1) == E_FAULT && SYS(SYS_RELEASE, 1) == E_FAULT);

	// Three times as many workers as processors, all at once.
	int w[24], nw = MIN(24, (int)a.cpus * 3);
	for (int i = 0; i < nw; i++) {
		fmt(s, sizeof s, "%c", 'a' + i);
		w[i] = spawn("/programs/broken", (const char *[]){"broken", "work", s, NULL}, (int[]){-1, -1, -1}, 0);
	}
	for (int i = 0; i < nw; i++) {
		int r = (int)SYS(SYS_WAIT, w[i], -1);
		if (r)
			print("ERROR worker %d: step %d\n", i, r), bad++;
	}

	// The clock moves, and sleeping sleeps.
	u64 t = now_us();
	sleep_ms(50);
	CHECK(now_us() - t >= 50000);

	print(bad ? "selftest: %d errors\n" : "selftest: everything works\n", bad);
	return bad != 0;
}
