// The settings as cards. A card is one control with its name, and it is drawn and used the
// same way in the settings window and in the chat.
#pragma once
#include "gfx.h"
#include "sense.h"

#define ROW 56  // The height of one setting: its name and explanation, and the switch at the right.

enum { CARD_THEME, CARD_WALLPAPER, CARD_LANGUAGE, CARD_KEYBOARD, CARD_SUGGEST, CARD_SYSTEM, CARD_PROGRAMS, CARD_REMINDERS, CARD_KERNEL, CARD_FILES, CARD_TRAIL, CARD_SENT, CARD_HABITS, CARDS };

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
// Whether this program may write the settings itself. The settings window may. The chat may not,
// so a click there starts the settings program, which saves them. The default is yes.
void card_direct(int yes);
