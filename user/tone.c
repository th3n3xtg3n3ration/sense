// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "tone.h"

#define PI 3.14159265358979323846

// Good to seven digits from -PI to PI, which is all that a turn needs.
static double sine(double x)
{
	x = x > PI / 2 ? PI - x : x < -PI / 2 ? -PI - x : x;
	double q = x * x;
	return x * (1 - q / 6 * (1 - q / 20 * (1 - q / 42 * (1 - q / 72 * (1 - q / 110)))));
}

int tone_add(short *out, int max, int from, double hz, int ms, int loud)
{
	hz = hz >= 20 ? hz <= 16000 ? hz : 16000 : 20;  // This way round a value that is no number becomes 20.
	ms = MAX(1, MIN(ms, 1250)), loud = MAX(0, MIN(loud, 100));
	int n = MIN(ms * (SOUND_RATE / 1000), max - from), rise = MIN(n / 4, 240), fall = MIN(n / 3, 1440);
	double turn = 0, left = 1, less = 1 - 3.0 / (n > 0 ? n : 1);  // It gets quieter like a string that was struck.
	for (int i = 0; i < n; i++, left *= less) {
		double v = sine(turn) + .3 * sine(turn * 2 > PI ? turn * 2 - 2 * PI : turn * 2 < -PI ? turn * 2 + 2 * PI : turn * 2);
		if (i < rise)
			v = v * i / rise;
		if (n - i < fall)
			v = v * (n - i) / fall;
		int s = (int)(v * left * loud * 180);
		for (int c = 0; c < 2; c++)
			out[(from + i) * 2 + c] = (short)MAX(-32768, MIN(32767, out[(from + i) * 2 + c] + s));
		turn += 2 * PI * hz / SOUND_RATE;
		if (turn > PI)
			turn -= 2 * PI;
	}
	return from + MAX(n, 0);
}

static short *room(void)
{
	static short *b;
	if (!b)
		b = malloc(TONE_MAX * 4);
	if (b)
		memset(b, 0, TONE_MAX * 4);
	return b;
}

int tone_play(double hz, int ms, int loud)
{
	short *b = room();
	if (!b)
		return E_NOMEM;
	i64 e = SYS(SYS_SOUND, SOUND_MIX, b, tone_add(b, TONE_MAX, 0, hz, ms, loud));
	return e < 0 ? (int)e : 0;
}

void tone_chime(void)
{
	short *b = room();
	if (!b)
		return;
	tone_add(b, TONE_MAX, 0, 659.26, 700, 60);
	SYS(SYS_SOUND, SOUND_MIX, b, tone_add(b, TONE_MAX, SOUND_RATE * 18 / 100, 880, 1000, 60));
}

static u32 le(const u8 *p, int n)
{
	u32 v = 0;
	for (int i = 0; i < n; i++)
		v |= (u32)p[i] << 8 * i;
	return v;
}

int wav_open(struct wav *w, const u8 *f, u64 size)
{
	memset(w, 0, sizeof *w);
	if (size < 12 || memcmp(f, "RIFF", 4) || memcmp(f + 8, "WAVE", 4))
		return E_INVAL;
	for (u64 at = 12; size - at >= 8;) {
		u64 n = le(f + at + 4, 4), have = MIN(n, size - at - 8);
		const u8 *p = f + at + 8;
		if (!memcmp(f + at, "fmt ", 4) && have >= 16) {
			u32 kind = le(p, 2), bits = le(p + 14, 2), rate = le(p + 4, 4);
			if (kind == 0xFFFE && have >= 26)
				kind = le(p + 24, 2);
			w->channels = (int)le(p + 2, 2), w->bytes = (int)bits / 8, w->real = kind == 3;
			int fits = kind == 1 ? bits == 8 || bits == 16 || bits == 24 || bits == 32 : kind == 3 && bits == 32;
			if (!fits || w->channels < 1 || w->channels > 8 || rate < 1000 || rate > 384000)
				return E_INVAL;
			w->rate = (int)rate;
		} else if (!memcmp(f + at, "data", 4)) {
			if (!w->rate)
				return E_INVAL;
			w->data = p, w->frames = have / (u64)(w->channels * w->bytes);
			return w->frames ? 0 : E_INVAL;
		}
		if (n + (n & 1) > size - at - 8)
			break;
		at += 8 + n + (n & 1);
	}
	return E_INVAL;
}

static double sample(const struct wav *w, u64 frame, int c)
{
	if (frame >= w->frames)
		return 0;
	const u8 *p = w->data + (frame * (u64)w->channels + (u64)(w->channels > 1 ? c : 0)) * (u64)w->bytes;
	if (w->real) {
		u32 v = le(p, 4);
		float r;
		memcpy(&r, &v, 4);
		return r >= -1 ? r <= 1 ? r * 32767. : 32767 : r < -1 ? -32767 : 0;
	}
	if (w->bytes == 1)
		return (*p - 128) * 256.;
	return (i32)(le(p, w->bytes) << (32 - 8 * w->bytes)) / 65536.;
}

int wav_read(const struct wav *w, u64 *at, short *out, int n)
{
	int k = 0;
	for (; k < n; k++, ++*at) {
		u64 far = *at * (u64)w->rate, i = far / SOUND_RATE;
		double part = (double)(far % SOUND_RATE) / SOUND_RATE;
		if (i >= w->frames)
			break;
		for (int c = 0; c < 2; c++)
			out[k * 2 + c] = (short)(sample(w, i, c) * (1 - part) + sample(w, i + 1, c) * part);
	}
	return k;
}
