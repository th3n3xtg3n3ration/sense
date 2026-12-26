// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Turns a page into plain text with marks: where a style or a link begins. There
// are no scripts and no layout.
#pragma once
#include "sense.h"

enum { ST_PLAIN, ST_BOLD, ST_H1, ST_H2, ST_PRE };
struct mark { int at; short style, link, item; };  // From here on. Link 0 is none. Item: picture k as k + 1, control k as -k - 1.
struct pic { char *src; int w, h; };                // Zero when the page does not say the size.
enum { CTL_TEXT, CTL_HIDDEN, CTL_SEND };
struct ctl { int kind, form; char name[64], value[200]; };  // A box to write in has its hint as the text of the page.
// Where the words of a form are sent. With `post` they go as a message, and not in the address. `lacks`: it
// asks for something that cannot be given here, such as a password, a file or a choice from a list.
struct form { char *to; int post, lacks; };
struct doc {
	char *text;
	int n, cap;
	struct mark *marks;
	int nmarks, cap_marks;
	char **links;                        // links[0] is not used.
	int nlinks, cap_links;
	struct pic *pics;
	int npics, cap_pics;
	struct ctl *ctls;
	int nctls, cap_ctls;
	struct form *forms;
	int nforms, cap_forms;
	char title[128], base[512];
	int start;                           // Where the page itself begins, after its menus.
};
extern int html_items;                  // Also gives pictures and forms, which the browser can show.
void html_read(struct doc *d, const char *s, u64 n, const char *type);
void html_free(struct doc *d);
