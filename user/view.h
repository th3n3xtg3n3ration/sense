// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Ready views for one question: two texts side by side, a table, a chart. Code makes them from the
// files, so what they show is what is written there. A model at most chooses the view and the files.
#pragma once
#include "sense.h"

#define VIEW_ROWS 14
#define VIEW_TEXT (64 << 10)  // The longest file, with its zero.
enum { VIEW_NONE, VIEW_COMPARE, VIEW_TABLE, VIEW_CHART };
enum { ROW_SAME, ROW_CHANGED, ROW_ADDED, ROW_REMOVED, ROW_FOLD };  // ROW_FOLD stands for n lines that are the same.
struct view {
	int kind, nrows;
	int lines, more, skipped;           // The lines with a number, those that are not in the rows, and those without a number.
	int changed, added, removed;        // Of two texts.
	int several;                        // Lines with more than one number: the last one counts.
	int one_unit, minus;                // All numbers have the same unit, so they have a sum. One is below zero.
	i64 most;                           // The largest number, for the bars.
	char total[48], error[160], file[2][PATH_MAX];
	struct { int how, n; i64 v; char a[120], b[120]; } row[VIEW_ROWS];
};

void view_numbers(struct view *v, const char *text, int chart, int english);  // A table, or with chart the largest first.
void view_compare(struct view *v, const char *a, const char *b);
void view_head(const struct view *v, char *out, int max);  // What it shows, in one sentence.
void view_note(const struct view *v, char *out, int max);  // What is left out, or nothing.
// "compare a.txt and b.txt", "make a table of a.txt", "as a chart". The last one takes the file before, if there is one.
int view_wish(const char *q, const char *before, struct view *v);
