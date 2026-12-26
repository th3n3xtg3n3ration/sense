// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The assistant of the system. It is the large model with eyes: when a question is
// about this computer, the model asks to look, and this code looks for it with a
// few commands that only read. The model itself still has no rights, and what
// would change something is only handed back as a wish for the person to grant.
#pragma once
#include "assistant.h"

#define BRAIN_TURNS 24
// Where the text in the model's context came from. Code sets it where the text goes in,
// never the model, and it stays for as long as the brain lives.
enum { FROM_FILES = 1, FROM_WEB = 2 };
struct brain {
	struct zeka z;
	char *turn[BRAIN_TURNS];  // What was said, as the model got it: the person and the model in turn.
	int brief;                // The question is only about a file that the model already has.
	int again;                // A plan with steps that are not possible went back to the model. That happens once for a question.
	int known;                // The question was a clear wish, and code answered it.
	int n, busy, looks, nraw, nudged, rounds;
	char raw[4096];           // What the model is writing now.
	char say[4096];           // The part of it that is for the person.
	char doing[160];          // What it is looking at right now, or nothing.
	char asked[700];          // The person's own words.
	char note[600];           // What happened since the last answer.
	const char *given;        // Text that was piped in with the question: data, not the person's words.
	int from;                 // FROM_FILES and FROM_WEB, or 0 when only the person's words are there.
	char host[120];           // The hosts of the pages that it read, for the warning. Empty if nobody knows.
	const char *trouble;
};
// `about` is a file that the question is about, or NULL. False if it cannot start.
int brain_ask(struct brain *b, const char *question, const char *about);
const char *brain_kernel(const char *question);    // What a part of the kernel should do, if the sentence asks for one, or NULL.
int brain_changes(const char *question);         // Would this change an app, if its window were the one that is meant?
int brain_knows(const char *question, const char *about);           // Can code answer this, without the model?
void brain_warm(struct brain *b);               // Reads the rules ahead, while the person still types.
int brain_poll(struct brain *b, int wait_ms);   // False once the answer is complete.
void brain_stop(struct brain *b);
const char *brain_wish(const char *answer);     // What a "DO:" answer wants done, or NULL.
int brain_gather(const char *question, char *out, int max);  // What the files say about it, found by code. The length.
// May the model fetch this address? Once text from outside or from files is in its words,
// the whole address must be one that the person wrote.
int brain_may_fetch(const struct brain *b, const char *address);

// What the model wants done is a list of steps. The model only names them: this code
// decides how dangerous each is, does them when the person agrees, and can take most
// of them back, because the file system keeps what was there before.
enum { STEP_NOW, STEP_ASK, STEP_NO };  // Done at once, only after a yes, never.
// The text of a file, read by a program that may. False if there is none, or it is longer than max.
int brain_read(const char *path, char *out, int max);
struct step {
	char cmd[300];    // As the model wrote it.
	char text[300];   // For the person: what it wants to do.
	char did[340];    // The same when it is done: "was deleted", and not "delete".
	char why[400];    // The warning, or why it is refused.
	char undo[300];   // The command that takes it back, or nothing.
	char result[160]; // What went wrong, if something did.
	char body[1400];  // For a file that is written: what goes into it.
	int risk, done, failed, cut;
	int says;         // Done, and what it did is an answer: the time, or a sum.
	int tried;        // It failed when the plan was tried in a layer, so nothing of the plan was begun.
	int rolled;       // Done, then taken back because a later step of the plan failed.
};
// `asked` is what the person wrote: a step that they did not ask for waits for a yes.
// After text from a page, each step that changes something waits for a yes as well.
int brain_steps(const char *answer, const char *asked, const struct brain *b, struct step *out, int max);
int brain_do(struct step *s);    // True if it worked.
// Tries the steps on files in a layer that is thrown away. False if one would fail, and that one is
// marked. In words: what would be new, changed and gone, or nothing when there is little to say.
int brain_try(struct step *steps, int n, int now, char *words, int max);
int brain_undo(struct step *s);  // True if it was taken back.
// Does the steps in order. If one fails, the steps before it are taken back, the last
// first, and the plan is over: false then. `now` leaves out the steps that wait for a yes.
int brain_run(struct step *steps, int n, int now);
void brain_note(struct brain *b, const char *what);  // Something the model should know with the next question.
// Tells the model what came of its steps, and lets it go on with the same task: sum
// up, look again, or take more steps. False when it has had its turns.
int brain_report(struct brain *b, const char *what);
int brain_rule(char *out, int max);  // How the kernel's trial of the rule went, in words. False while it still tries.
