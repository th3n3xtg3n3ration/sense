// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Clear wishes about files and programs, found by code. The chat and the bar both use this.
#pragma once
#include "sense.h"

extern const struct program { const char *word, *name, *title; } PROGRAMS[17];

void plain(const char *q, char *out, int max);                    // Small letters without marks, with a space at each end.
const char *limit_wish(const char *q, char *out, u64 max);  // "The browser must not go online": a line for the command rights.
const char *wish_files(const char *q, char *out, u64 max);  // The step that a sentence asks for, or NULL.
