// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "assistant.h"

int zeka_there(void)
{
	struct sz_info i;
	return SYS(SYS_INFO, &i) >= 0 && (i.model_mb || i.away_mb);
}

static int start(struct zeka *z)
{
	int fd[2];
	if (z->pid)
		return 1;
	if (SYS(SYS_DIAL, fd) < 0)
		return 0;
	z->to = fd[0], z->from = fd[1], z->pid = 1;
	return 1;
}

static void lost(struct zeka *z)
{
	close(z->to), close(z->from);
	free(z->out);
	z->pid = z->busy = 0, z->out = NULL;
	z->trouble = N("Zekâ durdu. Bir daha dene.");
}

// The model may be busy with somebody else, so a question is sent bit by bit, as
// there is room in the pipe. Nobody ever waits inside a write.
static int pump(struct zeka *z)
{
	while (z->out && z->sent < z->size) {
		i64 waiting = SYS(SYS_POLL, z->to, 0);
		if (waiting < 0)
			return 0;
		u64 room = 8192 - (u64)waiting, n = MIN(room, z->size - z->sent);
		if (!n)
			return 1;
		if (write(z->to, z->out + z->sent, n) != (i64)n)
			return 0;
		z->sent += n;
	}
	free(z->out), z->out = NULL;
	return 1;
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
	u64 size = 1 + sizeof head;
	while (turns[head[0]])
		size += 4 + strlen(turns[head[0]++]);
	free(z->out);
	if (!(z->out = malloc(size))) {
		z->trouble = N("Bellek yetmedi");
		return 0;
	}
	char *p = z->out;
	*p++ = 'Q', memcpy(p, head, sizeof head), p += sizeof head;
	for (u32 i = 0; i < head[0]; i++) {
		u32 n = (u32)strlen(turns[i]);
		memcpy(p, &n, 4), memcpy(p + 4, turns[i], n), p += 4 + n;
	}
	z->size = size, z->sent = 0;
	if (!pump(z)) {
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
	if (!pump(z)) {
		lost(z);
		return 0;
	}
	i64 n = read_wait(z->from, h, 1, z->out ? MIN(wait_ms, 20) : wait_ms);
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
	if (z->busy && z->out) {  // It has not even got the whole question. A new line to it is simpler.
		lost(z);
		z->trouble = NULL;
		return;
	}
	if (z->busy && write(z->to, "x", 1) != 1)
		lost(z);
	while (z->busy)
		zeka_read(z, b, 1000);
	z->trouble = NULL;
}
