// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "mend.h"

static int letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '$'; }

int mend(char *code, u64 room, const char *error)
{
	// The model writes a row of buttons, forgets to keep what it gives, and asks for it below:
	//     buttons(["Slower", "Faster"], 330)
	//     if (pressed === "Slower") ...
	// Told of the error, it wrote the same program again three times. The missing words are clear, so they are put in.
	char name[40];
	u64 n = 0;
	int line = 0;
	while (letter(error[n]) && n < sizeof name - 1)
		name[n] = error[n], n++;
	name[n] = 0;
	if (!n || (name[0] >= '0' && name[0] <= '9') || strncmp(error + n, " is not defined (line ", 22))
		return 0;
	for (const char *p = error + n + 22; *p >= '0' && *p <= '9' && line < 10000; p++)
		line = line * 10 + *p - '0';
	char *at = NULL, *p = code;
	for (int i = 1; i < line && *p; i++) {  // The last such row above the line with the error.
		char *s = p;
		while (*s == ' ' || *s == '\t')
			s++;
		if (!strncmp(s, "buttons(", 8))
			at = s;
		while (*p && *p++ != '\n')
			;
	}
	char put[64];
	u64 l = (u64)fmt(put, sizeof put, "const %s = ", name);
	if (!at || strlen(code) + l + 1 > room)
		return 0;
	memmove(at + l, at, strlen(at) + 1);
	memcpy(at, put, l);
	return 1;
}
