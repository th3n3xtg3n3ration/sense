// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Drawing, and the small set of controls that programs with windows share.
#pragma once
#include "sense.h"

// Every place and size is in units. The screen has S dots for each unit, both ways.
#define S 2
struct canvas { u32 *px; int w, h, stride, s; int x0, y0, x1, y1; };  // The last four clip. The stride is in dots.

enum { F_UI, F_BOLD, F_MONO, F_TITLE, F_BIG, F_SMALL };

struct theme { u32 bg, panel, text, muted, accent, on_accent, line, field, hover, danger; };
extern const struct theme THEMES[2];  // Light, then dark.

struct canvas canvas_of(u32 *px, int w, int h);   // The memory holds w * S by h * S dots.
struct canvas picture_of(u32 *px, int w, int h);  // This one has a dot for each unit.
struct canvas clip(struct canvas c, int x, int y, int w, int h);
void fill(struct canvas *c, int x, int y, int w, int h, u32 color);
void rrect(struct canvas *c, int x, int y, int w, int h, float r, u32 color);
void grad(struct canvas *c, int x, int y, int w, int h, float r, u32 top, u32 bottom);  // As rrect, with two colors.
void rframe(struct canvas *c, int x, int y, int w, int h, float r, float t, u32 color);
void line(struct canvas *c, float ax, float ay, float bx, float by, float t, u32 color);
void circle(struct canvas *c, float x, float y, float r, u32 color);
// An arc of a ring: (mx, my) points to its middle, and cosine is that of half its angle.
void arc(struct canvas *c, float x, float y, float r, float t, float mx, float my, float cosine, u32 color);
void shadow(struct canvas *c, int x, int y, int w, int h, float r, int reach, int alpha);
void picture(struct canvas *c, int x, int y, const struct canvas *from);
void logo(struct canvas *c, float x, float y, float size, int alpha);
int text(struct canvas *c, int font, int x, int y, const char *s, u32 color);
int textn(struct canvas *c, int font, int x, int y, const char *s, int bytes, u32 color);
int text_w(int font, const char *s);
int text_wn(int font, const char *s, int bytes);
int text_h(int font);
void text_fit(struct canvas *c, int font, int x, int y, int w, const char *s, u32 color);

enum icon { I_TERMINAL, I_FILES, I_NOTE, I_TASKS, I_CALC, I_SNAKE, I_PAINT, I_CALENDAR, I_GEAR, I_CHAT, I_GLOBE, I_STUDIO, I_FOLDER, I_FILE, I_SUN, I_MOON, I_POWER, I_SEARCH };
void icon(struct canvas *c, enum icon i, float x, float y, float s, u32 color);
void app_icon(struct canvas *c, enum icon i, int x, int y, int s);

struct app {
	int win;
	struct canvas c;      // Drawn in private, so that nobody sees half a picture.
	u32 *shared;          // What the desktop sees. app_show copies there.
	struct theme t;
	struct sz_event ev;   // The event of this pass.
	int mx, my, down;     // The pointer.
	int px, py, clicked;  // Where the press began, and whether it ended in this pass.
	int menu;             // The right button was pressed in this pass.
	int focused, again, closed;
	u64 shown;            // When.
	const char *title;    // In Turkish. Zero for a program that sets its own.
	char about[256];      // The text that app_about last gave to the desktop.
};

int app_open(struct app *a, const char *title, int w, int h);  // The title is a text in N().
int app_size(struct app *a, int w, int h);  // Makes the window that large. False if it cannot.
// What the window is about: the path of a file, or an address. The title bar's logo sends it to the chat.
void app_about(struct app *a, const char *path);
int app_next(struct app *a, int wait_ms);  // False when the window was closed.
void app_show(struct app *a);
int over(struct app *a, int x, int y, int w, int h);
int hit(struct app *a, int x, int y, int w, int h);  // A click began and ended here.
enum { B_PLAIN, B_MAIN, B_DANGER, B_FLAT, B_OFF };
int button(struct app *a, int x, int y, int w, int h, const char *label, int style);

// The measures of ARCHITECTURE.md, "How it looks". Every window uses them, so that all look alike.
enum { GAP = 8, PAD = 16, CTL = 32, LINE = 32, FOOT = 56 };
int button_w(const char *label);  // Its text with 16 on each side, and at least 80.
int button_left(struct app *a, int *x, int y, const char *label, int style);   // At x, which moves on to the right.
int button_right(struct app *a, int *x, int y, const char *label, int style);  // Ends at x, which moves on to the left.
int footer(struct app *a);  // The line above the buttons at the bottom of a window. The y of the buttons.

// A menu for what is under the pointer, or for a button "More". Everything that can be done
// with a thing is a line in its menu, so a new feature is a new line and no new button.
struct choice { const char *label, *key; int id, style; };  // In N(). No label is a line between groups.
struct menu { int open, x, y, at, mx, my, clicked; };
void menu_open(struct app *a, struct menu *m, int x, int y);
void menu_begin(struct app *a, struct menu *m);  // Before the window is drawn: what is below gets no clicks.
int menu_end(struct app *a, struct menu *m, const struct choice *list, int n);  // After it. The id that was chosen, or 0.

struct field { char s[256]; int at; };
int field_key(struct field *f, const struct sz_event *e);  // True when the text changed.
void field_draw(struct canvas *c, const struct theme *t, const struct field *f, int x, int y, int w, int h,
		const char *hint, int focused);
