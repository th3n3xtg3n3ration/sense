// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Which opening is likely, from a list of openings.
#include "../user/habits.c"

int printf(const char *, ...), snprintf(char *, unsigned long, const char *, ...);
void abort(void);
#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); abort(); } } while (0)
int fmt(char *o, u64 n, const char *f, ...) { (void)o, (void)n, (void)f; return 0; }
char *read_file(const char *p, u64 *n) { (void)p, (void)n; return 0; }
int write_file(const char *p, const void *d, u64 n) { (void)p, (void)d, (void)n; return 0; }
struct date date_of(u64 t) { (void)t; return (struct date){0}; }

#define DAY 86400ul
static char log_[60000];
static int len;
static void open_(u64 t, int hour, const char *what) { len += snprintf(log_ + len, sizeof log_ - (u64)len, "01.01.2026 %02d:30 %lu %s\n", hour, t, what); }

int main(void)
{
	struct habit h[5];
	u64 now = 1000 * DAY;
	CHECK(habits_rank("", now, 9, "", h, 5) == 0 && habits_rank("off\n", now, 9, "", h, 5) == 0);
	for (int d = 10; d > 0; d--)  // Each morning the notes and then the browser, and paint in the evening.
		open_(now - (u64)d * DAY, 9, "/documents/my notes.txt"), open_(now - (u64)d * DAY + 60, 9, "browser"), open_(now - (u64)d * DAY + 40000, 20, "paint");
	CHECK(habits_rank(log_, now, 20, "", h, 5) == 3 && !strcmp(h[0].what, "paint"));
	CHECK(habits_rank(log_, now, 9, "", h, 5) == 3 && strcmp(h[0].what, "paint"));
	CHECK(habits_rank(log_, now, 9, "/documents/my notes.txt", h, 5) == 3 && !strcmp(h[0].what, "browser") && h[0].times == 10);
	CHECK(habits_rank(log_, now, 0, "", h, 1) == 1);
	for (u64 s = 0; s < 3; s++) {  // Of two that count the same the later one comes first, also when both were opened in one second.
		len = 0, open_(now - 9 - s, 9, "calculator"), open_(now - 9, 9, "calendar");
		CHECK(habits_rank(log_, now, 9, "calendar", h, 5) == 2 && !strcmp(h[0].what, "calendar"));
	}
	len = 0;
	for (int i = 0; i < 6; i++)  // Half a year ago counts for less than yesterday.
		open_(now - 180 * DAY, 9, "calendar");
	open_(now - DAY, 9, "calculator");
	CHECK(habits_rank(log_, now, 9, "", h, 5) == 2 && !strcmp(h[0].what, "calculator"));
	len = 0;
	open_(now, 23, "a"), open_(now, 12, "b");  // Midnight is near to eleven in the evening.
	CHECK(habits_rank(log_, now, 0, "x", h, 5) == 2 && !strcmp(h[0].what, "a"));
	static const char C[] = "0123456789 .:\nab/";
	u32 seed = 7;
	for (int round = 0; round < 100000; round++) {  // Rubbish, since a person may edit the file.
		char s[200];
		int n = (int)(seed >> 8) % 199;
		for (int i = 0; i < n; i++)
			seed = seed * 1103515245 + 12345, s[i] = C[(seed >> 16) % (sizeof C - 1)];
		s[n < 0 ? 0 : n] = 0;
		int k = habits_rank(s, now, 9, "", h, 5);
		CHECK(k >= 0 && k <= 5);
	}
	printf("habits: ok\n");
	return 0;
}
