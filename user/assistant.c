#include "assistant.h"

int zeka_there(void)
{
	struct sz_info i;
	return SYS(SYS_INFO, &i) >= 0 && i.model_mb;
}

static int start(struct zeka *z)
{
	int down[2], up[2];
	if (z->pid)
		return 1;
	if (SYS(SYS_PIPE, down) < 0)
		return 0;
	if (SYS(SYS_PIPE, up) < 0) {
		close(down[0]), close(down[1]);
		return 0;
	}
	const char *argv[] = {"model", NULL};
	z->pid = spawn("/programs/model", argv, (int[]){down[0], up[1], 2}, 0);
	close(down[0]), close(up[1]);
	if (z->pid < 0) {
		close(down[1]), close(up[0]);
		z->pid = 0;
		return 0;
	}
	z->to = down[1], z->from = up[0];
	return 1;
}

static void lost(struct zeka *z)
{
	close(z->to), close(z->from);
	z->pid = z->busy = 0;
	z->trouble = N("Zekâ durdu. Bir daha dene.");
}

int zeka_ask(struct zeka *z, const char *const *turns, int most, int heat)
{
	z->trouble = NULL, z->percent = 0;
	if (z->busy)
		zeka_stop(z);
	if (!start(z)) {
		z->trouble = N("Zekâ başlatılamadı");
		return 0;
	}
	u32 head[3] = {0, (u32)most, (u32)heat};
	while (turns[head[0]])
		head[0]++;
	int ok = write(z->to, "Q", 1) == 1 && write(z->to, head, sizeof head) == sizeof head;
	for (u32 i = 0; ok && i < head[0]; i++) {
		u32 n = (u32)strlen(turns[i]);
		ok = write(z->to, &n, 4) == 4 && write(z->to, turns[i], n) == (i64)n;
	}
	if (!ok) {
		lost(z);
		return 0;
	}
	return z->busy = 1;
}

int zeka_read(struct zeka *z, char *out, int wait_ms)
{
	u8 h[2];
	if (!z->busy)
		return 0;
	i64 n = read_wait(z->from, h, 1, wait_ms);
	if (n == E_TIMEOUT)
		return 0;
	if (n != 1 || read(z->from, h + 1, 1) != 1) {
		lost(z);
		return 0;
	}
	if (h[0] == 'P')
		z->percent = h[1];
	else if (h[0] == 'T')
		for (int k = 0; k < h[1] && k < 64; k += (int)n)
			if ((n = read(z->from, out + k, (u64)(h[1] - k))) <= 0) {
				lost(z);
				return 0;
			}
	if (h[0] == 'T')
		return h[1];
	if (h[0] == 'L')
		z->trouble = N("Bu, bir seferde okuyabileceğimden uzun");
	if (h[0] == 'M')
		z->trouble = N("Bellek yetmedi");
	if (h[0] != 'P')
		z->busy = 0;
	return 0;
}

void zeka_stop(struct zeka *z)
{
	char b[65];
	if (z->busy && write(z->to, "x", 1) != 1)
		lost(z);
	while (z->busy)
		zeka_read(z, b, 1000);
	z->trouble = NULL;
}
