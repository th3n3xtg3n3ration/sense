// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The sound of all programs, mixed into one for the card (virtio.c).
//
// Each program that makes a sound has a stream: 1.3 seconds of memory with 48000 frames a second,
// left and right. The card has 80 ms of the mixture in advance, which the timer fills up. A program
// that ends leaves what it had said to the end, and one that is stopped is silent at once.
#include "kernel.h"

#define STREAMS 8
#define RING 65536u  // Frames. A power of two.
#define FRAME 4u     // Bytes.

static struct stream {
	int pid;       // Zero: its program has ended, or nobody has it.
	short *ring;
	u32 head, tail;
	int song, over;  // Over: another song began.
} streams[STREAMS];
static int level = 6, going;
static u64 quiet;  // Since when there is nothing to hear.

// How loud each step is, in 1/256. The ear takes each one for about as much louder as the last.
static const int GAIN[SOUND_STEPS + 1] = {0, 5, 11, 22, 41, 70, 111, 171, 256};

static void drop(struct stream *s)
{
	page_free(s->ring);
	memset(s, 0, sizeof *s);
}

static struct stream *mine(int make)
{
	int pid = memory_of(cur)->pid;
	struct stream *s = NULL;
	for (int i = 0; i < STREAMS; i++)
		if (streams[i].ring && streams[i].pid == pid)
			return &streams[i];
	for (int i = 0; make && i < STREAMS && !s; i++)
		if (!streams[i].ring)
			s = &streams[i];
	if (!s || !(s->ring = page_alloc(6)))
		return NULL;
	s->pid = pid;
	return s;
}

// Fills one block for the card. Is there anything to hear in it?
static int mix(short *out, u32 n)
{
	int heard = 0, gain = GAIN[level];
	static int sum[SOUND_BLOCK * 2];
	memset(sum, 0, sizeof sum);
	for (int i = 0; i < STREAMS; i++) {
		struct stream *s = &streams[i];
		if (!s->ring)
			continue;
		u32 k = MIN(s->tail - s->head, n);
		for (u32 j = 0; j < k * 2; j++)
			sum[j] += s->ring[(s->head * 2 + j) % (RING * 2)];
		heard |= k > 0;
		s->head += k;
		if (!s->pid && s->head == s->tail)
			drop(s);
		else if (k)
			wake(s);
	}
	for (u32 j = 0; j < n * 2; j++) {
		int v = sum[j] * gain / 256;
		out[j] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
	}
	return heard;
}

void sound_tick(void)
{
	if (!going)
		return;
	int some = 0;
	for (int i = 0; i < STREAMS; i++)
		some |= streams[i].ring && streams[i].head != streams[i].tail;
	u64 now = now_us();
	if (some)
		quiet = now;
	for (short *b; some && (b = card_block());) {
		some = mix(b, SOUND_BLOCK);
		card_play();
	}
	if (now - quiet > 1000000)  // Then the card has played everything, and may rest.
		card_stop(), going = 0;
}

static void begin(void)
{
	quiet = now_us();
	if (!going)
		going = !card_start();
}

void sound_exit(struct proc *p)
{
	for (int i = 0; i < STREAMS; i++)
		if (streams[i].ring && streams[i].pid == p->pid) {
			streams[i].pid = 0;
			if (p->killed || streams[i].head == streams[i].tail)
				drop(&streams[i]);
		}
}

i64 sys_sound(int what, u64 at, u64 n)
{
	if (what == SOUND_LEVEL) {  // The desktop reads the settings, and nobody else may be loud.
		if (!(cur->rights & R_DESK))
			return refused(R_DESK, "");
		level = (int)MIN(n, SOUND_STEPS);
		return 0;
	}
	if (!card_there())
		return E_NOENT;
	struct stream *s = mine(what != SOUND_LEFT && what != SOUND_STOP);
	if (!s)
		return what == SOUND_LEFT || what == SOUND_STOP ? 0 : E_AGAIN;
	switch (what) {
	case SOUND_LEFT:
		return s->tail - s->head;
	case SOUND_STOP:
		s->head = s->tail;
		return 0;
	case SOUND_SONG:
		for (int i = 0; i < STREAMS; i++)
			if (&streams[i] != s && streams[i].song)
				streams[i].over = 1, streams[i].head = streams[i].tail, wake(&streams[i]);
		s->song = 1;
		return 0;
	case SOUND_PLAY: {
		while (!s->over && s->tail - s->head == RING) {
			int e = sleep_on(s, now_us() + 1000000);
			if (e && e != E_TIMEOUT)
				return e;
		}
		if (s->over)
			return E_INTR;
		u32 from = s->tail % RING, k = (u32)MIN(MIN(n, (u64)(RING - (s->tail - s->head))), (u64)(RING - from));
		if (copy_in(cur, s->ring + from * 2, at, (u64)k * FRAME))
			return E_FAULT;
		s->tail += k;
		begin();
		return k;
	}
	case SOUND_MIX: {  // Together with what this program is already heard with, from now on.
		static short part[1024 * 2];
		if (n > RING)
			return E_INVAL;
		for (u32 done = 0; done < n;) {
			u32 k = MIN((u32)n - done, 1024u);
			if (copy_in(cur, part, at + (u64)done * FRAME, (u64)k * FRAME))
				return E_FAULT;
			for (u32 i = 0; i < k; i++, done++) {
				short *o = s->ring + (s->head + done) % RING * 2;
				int new_ = s->head + done == s->tail;
				s->tail += (u32)new_;
				for (int c = 0; c < 2; c++) {
					int v = part[i * 2 + (u32)c] + (new_ ? 0 : o[c]);
					o[c] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
				}
			}
		}
		begin();
		return (i64)n;
	}
	}
	return E_INVAL;
}
