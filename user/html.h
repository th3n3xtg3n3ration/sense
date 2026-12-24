// Turns a page into plain text with marks: where a style or a link begins. There
// are no scripts, no pictures and no layout.
#pragma once
#include "sense.h"

enum { ST_PLAIN, ST_BOLD, ST_H1, ST_H2, ST_PRE };
struct mark { int at; short style, link; };  // From here on. Link 0 is none.
struct doc {
	char *text;
	int n, cap;
	struct mark *marks;
	int nmarks, cap_marks;
	char **links;                        // links[0] is not used.
	int nlinks, cap_links;
	char title[128], base[512];
	int start;                           // Where the page itself begins, after its menus.
};
void html_read(struct doc *d, const char *s, u64 n, const char *type);
void html_free(struct doc *d);
