// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Turns a sentence into things that the system can do. The desktop and the
// shell both use it. The network only suggests; nothing runs until the person
// chooses it, and what cannot be undone asks once more.
#pragma once
#include "../mind/mind.h"
#include "sense.h"

enum { ASK_INFO, ASK_CALC, ASK_APP, ASK_OPEN, ASK_NOTE, ASK_THEME, ASK_CLOSE, ASK_POWER, ASK_REMIND, ASK_LANG, ASK_CHAT, ASK_WEB, ASK_BUILD };
struct item {
	int kind, value;  // For a reminder, the value is the seconds until then. For the chat, 1 when code does it.
	char label[192];
	char arg[PATH_MAX];
};
#define NOTES "/documents/notes.txt"

struct appinfo { const char *name, *title; int icon, intent; };
extern const struct appinfo APPS[11];

int ask(const char *q, struct item *out, int max);
int add_note(const char *s);
// Finds "10 dakika sonra", "in half an hour" or "15:30" in a sentence. Gives the
// seconds until then, and the sentence without those words.
int ask_when(const char *q, int *seconds, char *rest, int max);
