// The assistant of the system. It is the large model with eyes: when a question is
// about this computer, the model asks to look, and this code looks for it with a
// few commands that only read. The model itself still has no rights, and what
// would change something is only handed back as a wish for the person to grant.
#pragma once
#include "assistant.h"

#define BRAIN_TURNS 24
struct brain {
	struct zeka z;
	char *turn[BRAIN_TURNS];  // What was said, as the model got it: the person and the model in turn.
	int n, busy, looks, nraw;
	char raw[4096];           // What the model is writing now.
	char say[4096];           // The part of it that is for the person.
	char doing[160];          // What it is looking at right now, or nothing.
	char asked[700];          // The person's own words.
	const char *trouble;
};
// `about` is a file that the question is about, or NULL. False if it cannot start.
int brain_ask(struct brain *b, const char *question, const char *about);
void brain_warm(struct brain *b);               // Reads the rules ahead, while the person still types.
int brain_poll(struct brain *b, int wait_ms);   // False once the answer is complete.
void brain_stop(struct brain *b);
const char *brain_wish(const char *answer);     // What a "DO:" answer wants done, or NULL.
