// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// What went wrong, kept for the assistant and for the command events. The last
// 64 are in a ring. The same event of the same program is counted instead of
// stored again, so one program that fails again and again cannot push out the
// others. A program that is started again is the same program: its process
// number is the latest one. Events are only recorded inside the kernel, which
// holds its one lock, so nothing here needs a lock of its own. Nothing here
// allocates.
#include "kernel.h"

struct event {
	struct sz_record r;
	u64 seq;  // Larger is newer.
	int used;
};
static struct event evs[EVENTS_MAX];
static u64 seq;

// Records one event of the program called name, run as the process pid. The text is copied.
void event_add(u32 kind, u32 sub, int pid, const char *name, i64 num, const char *text)
{
	struct event *slot = NULL;
	if (proc_ghost(pid))
		return;
	for (int i = 0; i < EVENTS_MAX; i++) {
		struct event *e = &evs[i];
		if (e->used && e->r.kind == kind && e->r.sub == sub && e->r.num == num && !strcmp(e->r.name, name) &&
		    !strcmp(e->r.text, text)) {
			e->r.count++;
			e->r.pid = (u32)pid;
			e->r.unix_s = now_unix();
			e->seq = ++seq;
			return;
		}
		// The first free place, or else the oldest event.
		if (!slot || (!e->used && slot->used) || (e->used == slot->used && e->seq < slot->seq))
			slot = e;
	}
	slot->r = (struct sz_record){.unix_s = now_unix(), .num = num, .kind = kind, .sub = sub, .pid = (u32)pid, .count = 1};
	strlcpy(slot->r.name, name, sizeof slot->r.name);
	strlcpy(slot->r.text, text, sizeof slot->r.text);
	slot->used = 1, slot->seq = ++seq;
}

// Records an event of the process that runs now, or of the kernel before any runs.
void event_here(u32 kind, u32 sub, i64 num, const char *text)
{
	struct cpu *c = this_cpu();  // Still zero before the first processor starts.
	struct proc *p = c ? c->run : NULL;
	if (p && p->name[0])
		event_add(kind, sub, p->pid, p->name, num, text);
	else
		event_add(kind, sub, 0, "kernel", num, text);
}

// Copies the newest event that is older than *before, and sets *before to its
// number. Starting from ~0, the calls go from the newest to the oldest. Returns 0
// when there is no such event.
int event_next(u64 *before, struct sz_record *out)
{
	struct event *best = NULL;
	for (int i = 0; i < EVENTS_MAX; i++)
		if (evs[i].used && evs[i].seq < *before && (!best || evs[i].seq > best->seq))
			best = &evs[i];
	if (!best)
		return 0;
	*out = best->r;
	*before = best->seq;
	return 1;
}
