// Tries the system from the inside. Started as "bozuk" it misbehaves on
// purpose, to show that the rest of the system does not care.
#include "sezgi.h"

static int bad;
#define CHECK(c) do { if (!(c)) { print("HATA satır %d: %s\n", __LINE__, #c); bad++; } } while (0)

static int break_things(int c, char **v)
{
	const char *how = c > 1 ? v[1] : "bos";
	if (!strcmp(how, "cekirdek"))
		*(volatile u64 *)0xFFFFFF8040400000 = 1;
	else if (!strcmp(how, "kod"))
		*(volatile u32 *)(u64)&break_things = 0;
	else if (!strcmp(how, "yigin")) {
		static u32 page[1024] = {0xD65F03C0};
		((void (*)(void))(u64)page)();
	} else if (!strcmp(how, "dongu"))
		for (;;)
			;
	else if (strcmp(how, "hicbir"))
		*(volatile int *)8 = 1;
	return 0;
}

static int run(const char *how, i64 ms)
{
	int p = spawn("/program/bozuk", (const char *[]){"bozuk", how, NULL}, (int[]){-1, -1, -1}, 0);
	if (!ms)
		return (int)SYS(SYS_WAIT, p, -1);
	i64 r = SYS(SYS_WAIT, p, ms);
	SYS(SYS_KILL, p);
	return r == E_AGAIN && SYS(SYS_WAIT, p, -1) == 137 ? 0 : 1;
}

int main(int c, char **v)
{
	struct sz_stat st;
	struct sz_info a, b;
	struct sz_version h[4];
	int fd[2];
	char s[64], *big;
	if (!strcmp(v[0], "bozuk"))
		return break_things(c, v);

	// A program cannot reach outside itself, and an endless loop holds nobody up.
	CHECK(run("bos", 0) == 139);
	CHECK(run("cekirdek", 0) == 139);
	CHECK(run("kod", 0) == 139);
	CHECK(run("yigin", 0) == 139);
	CHECK(run("dongu", 60) == 0);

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
	CHECK(write_file("/program/a", "x", 1) == E_PERM);
	CHECK(open("/yok", O_READ) == E_NOENT);
	CHECK(SYS(SYS_REMOVE, "/sinama/a") == 0 && SYS(SYS_REMOVE, "/sinama") == 0);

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
		CHECK(run("hicbir", 0) == 0);
	asm volatile("fmov %d0, d8" : "=w"(x));
	CHECK(x == 1.5);

	// What a program took comes back when it ends.
	SYS(SYS_INFO, &a);
	for (int i = 0; i < 100; i++)
		run("hicbir", 0);
	SYS(SYS_INFO, &b);
	CHECK(a.mem_free - b.mem_free < 65536 || b.mem_free > a.mem_free);

	// The clock moves, and sleeping sleeps.
	u64 t = now_us();
	sleep_ms(50);
	CHECK(now_us() - t >= 50000);

	print(bad ? "sinama: %d hata\n" : "sinama: hepsi geçti\n", bad);
	return bad != 0;
}
