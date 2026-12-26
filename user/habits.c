// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "habits.h"
#include "../mind/exp.h"

// A line is "26.12.2026 15:40 1798288800 /documents/notes.txt". The first two words are for the person.
static int parse(const char *l, u64 *when, int *hour, char *what)
{
	int sp = 0, n = 0;
	*when = 0, *hour = 0;
	for (; *l && *l != '\n' && sp < 3; l++) {
		if (*l == ' ')
			sp++;
		else if (*l >= '0' && *l <= '9' && sp == 2)
			*when = *when * 10 + (u64)(*l - '0');
		else if (*l >= '0' && *l <= '9' && sp == 1 && l[-1] == ' ')
			*hour = (*l - '0') * 10 + (l[1] >= '0' && l[1] <= '9' ? l[1] - '0' : 0);
	}
	while (*l && *l != '\n' && n < PATH_MAX - 1)
		what[n++] = *l++;
	what[n] = 0;
	return sp == 3 && n;
}

// Each opening counts, and half as much for each week that has passed. One at this time of the day counts
// three times, and one that came after what was opened last counts four times.
int habits_rank(const char *log, u64 now, int hour, const char *before, struct habit *out, int max)
{
	static struct habit all[HABITS_MAX];
	char what[PATH_MAX], last[PATH_MAX] = "";
	int n = 0, k = 0;
	for (const char *l = log; *l;) {
		u64 when;
		int h;
		if (parse(l, &when, &h, what)) {
			int away = h > hour ? h - hour : hour - h, i = 0;
			float weeks = when < now ? (float)(now - when) / 604800.0f : 0, s = exp_(-0.6931472f * MIN(weeks, 60.0f));
			s *= MIN(away, 24 - away) <= 1 ? 3 : 1;
			s *= before[0] && !strcmp(last, before) ? 4 : 1;
			while (i < n && strcmp(all[i].what, what))
				i++;
			if (i == n && n < HABITS_MAX)
				strlcpy(all[n].what, what, PATH_MAX), all[n].times = 0, all[n++].score = 0;
			if (i < n)
				all[i].score += s, all[i].times++, all[i].at = (int)(l - log);
			strlcpy(last, what, sizeof last);
		}
		while (*l && *l != '\n')
			l++;
		l += *l == '\n';
	}
	for (; k < max; k++) {
		int best = -1;
		for (int i = 0; i < n; i++)
			if (all[i].score > 0 && (best < 0 || all[i].score > all[best].score * 1.0001f || (all[i].score > all[best].score * 0.9999f && all[i].at > all[best].at)))
				best = i;  // Of two that count the same the later one.
		if (best < 0)
			break;
		out[k] = all[best], all[best].score = 0;
	}
	return k;
}

void habit_add(const char *what)
{
	u64 n = 0;
	char *had = read_file(HABITS, &n), line[PATH_MAX + 64];
	if (had && !strcmp(had, HABIT_OFF)) {
		free(had);
		return;
	}
	const char *from = had ? had : "";
	int lines = 0;
	for (const char *p = from; *p; p++)
		lines += *p == '\n';
	for (; lines >= HABITS_MAX && *from; from++)
		lines -= *from == '\n';
	struct sz_time t;
	SYS(SYS_TIME, &t);
	struct date d = date_of(t.unix_s);
	int k = fmt(line, sizeof line, "%02d.%02d.%d %02d:%02d %lu %s\n", d.day, d.month, d.year, d.hour, d.minute, t.unix_s, what);
	u64 keep = strlen(from);
	char *all = malloc(keep + (u64)k + 1);
	if (all) {
		memcpy(all, from, keep), memcpy(all + keep, line, (u64)k);
		write_file(HABITS, all, keep + (u64)k);
	}
	free(all), free(had);
}
