// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// What the person opens, so that the likely thing is ready in the empty bar. It is a plain list of
// openings in /settings/habits.txt that can be read and deleted. Nothing is opened because of it.
#pragma once
#include "sense.h"

#define HABITS "/settings/habits.txt"
#define HABITS_MAX 200  // Lines. The oldest ones go.
#define HABIT_OFF "off\n"
struct habit { char what[PATH_MAX]; float score; int times, at; };  // A program, or the path of a file.
// The likely ones for this moment, the best first. `before` is what was opened last, or empty.
int habits_rank(const char *log, u64 now, int hour, const char *before, struct habit *out, int max);
void habit_add(const char *what);  // Notes an opening, unless the list was turned off.
