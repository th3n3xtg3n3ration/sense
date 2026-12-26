// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Who read or changed which file, and what went to which address, with the sentence of the
// person that began it. The kernel cannot know a reason, and no model makes one up here: a
// program through which a person speaks gives the sentence to the kernel (SYS_CAUSE), and all
// that it starts carries the number of that sentence.
//
// It is kept in memory only, the oldest goes first, the person can empty it, and a private
// window leaves nothing in it. Everything runs under the one lock of the kernel.
#include "kernel.h"

#define CAUSES 64
#define NAMES 32
struct trace {
	struct sz_trace t;
	u64 seq;
};
static struct trace traces[TRAIL_MAX];
static struct { u32 id; char text[sizeof ((struct sz_trace *)0)->why]; } causes[CAUSES];
static struct { u32 ip; char name[64]; } names[NAMES];
static u32 next_cause, next_name;
static u64 seq;

// The number of a sentence. An empty one is no sentence: 0.
u32 trail_cause(const char *text)
{
	if (!text[0])
		return 0;
	u32 id = ++next_cause;
	causes[id % CAUSES].id = id;
	char *t = causes[id % CAUSES].text;
	strlcpy(t, text, sizeof causes->text);
	u64 n = strlen(t);
	if (text[n])  // It was cut, perhaps in the middle of a letter.
		while (n && ((u8)t[n - 1] & 0xC0) == 0x80)
			t[--n] = 0;
	if (n && text[n] && (u8)t[n - 1] >= 0xC0)
		t[n - 1] = 0;
	return id;
}

static void note(struct sz_trace t)
{
	struct trace *slot = &traces[0];
	if (cur->ghost)
		return;
	t.unix_s = now_unix(), t.pid = (u32)cur->pid, t.count = 1, t.cause = cur->cause;
	strlcpy(t.name, cur->name, sizeof t.name);
	for (int i = 0; i < TRAIL_MAX; i++) {
		struct trace *e = &traces[i];
		if (e->seq && e->t.kind == t.kind && e->t.cause == t.cause && e->t.port == t.port && (t.text[0] || e->t.ip == t.ip) &&
		    !strcmp(e->t.name, t.name) && !strcmp(e->t.text, t.text)) {
			// Bytes of one connection belong to one visit, however often the program writes.
			e->t.count++, e->t.out += t.out, e->t.in += t.in;
			e->t.unix_s = t.unix_s, e->t.pid = t.pid, e->seq = ++seq;
			return;
		}
		if (e->seq < slot->seq)
			slot = e;
	}
	slot->t = t, slot->seq = ++seq;
}

void trail_note(u32 kind, const char *path)
{
	struct sz_trace t = {.kind = kind};
	strlcpy(t.text, path, sizeof t.text);
	note(t);
}

void trail_net(u32 ip, u32 port, u64 out, u64 in)
{
	struct sz_trace t = {.kind = TRAIL_NET, .out = out, .in = in, .ip = ip, .port = port};
	for (int i = 0; i < NAMES && ip; i++)
		if (names[i].ip == ip)
			strlcpy(t.text, names[i].name, sizeof t.text);
	note(t);
}

int is_or_under(const char *name, const char *host)
{
	u64 n = strlen(name), h = strlen(host);
	return n >= h && !strcmp(name + n - h, host) && (n == h || name[n - h - 1] == '.');
}

int trail_is(u32 ip, const char *host)
{
	u32 parts[4] = {0}, k = 0, digits = 0;
	for (int i = 0; i < NAMES; i++)
		if (names[i].ip == ip && ip && is_or_under(names[i].name, host))
			return 1;
	for (const char *p = host; *p; p++) {  // Or the address itself, in numbers.
		if (*p == '.' && digits && k < 3)
			k++, digits = 0;
		else if (*p >= '0' && *p <= '9' && digits < 3)
			parts[k] = parts[k] * 10 + (u32)(*p - '0'), digits++;
		else
			return 0;
	}
	return k == 3 && digits && (parts[0] << 24 | parts[1] << 16 | parts[2] << 8 | parts[3]) == ip;
}

// The names of addresses, from the answers of the name server that pass through here. What
// the program itself says about an address is not asked.
void trail_names(const u8 *b, u32 n)
{
	char name[64];
	u32 k = 0, at = 12;
	if (n < 17 || (b[4] << 8 | b[5]) != 1)
		return;
	while (at < n && b[at]) {
		u32 l = b[at++];
		if (l > 63 || at + l > n || k + l + 2 > sizeof name)
			return;
		if (k)
			name[k++] = '.';
		for (; l; l--, at++) {
			if (b[at] <= ' ' || b[at] > '~')
				return;
			name[k++] = (char)(b[at] >= 'A' && b[at] <= 'Z' ? b[at] + 32 : b[at]);
		}
	}
	name[k] = 0, at += 5;
	if (cur->ghost && (!cur->host[0] || !is_or_under(name, cur->host)))  // A ghost leaves only the name that it is held to.
		return;
	for (int answers = b[6] << 8 | b[7]; k && answers--;) {
		while (at < n && b[at] && b[at] < 192)
			at += 1u + b[at];
		at += at < n && b[at] ? 2 : 1;
		if (at + 10 > n)
			return;
		u32 type = (u32)(b[at] << 8 | b[at + 1]), l = (u32)(b[at + 8] << 8 | b[at + 9]);
		at += 10;
		if (at + l > n)
			return;
		if (type == 1 && l == 4) {
			u32 ip = (u32)b[at] << 24 | (u32)b[at + 1] << 16 | (u32)b[at + 2] << 8 | b[at + 3];
			int i = 0;
			while (i < NAMES && names[i].ip != ip)
				i++;
			i = i < NAMES ? i : (int)(next_name++ % NAMES);
			names[i].ip = ip, strlcpy(names[i].name, name, sizeof names->name);
		}
		at += l;
	}
}

// Copies the newest entry that is older than *before. The calls go from the newest to the oldest.
int trail_next(u64 *before, struct sz_trace *out)
{
	struct trace *best = NULL;
	for (int i = 0; i < TRAIL_MAX; i++)
		if (traces[i].seq && traces[i].seq < *before && (!best || traces[i].seq > best->seq))
			best = &traces[i];
	if (!best)
		return 0;
	*before = best->seq, *out = best->t;
	if (out->cause && causes[out->cause % CAUSES].id == out->cause)
		strlcpy(out->why, causes[out->cause % CAUSES].text, sizeof out->why);
	return 1;
}

void trail_clear(void)
{
	memset(traces, 0, sizeof traces);
	memset(causes, 0, sizeof causes);
	memset(names, 0, sizeof names);
}
