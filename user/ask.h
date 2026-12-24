// Turns a sentence into things that the system can do. The desktop and the
// shell both use it. The network only suggests; nothing runs until the person
// chooses it, and what cannot be undone asks once more.
#pragma once
#include "../mind/mind.h"
#include "sezgi.h"

enum { ASK_INFO, ASK_CALC, ASK_APP, ASK_OPEN, ASK_NOTE, ASK_THEME, ASK_CLOSE, ASK_POWER };
struct item {
	int kind, value;
	char label[192];
	char arg[PATH_MAX];
};
#define NOTES "/belgeler/notlar.txt"

struct appinfo { const char *name, *title; int icon; };
extern const struct appinfo APPS[6];

int ask(const char *q, struct item *out, int max);
int add_note(const char *s);
