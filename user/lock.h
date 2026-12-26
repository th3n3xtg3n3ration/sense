// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The screens of the lock: the one after a start, and the sheets that set, change and remove the
// password. They are a part of the desktop, which is the only program that the kernel takes a password
// from, so no other program ever sees one.
#pragma once
#include "gfx.h"

enum { LOCK_AWAY, LOCK_BOOT, LOCK_SCREEN, LOCK_NEW, LOCK_KEY, LOCK_CHANGE, LOCK_REMOVE };
extern int lock_mode;

void lock_open(int mode);
int lock_covers(void);                        // Nothing else may be seen.
void lock_ui(struct app *a, int caps);        // Draws it, and does what a click in it is for.
void lock_key(const struct sz_event *e);
int lock_waits(void);                         // Something is to be done that takes a while, after the next picture.
const char *lock_run(int hint);               // Does it. A text for the person when it is over.
