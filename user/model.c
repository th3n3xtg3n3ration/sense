// Runs the large language model for one other program. It reads the questions
// from its input and writes the answers to its output. It has no rights: it can
// see no file and no window, and what it writes is only text.
#include "../mind/gemma.h"
#include "assistant.h"

#define STACK 65536

// The threads. The first one gives out the work and does its share.
static struct { gm_job *f; void *arg; int n, piece; } job;
static volatile u32 round_, next_, busy_;
static int helpers;

static void work(void)
{
	for (u32 i; (i = __atomic_fetch_add(&next_, (u32)job.piece, __ATOMIC_RELAXED)) < (u32)job.n;)
		job.f(job.arg, (int)i, MIN(job.n, (int)i + job.piece));
}

// Looks for a while before it sleeps: the next piece of work comes very soon.
static void hold(volatile u32 *at, u32 value)
{
	for (int i = 0; i < 20000; i++) {
		if (__atomic_load_n(at, __ATOMIC_ACQUIRE) != value)
			return;
		asm volatile("yield");
	}
	while (__atomic_load_n(at, __ATOMIC_ACQUIRE) == value)
		SYS(SYS_HOLD, at, value, 1000);
}

static void helper(void)
{
	for (u32 seen = 0;;) {
		hold(&round_, seen);
		seen++;
		work();
		if (__atomic_sub_fetch(&busy_, 1, __ATOMIC_ACQ_REL) == 0)
			SYS(SYS_RELEASE, &busy_);
	}
}

void gm_parallel(gm_job *f, void *arg, int n, int piece)
{
	job.f = f, job.arg = arg, job.n = n, job.piece = piece;
	if (!helpers) {
		f(arg, 0, n);
		return;
	}
	next_ = 0, busy_ = (u32)helpers;
	__atomic_fetch_add(&round_, 1, __ATOMIC_RELEASE);
	SYS(SYS_RELEASE, &round_);
	work();
	for (u32 b; (b = __atomic_load_n(&busy_, __ATOMIC_ACQUIRE));)
		hold(&busy_, b);
}

static void tell(int what, const void *b, int n)
{
	char t[66] = {(char)what, (char)n};
	if (what == 'P')
		t[1] = *(const char *)b, n = 0;
	else
		memcpy(t + 2, b, (u64)n);
	if (write(1, t, (u64)n + 2) < 0)
		exit(0);  // Nobody listens any more.
}

static int take(void *b, u64 n)
{
	for (i64 k; n; n -= (u64)k, b = (char *)b + k)
		if ((k = read(0, b, n)) <= 0)
			return 0;
	return 1;
}

static int stopped(void)
{
	char c;
	i64 n = read_wait(0, &c, 1, 0);
	if (n == 0)
		exit(0);
	return n == 1;
}

static struct gemma *m;
int main(void)
{
	struct sz_info s;
	SYS(SYS_INFO, &s);
	i64 file = SYS(SYS_SHARED, SHARED_MODEL);
	if (file > 0) {
		m = gm_open((const void *)file, (u64)s.model_mb << 20, ZEKA_CONTEXT);
		for (int i = 1; m && i < (int)s.cpus; i++) {
			char *stack = malloc(STACK);
			if (stack && SYS(SYS_THREAD, helper, 0, stack + STACK) > 0)
				helpers++;
		}
	}
	int turn = m ? gm_token(m, "<start_of_turn>") : 0, over = m ? gm_token(m, "<end_of_turn>") : 0;
	unsigned long long seed;
	random_bytes(&seed, sizeof seed);
	seed |= 1;
	char mark;
	for (u32 head[3]; take(&mark, 1);) {
		if (mark != 'Q')  // A wish to stop that came when the answer was over.
			continue;
		if (!take(head, sizeof head))
			break;
		static int t[ZEKA_CONTEXT * 2];
		int n = 0, max = LEN(t) - 20, answer = 0;
		if (m)
			t[n++] = gm_token(m, "<bos>");
		for (u32 i = 0, k; i < head[0]; i++) {
			char *text;
			if (!take(&k, 4) || k > 1 << 20 || !(text = malloc(k + 1)) || !take(text, k))
				return 1;
			if (m && n < max) {
				t[n++] = turn;
				n += gm_encode(m, i % 2 ? "model\n" : "user\n", i % 2 ? 6 : 5, t + n, max - n);
				n += gm_encode(m, text, (int)k, t + n, max - n);
				t[n++] = over;
				n += gm_encode(m, "\n", 1, t + n, 2);
			}
			free(text);
		}
		if (!m) {
			tell('M', "", 0);
			continue;
		}
		t[n++] = turn, n += gm_encode(m, "model\n", 6, t + n, 9);
		if (n + 32 > ZEKA_CONTEXT) {
			tell('L', "", 0);
			continue;
		}
		// What begins as the last question did is not read again.
		int same = 0;
		while (same < gm_length(m) && same < n - 1 && t[same] == gm_history(m)[same])
			same++;
		gm_back(m, same);
		int stop = 0;
		for (int from = same; from < n && !stop; from += GM_BATCH) {
			char p = (char)((from - same) * 100 / (n - same));
			tell('P', &p, 1);
			stop = stopped() || !gm_read(m, t + from, MIN(GM_BATCH, n - from));
		}
		if (!stop)
			tell('P', "d", 1);
		int next[GM_GUESS + 1], count = 1, end = gm_token(m, "<eos>");
		if (!stop && head[1])
			next[0] = gm_choose(m, (float)head[2] / 100, &seed);
		while (!stop && answer < (int)head[1]) {
			for (int i = 0; i < count && !stop; i++) {
				char piece[64];
				int k = gm_piece(m, next[i], piece);
				stop = next[i] == over || next[i] == end || answer++ >= (int)head[1];
				if (!stop && k)
					tell('T', piece, k);
			}
			stop = stop || stopped() || !(count = gm_next(m, next[count - 1], (float)head[2] / 100, &seed, next));
		}
		tell('E', "", 0);
	}
	return 0;
}
