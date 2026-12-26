// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Rules that come from outside the kernel and decide who gets the processor first.
// The assistant may write them. The kernel does not trust a rule, it tries it.
//
// A rule is a short list of lines, "who" and how many points. It has no loop, no
// address and no way to write anything, so it can neither hang the kernel nor read
// memory. All it can do is to change the order among programs that could run anyway.
//
// These limits hold for each rule, and no rule can change them:
//   - A program that has waited for OLD_US goes before all others.
//   - A program that woke up still goes before those that only compute.
//   - The rule is left out in some slices of time. There the kernel sees how the same
//     programs do without it, at the same load. If the ones that the rule does not lift
//     wait much longer with it than without it, the rule is thrown away.
//   - It is not kept over a restart, so a restart is always a way out.
//
// Instead of lines, the kernel can be given a part of itself, written in a small C and
// made into steps by a program (user/cpart.c). It takes the place of the rule and has the
// same limits. It counts and compares as it likes, in at most 500 steps (part.c). A part
// that makes a mistake is thrown away at once. It may lift any program at any time, so the
// kernel compares each program with itself: a single one that waits much longer is enough,
// and cannot hide behind an average. One of many programs has bad luck now and then, so
// a small difference has to show up for the same program in two rounds, one after the other.
//
// A part can also say how fast a program uses the network. There it can only slow down: it
// opens no connection and gives no right, and no program gets less than PACE_LEAST. What
// the person asked to be slow is slow on purpose, so the comparison is not made for it.
#include "kernel.h"

#define SLOT_US 250000ull       // For this long the rule is either on or left out.
#define ROUND_US 8000000ull     // After this long the kernel compares.
#define OLD_US 100000ull
#define ENOUGH 20               // Fewer waits than this on one side prove nothing.
#define LONGEST_US 50000ull     // Nobody keeps a processor longer in one piece.
#define PLAIN_US 50000          // A program that waits this much longer needs no second look.
#define SPARE_US 1000           // A difference below this is felt by nobody.

static struct sz_rules now;     // What SYS_RULE gives to a program that asks.
static struct sz_part part;
static u64 round_start;
static u64 sum[2];              // Waits without the rule, and with it.
static u32 count[2];
static struct { int pid; u32 n[2]; u64 us[2]; } each[NPROC];  // The same for each program, under a part.
static int suspect;             // The program that waited longer in the round before.
static int front;               // The process whose window has the keyboard.

void rule_front(int pid) { front = pid; }

static void new_round(u64 t)
{
	round_start = t;
	sum[0] = sum[1] = count[0] = count[1] = 0;
	memset(each, 0, sizeof each);
}

// Is the rule on in this slice? On trial it is on half of the time. Afterwards it is
// left out in one slice of eight, so the comparison never ends.
int rule_on(u64 t)
{
	if (!now.n && !now.part)
		return 0;
	u64 slot = (t - round_start) / SLOT_US;
	return now.state == RULE_TRIAL ? (int)(slot & 1) : (slot & 7) != 0;
}

static int points_of(const struct proc *p, u64 t)
{
	int k = 0;
	for (u32 i = 0; i < now.n; i++) {
		const struct sz_rule *r = &now.r[i];
		int yes = 0;
		switch (r->who) {
		case RULE_NAME: yes = !strcmp(p->name, r->name); break;
		case RULE_FRONT: yes = memory_of((struct proc *)p)->pid == front; break;
		case RULE_WAITED: yes = t - p->ready_at > (u64)r->more * 1000; break;
		case RULE_MEMORY: yes = p->pages > r->more * (u32)((1 << 20) / PAGE); break;
		}
		if (yes)
			k += r->points;
	}
	return k;
}

// The name is of the program that had to wait.
static void throw_away(u32 fault, i64 us, const char *who)
{
	event_add(EVT_RULE, fault, 0, "kernel", us, who);
	now.n = now.part = now.paces = 0, now.state = RULE_DROPPED, now.fault = fault;
}

// How much each program moves over the network. What a program started works for it, so the
// browser and the one that fetches its pages are one. A command in the shell is its own.
#define PACE_LEAST 16  // KB a second.
#define SEC 1000000ull
static struct moves { int pid; u64 all, next, sec; u32 now, last; } moves[NPROC];

