// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The settings as cards. A card is one control with its name, and it is drawn and used the
// same way in the settings window and in the chat.
#pragma once
#include "gfx.h"
#include "sense.h"

#define ROW 56  // The height of one setting: its name and explanation, and the switch at the right.

enum { CARD_THEME, CARD_WALLPAPER, CARD_LANGUAGE, CARD_KEYBOARD, CARD_SUGGEST, CARD_SYSTEM, CARD_PROGRAMS, CARD_REMINDERS, CARD_KERNEL, CARD_FILES, CARD_TRAIL, CARD_SENT, CARD_HABITS, CARD_HOME, CARD_SOUND, CARDS };

int card_named(const char *name);  // The card for a name such as "theme" (as in "show theme"), or -1.
int card_find(const char *words);  // The card that a sentence asks for, or -1. Code decides this, not the model.
const char *card_name(int card);   // The name of a card, in English, for the notes of the model.
const char *card_title(int card);  // The heading of a card, in the language of the screen.
const char *card_more(int card);   // The program with the rest of it, for the button under the card, or NULL.
const char *card_say(int card);    // A short sentence before a card in the chat.
// The height of a card, and the space under it. The width is the one the card is drawn in.
int card_height(int card, int w);
// Draws a card at (x, y), w wide, and handles its clicks. A click changes the setting and saves it.
void card_draw(struct app *a, struct canvas *c, int card, int x, int y, int w);
// Lets the model write a part of the kernel for this wish. The card CARD_KERNEL shows how it goes.
void card_kernel(const char *wish);
// The machines at home. Says what a sentence of the person wants: nothing (0), the list, to sync, or to add
// one. An address alone counts only while a machine is being added.
enum { HOME_LIST = 1, HOME_SYNC, HOME_ADD };
int card_home_wish(const char *words);
void card_home(int wish, const char *words);  // Does it. The card CARD_HOME shows how it goes.
// What a sentence wants of the sound, as "volume" takes it: up, down, on, off, or 0 to 8. "show" for its card, or
// NULL for nothing. card_sound does it, and says so in the past.
const char *card_sound_wish(const char *words);
const char *card_sound(const char *wish);
// Whether this program may write the settings itself. The settings window may. The chat may not,
// so a click there starts the settings program, which saves them. The default is yes.
void card_direct(int yes);
