// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Notes have the right height and end softly, and no WAV file, however broken, is read beyond its end.
#include "../user/tone.h"

int printf(const char *, ...), rand(void);
_Noreturn void exit(int);
#define CHECK(c) do { if (!(c)) { printf("tone_test.c:%d: %s\n", __LINE__, #c); exit(1); } } while (0)

static short out[TONE_MAX * 2];

static int ups(int n)
{
	int k = 0;
	for (int i = 1; i < n; i++)
		k += out[i * 2 - 2] < 0 && out[i * 2] >= 0;
	return k;
}

static u64 put(u8 *f, int kind, int channels, int rate, int bits, u32 bytes)
{
	const u8 h[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, (u8)kind, 0, (u8)channels, 0,
			  (u8)rate, (u8)(rate >> 8), (u8)(rate >> 16), 0, 0, 0, 0, 0, 0, 0, (u8)bits, 0, 'd', 'a', 't', 'a', (u8)bytes, (u8)(bytes >> 8), (u8)(bytes >> 16), (u8)(bytes >> 24)};
	memcpy(f, h, 44);
	return 44 + bytes;
}

int main(void)
{
	int end = tone_add(out, TONE_MAX, 0, 1000, 500, 100);
	CHECK(end == SOUND_RATE / 2 && ups(end) >= 498 && ups(end) <= 501);
	CHECK(out[0] == 0 && out[end * 2 - 2] > -200 && out[end * 2 - 2] < 200 && out[end * 2] == 0);
	CHECK(tone_add(out, 100, 90, 1e300, 2000000000, 2000000000) == 100);
	CHECK(tone_add(out, 100, 0, __builtin_nan(""), -5, -5) == 48);

	struct wav w;
	u64 at = 0;
	static u8 f[44 + 8000];
	u64 n = put(f, 1, 1, 8000, 16, 8000);
	for (int i = 0; i < 4000; i++)
		f[44 + i * 2 + 1] = i % 8 < 4 ? 0x20 : 0xE0;
	CHECK(!wav_open(&w, f, n) && w.frames == 4000);
	CHECK(wav_read(&w, &at, out, TONE_MAX) == 24000 && ups(24000) >= 498 && ups(24000) <= 501);
	CHECK(out[2] == 0x2000 && out[3] == 0x2000 && !wav_read(&w, &at, out, 10));
	n = put(f, 1, 2, 48000, 24, 12);
	memcpy(f + 44, (u8[]){0, 0, 0x40, 0, 0, 0xC0, 0xFF, 0xFF, 0x7F, 0, 0, 0x80}, 12), at = 0;
	CHECK(!wav_open(&w, f, n) && wav_read(&w, &at, out, 10) == 2 && out[0] == 0x4000 && out[1] == -0x4000 && out[2] == 32767 && out[3] == -32768);
	n = put(f, 3, 1, 48000, 32, 12), at = 0;
	memcpy(f + 44, (float[]){.5f, 1e30f, __builtin_nanf("")}, 12);
	CHECK(!wav_open(&w, f, n) && wav_read(&w, &at, out, 10) == 3 && out[0] > 16000 && out[2] == 32767 && out[4] == 0);
	for (int i = 0; i < 300000; i++) {  // A file of its true size, so that one byte too many is noticed.
		static const int BITS[] = {8, 16, 24, 32};
		u32 bytes = (u32)rand() % 200;
		u64 size = put(f, rand() % 2 ? 1 : 3, rand() % 9 + 1, rand() % 400000, BITS[rand() % 4], bytes);
		for (int k = rand() % 6; k; k--)
			f[rand() % (int)size] = (u8)rand();
		size -= rand() % 3 ? 0 : (u64)rand() % size;
		u8 *g = malloc(size + !size);
		memcpy(g, f, size), at = 0;
		if (!wav_open(&w, g, size))
			for (int k = 0; k < 50 && wav_read(&w, &at, out, 1000); k++)
				;
		free(g);
	}
	printf("tone: ok\n");
	return 0;
}
