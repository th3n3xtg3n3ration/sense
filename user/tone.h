// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Sounds that a program makes itself, and what a WAV file holds.
#pragma once
#include "sense.h"

#define TONE_MAX (SOUND_RATE * 5 / 4)  // Frames that can be given at once.

// Adds a note to `out`, which holds `max` frames of two numbers. It begins at `from`, and rings out by itself.
// Loud goes to 100. Returns the frame after its end.
int tone_add(short *out, int max, int from, double hz, int ms, int loud);
void tone_chime(void);                         // Two notes, for a reminder.
int tone_play(double hz, int ms, int loud);    // One note, together with those that still ring. 0, or an error.

struct wav { const u8 *data; u64 frames; int channels, bytes, real, rate; };
int wav_open(struct wav *w, const u8 *file, u64 size);  // 0, or E_INVAL when it is not a file of this kind.
// Gives up to `n` frames of 48000 a second, from frame `at` on, which moves on. Zero at the end.
int wav_read(const struct wav *w, u64 *at, short *out, int n);
