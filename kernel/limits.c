// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// What the person has taken away from a program. A limit is a line in fixed words, such as
// "browser net wikipedia.org", and it can only take away: what a program may do at all is in the
// table of rights.c, which nothing changes. So neither a mistake of the model nor a sentence from
// a page can give a program more than the system gave it.
//
// What a limited program starts is limited in the same way. Only the kernel writes the file.
#include "kernel.h"

#define FILE_LIMITS "/settings/rights"
static struct sz_limit limits[LIMITS_MAX];  // Without a name, the place is free.

static struct sz_limit *limit_for(const char *name)
{
	for (int i = 0; i < LIMITS_MAX; i++)
		if (limits[i].name[0] && !strcmp(limits[i].name, name))
			return &limits[i];
	return NULL;
}

// Takes away more, from what is left. Two different hosts leave none.
static void narrow(u32 *off, char host[64], u32 more, const char *only)
{
	*off |= more;
	if (only[0] && host[0] && strcmp(host, only))
		*off |= OFF_NET;
	if (only[0])
		strlcpy(host, only, 64);
}

// Puts together what holds for a process: where it comes from, and what the person took from it.
static void combine(struct proc *p)
{
	const struct sz_limit *l = limit_for(p->name);
	p->off = p->off_from, p->limit = p->most;
	strlcpy(p->host, p->host_from, sizeof p->host);
	if (!l)
		return;
	narrow(&p->off, p->host, l->off, l->host);
	if (l->mb)
		p->limit = MIN(p->limit, l->mb * (u32)((1 << 20) / PAGE));
}

// Of an installed program, what its file does not ask for counts as taken away.
void limits_start(struct proc *p, const struct proc *from, const struct sz_install *in)
{
	p->off_from = from->off;
	strlcpy(p->host_from, from->host, sizeof p->host_from);
	if (in)
		narrow(&p->off_from, p->host_from, in->off, in->host);
	combine(p);
}

int limits_get(int i, struct sz_limit *out)
{
	for (int k = 0; k < LIMITS_MAX; k++)
		if (limits[k].name[0] && !i--) {
			*out = limits[k];
			return 0;
		}
	return E_NOENT;
}

// The programs that a person needs to take a limit away again have none themselves.
static int needed(const char *name)
{
	static const char *const N[] = {"kernel", "desktop", "shell", "rights", "model", "selftest"};
	for (u64 i = 0; i < sizeof N / sizeof *N; i++)
		if (!strcmp(name, N[i]))
			return 1;
	return 0;
}

static int fine(const struct sz_limit *l)
{
	char path[PATH_MAX] = "/programs/";
	if (l->name[sizeof l->name - 1] || l->host[sizeof l->host - 1] || !l->name[0] || l->off & ~(u32)OFF_ALL)
		return 0;
	strlcpy(path + 10, l->name, sizeof path - 10);
	return !needed(l->name) && (program_find(path) || install_find(path));
}

int limits_set(const struct sz_limit *l)
{
	static struct sz_limit was[LIMITS_MAX];
	if (!fine(l))
		return E_INVAL;
	memcpy(was, limits, sizeof was);
	struct sz_limit *at = limit_for(l->name);
	for (int i = 0; i < LIMITS_MAX && !at; i++)
		if (!limits[i].name[0])
			at = &limits[i];
	if (!at)
		return E_NOSPC;
	*at = *l;
	if (!l->off && !l->mb && !l->host[0])
		memset(at, 0, sizeof *at);
	int e = disk_sectors ? fs_write(FILE_LIMITS, limits, sizeof limits) : 0;
	if (e) {  // What would be forgotten at the next start is not promised now.
		memcpy(limits, was, sizeof limits);
		return e;
	}
	for (int i = 0; i < NPROC; i++)
		if (procs[i].state != PROC_FREE && procs[i].state != PROC_ZOMBIE && !strcmp(procs[i].name, l->name))
			combine(&procs[i]);
	return 0;
}

// The program is gone, and one with the same name later is another one.
void limits_forget(const char *name)
{
	struct sz_limit *l = limit_for(name);
	if (!l)
		return;
	memset(l, 0, sizeof *l);
	fs_write(FILE_LIMITS, limits, sizeof limits);
}

void limits_load(void)
{
	void *d = NULL;
	u64 n = 0;
	if (fs_read(FILE_LIMITS, 0, &d, &n))
		return;
	if (n == sizeof limits)
		memcpy(limits, d, n);
	kfree(d);
	for (int i = 0; i < LIMITS_MAX; i++)
		if (limits[i].name[0] && !fine(&limits[i]))
			memset(&limits[i], 0, sizeof *limits);
}

// Nobody writes, moves or removes the file but the kernel, and so it is not a part of a moment either.
int limits_file(const char *path)
{
	static const char P[] = "/settings/programs";
	return !strcmp(path, FILE_LIMITS) || next_file(path) || !strcmp(path, "/settings") || (!strncmp(path, P, sizeof P - 1) && (!path[sizeof P - 1] || path[sizeof P - 1] == '/'));
}

// May the process talk to this address? Questions to the name server are always allowed, else no
// name could be found. Several sites can share one address, and then the others there are reached too.
int limits_host(const struct proc *p, u32 ip, u32 port)
{
	if (p->off & OFF_NET)
		return 0;
	return !p->host[0] || (ip == net.dns && port == 53) || trail_is(ip, p->host);
}

// A question to the name server leaves the machine too, so a program that is held to one host may
// ask only for that one. Else it could send what it knows as a part of some other name.
int limits_ask(const struct proc *p, const u8 *b, u32 n)
{
	char name[128];
	u32 at = 12, k = 0;
	if (!p->host[0])
		return 1;
	if (n < 17 || b[4] || b[5] != 1)
		return 0;
	while (at < n && b[at]) {
		u32 len = b[at++];
		if (len > 63 || at + len >= n || k + len + 2 > sizeof name)
			return 0;
		if (k)
			name[k++] = '.';
		for (u32 i = 0; i < len; i++, at++)
			name[k++] = (char)(b[at] >= 'A' && b[at] <= 'Z' ? b[at] + 32 : b[at]);
	}
	name[k] = 0;
	return at + 5 == n && is_or_under(name, p->host);  // Nothing may come behind the question.
}