static struct proc *works_for(struct proc *p)
{
	p = memory_of(p);
	for (int i = 0; i < NPROC && p->parent; i++) {
		struct proc *up = NULL;
		for (int k = 0; k < NPROC && !up; k++)
			if (procs[k].pid == p->parent && procs[k].state != PROC_FREE && procs[k].state != PROC_ZOMBIE)
				up = memory_of(&procs[k]);
		if (!up || !strcmp(up->name, "shell") || !strcmp(up->name, "terminal") || !strcmp(up->name, "desktop"))
			break;
		p = up;
	}
	return p;
}

static void this_second(struct moves *m, u64 t)
{
	if (m->sec != t / SEC)
		m->last = m->sec + 1 == t / SEC ? m->now : 0, m->now = 0, m->sec = t / SEC;
}

static i64 busy_beside(const struct moves *me)
{
	u64 n = 0, t = now_us();
	for (int i = 0; i < NPROC; i++) {
		this_second(&moves[i], t);
		if (&moves[i] != me)
			n += MAX(moves[i].last, moves[i].now);
	}
	return (i64)(n >> 10);
}

// Asks the part. After a mistake it is gone, and the answer is `other`.
static i64 ask_part(u32 at, const struct proc *p, u64 waited, i64 other)
{
	const struct proc *team = memory_of((struct proc *)p);
	const struct moves *m = &moves[team - procs];
	i64 in[PI_COUNT] = {team->pid == front, p->woke, (i64)(waited / 1000), team->pages / ((1 << 20) / PAGE), (i64)(p->cpu_us / 1000), team->threads, (i64)(now_us() / 1000),
			    m->pid == team->pid ? (i64)(m->all >> 10) : 0, at == part.pace ? busy_beside(m) : 0}, out = other;
	int fault = part_run(&part, at, in, p->name, part.keep, &out);
	if (fault)
		throw_away((u32)fault, 0, "");
	return fault ? other : out;
}

// Higher goes first.
int rule_points(const struct proc *p, u64 t)
{
	if (t - p->ready_at > OLD_US)
		return 1 << 20;
	if (!now.part)
		return now.n ? points_of(p, t) : 0;
	return part.order == PART_NONE ? 0 : (int)MAX(MIN(ask_part(part.order, p, t - p->ready_at, 0), 100), -100);
}

int rule_go_on(const struct cpu *c)
{
	u64 t = now_us(), had = t - c->slice_start;
	if (!now.part || part.slice == PART_NONE || c->run == &c->idle || had >= LONGEST_US || !rule_on(t))
		return 0;
	return (i64)had < ask_part(part.slice, c->run, 0, 0) * 1000;
}

static struct moves *moves_of(struct proc *p)
{
	struct moves *m = &moves[p - procs];
	if (m->pid != p->pid)
		memset(m, 0, sizeof *m), m->pid = p->pid;
	return m;
}

int pace_held(void) { return now.part && part.pace != PART_NONE; }

int pace_wait(void)
{
	for (u64 t; pace_held();) {
		struct moves *m = moves_of(works_for(cur));
		if ((t = now_us()) >= m->next)
			break;
		int e = sleep_on(m, MIN(m->next, t + SEC / 4));  // The part may be gone before that.
		if (e)
			return e;
	}
	return 0;
}

void pace_moved(u64 bytes)
{
	struct proc *p = works_for(cur);
	struct moves *m = moves_of(p);
	u64 t = now_us();
	this_second(m, t);
	m->all += bytes, m->now += (u32)bytes;
	i64 kb = pace_held() ? ask_part(part.pace, p, 0, 0) : 0;
	m->next = kb ? MAX(m->next, t) + bytes * SEC / 1024 / (u64)MIN(MAX(kb, PACE_LEAST), 1 << 20) : 0;
}

