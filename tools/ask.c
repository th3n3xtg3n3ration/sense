// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Asks a Gemma 3 model something on this computer, to try it and to measure it:
//   ask MODEL.gguf THREADS "question" [tokens]
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include "../mind/gemma.h"

static gm_job *job;
static void *arg;
static int total, piece, threads;
static atomic_int next, done, round_;
static void work(void)
{
	for (int i; (i = atomic_fetch_add(&next, piece)) < total;) {
		int e = i + piece < total ? i + piece : total;
		job(arg, i, e);
		atomic_fetch_add(&done, e - i);
	}
}
static void *worker(void *p)
{
	for (int seen = 0;;) {
		while (atomic_load(&round_) == seen)
			__asm__("yield");
		seen++;
		work();
		atomic_fetch_sub((atomic_int *)p, 1);
	}
	return p;
}
static atomic_int busy;
void gm_parallel(gm_job *j, void *a, int n, int pc)
{
	job = j, arg = a, total = n, piece = pc;
	atomic_store(&done, 0), atomic_store(&next, 0), atomic_store(&busy, threads - 1);
	atomic_fetch_add(&round_, 1);
	work();
	while (atomic_load(&busy))
		__asm__("yield");
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

int main(int c, char **v)
{
	struct stat st;
	int f = open(v[1], O_RDONLY), t[4096], n = 0, most = c > 4 ? atoi(v[4]) : 200;
	fstat(f, &st);
	threads = atoi(v[2]);
	void *file = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, f, 0);
	double t0 = now();
	struct gemma *m = gm_open(file, (size_t)st.st_size, 2048);
	if (!m)
		return puts("not a Gemma 3 file"), 1;
	pthread_t p;
	for (int i = 1; i < threads; i++)
		pthread_create(&p, NULL, worker, &busy);
	t[n++] = gm_token(m, "<bos>"), t[n++] = gm_token(m, "<start_of_turn>");
	n += gm_encode(m, "user\n", 5, t + n, 9);
	n += gm_encode(m, v[3], (int)strlen(v[3]), t + n, 1500);
	t[n++] = gm_token(m, "<end_of_turn>"), n += gm_encode(m, "\n", 1, t + n, 9), t[n++] = gm_token(m, "<start_of_turn>");
	n += gm_encode(m, "model\n", 6, t + n, 9);
	double t1 = now();
	for (int i = 0; i < n; i += GM_BATCH)
		gm_read(m, t + i, n - i < GM_BATCH ? n - i : GM_BATCH);
	double t2 = now();
	int k = 0, passes = 0, end = gm_token(m, "<end_of_turn>"), next[GM_GUESS + 1], count = 1, over = 0;
	unsigned long long seed = 42;
	int plain = c > 5;  // One at a time, to compare.
	for (next[0] = gm_choose(m, 0, &seed); !over && k < most && count; passes++) {
		for (int i = 0; i < count && !over; i++) {
			char s[65];
			if ((over = next[i] == end || k++ >= most))
				break;
			s[gm_piece(m, next[i], s)] = 0;
			fputs(s, stdout), fflush(stdout);
		}
		if (over)
			break;
		if (plain)
			gm_read(m, &next[0], 1), next[0] = gm_choose(m, 0, &seed);
		else
			count = gm_next(m, next[count - 1], 0, &seed, next);
	}
	fprintf(stderr, "\n[%s, open %.2f s, %d tokens read at %.1f/s, %d written at %.1f/s in %d passes]\n", gm_name(m), t1 - t0, n, n / (t2 - t1), k, k / (now() - t2), passes);
	return 0;
}
