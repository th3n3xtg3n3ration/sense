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
#include "kernel.h"

#define SLOT_US 250000ull       // For this long the rule is either on or left out.
#define ROUND_US 8000000ull     // After this long the kernel compares.
#define OLD_US 100000ull
#define ENOUGH 20               // Fewer waits than this on one side prove nothing.
#define SPARE_US 1000           // A difference below this is felt by nobody.

static struct sz_rules now;     // What SYS_RULE gives to a program that asks.
static u64 round_start;
static u64 sum[2];              // Waits without the rule, and with it.
static u32 count[2];
static int front;               // The process whose window has the keyboard.

void rule_front(int pid) { front = pid; }

static void new_round(u64 t)
{
	round_start = t;
	sum[0] = sum[1] = count[0] = count[1] = 0;
}

// Is the rule on in this slice? On trial it is on half of the time. Afterwards it is
// left out in one slice of eight, so the comparison never ends.
int rule_on(u64 t)
{
	if (!now.n)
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

// Higher goes first.
int rule_points(const struct proc *p, u64 t)
{
	return t - p->ready_at > OLD_US ? 1 << 20 : points_of(p, t);
}

static void judge(u64 t)
{
	u64 without = count[0] ? sum[0] / count[0] : 0, with = count[1] ? sum[1] / count[1] : 0;
	int known = count[0] >= ENOUGH && count[1] >= ENOUGH;
	if (known)
		now.without_us = (u32)without, now.with_us = (u32)with;
	if (known && with > 2 * without + SPARE_US) {
		event_add(EVT_RULE, 0, 0, "kernel", (i64)(with - without), "");
		now.n = 0, now.state = RULE_DROPPED;
	} else if (now.state == RULE_TRIAL) {
		now.state = RULE_KEPT;
	}
	new_round(t);
}

// The scheduler tells how long a program that woke up had to wait. Only those that the
// rule does not lift count: the others are meant to be faster.
void rule_waited(const struct proc *p, u64 t)
{
	if (!now.n)
		return;
	if (points_of(p, t) <= 0) {
		int on = rule_on(t);
		sum[on] += t - p->ready_at, count[on]++;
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

const struct sz_rules *rule_now(void) { return &now; }