static void judge(u64 t)
{
	if (now.paces) {  // It touches no order, so there is nothing to compare.
		now.state = RULE_KEPT, round_start = t;
		return;
	}
	u64 without = count[0] ? sum[0] / count[0] : 0, with = count[1] ? sum[1] / count[1] : 0;
	int known = count[0] >= ENOUGH && count[1] >= ENOUGH;
	if (known)
		now.without_us = (u32)without, now.with_us = (u32)with;
	const char *who = "";
	int pid = 0;
	for (int i = 0; now.part && i < NPROC; i++) {
		if (each[i].n[0] < ENOUGH || each[i].n[1] < ENOUGH || each[i].pid != procs[i].pid)
			continue;
		u64 w0 = each[i].us[0] / each[i].n[0], w1 = each[i].us[1] / each[i].n[1];
		if (w1 > 2 * w0 + SPARE_US && (!who[0] || w1 - w0 > with - without))
			without = w0, with = w1, who = procs[i].name, pid = each[i].pid;
	}
	if (who[0])
		now.without_us = (u32)without, now.with_us = (u32)with;
	if (pid && pid != suspect && with - without < PLAIN_US) {
		suspect = pid, now.state = RULE_TRIAL;
		new_round(t);
		return;
	}
	suspect = 0;
	if ((known && !now.part && with > 2 * without + SPARE_US) || who[0]) {
		throw_away(0, (i64)(with - without), who);
	} else if (now.state == RULE_TRIAL) {
		now.state = RULE_KEPT;
	}
	new_round(t);
}

// The scheduler tells how long a program that woke up had to wait. Only those that the
// rule does not lift count: the others are meant to be faster.
void rule_waited(const struct proc *p, u64 t)
{
	if (!now.n && !now.part)
		return;
	if (now.part || points_of(p, t) <= 0) {
		int on = rule_on(t);
		sum[on] += t - p->ready_at, count[on]++;
		int i = (int)(p - procs);
		if (each[i].pid != p->pid)
			memset(&each[i], 0, sizeof each[i]), each[i].pid = p->pid;
		each[i].us[on] += t - p->ready_at, each[i].n[on]++;
	}
	if (t - round_start >= ROUND_US)
		judge(t);
}

// Without lines it takes the rule away.
i64 rule_set(const struct sz_rule *r, u64 n)
{
	for (u64 i = 0; i < n; i++) {
		if (r[i].who > RULE_MEMORY || r[i].points < -100 || r[i].points > 100 || !r[i].points)
			return E_INVAL;
		if (r[i].more > 1 << 20 || r[i].name[sizeof r[i].name - 1])
			return E_INVAL;
	}
	memset(&now, 0, sizeof now);
	memcpy(now.r, r, n * sizeof *r);
	now.n = (u32)n, now.state = n ? RULE_TRIAL : RULE_NONE;
	new_round(now_us());
	return 0;
}

i64 rule_part(const struct sz_part *p)
{
	if (p->n > PART_CODE || (p->order == PART_NONE && p->slice == PART_NONE && p->pace == PART_NONE))
		return E_INVAL;
	// Before it decides anything it is run with made-up programs. What it would decide is
	// not used, and the numbers that it keeps start again afterwards.
	i64 keep[PART_KEEP], out;
	memcpy(keep, p->keep, sizeof keep);
	for (int i = 0; i < 64; i++) {
		i64 in[PI_COUNT] = {i & 1, i >> 1 & 1, i >> 2 & 1 ? i * 3 : 0, i, i * 1000, i & 8 ? 4 : 0, (i64)(now_us() / 1000), i * 100, i & 2 ? i * 9 : 0};
		u32 at = i % 3 == 2 ? p->pace : i % 3 ? p->slice : p->order;
		int fault = at == PART_NONE ? 0 : part_run(p, at, in, i >> 5 ? "model" : "chat", keep, &out);
		if (fault)
			return fault;
	}
	memset(&now, 0, sizeof now);
	part = *p;
	for (int i = 0; i < PART_NAMES; i++)
		part.name[i][sizeof part.name[i] - 1] = 0;
	part.title[sizeof part.title - 1] = 0;
	strlcpy(now.title, part.title, sizeof now.title);
	now.part = 1, now.state = RULE_TRIAL, suspect = 0;
	now.paces = p->order == PART_NONE && p->slice == PART_NONE;
	new_round(now_us());
	return 0;
}

const struct sz_rules *rule_now(void) { return &now; }
