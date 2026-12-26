// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "html.h"

int html_items;
struct state { struct doc *d; int form, item, bold, head, pre, link, space, in_title, turkish; };

static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int blank(int c) { return c == ' ' || (c >= 9 && c <= 13); }

static int find(const char *s, const char *end, const char *what)  // Without regard to capitals.
{
	int n = (int)strlen(what);
	for (const char *p = s; p + n <= end; p++) {
		int i = 0;
		while (i < n && low(p[i]) == what[i])
			i++;
		if (i == n)
			return (int)(p - s);
	}
	return -1;
}

static int grow(void **p, int *cap, int want, u64 size)
{
	if (want <= *cap)
		return 1;
	int c = MAX(want, *cap * 2 + 64);
	void *q = realloc(*p, (u64)c * size);
	if (!q)
		return 0;
	*p = q, *cap = c;
	return 1;
}

static void raw(struct state *s, const char *b, int n)
{
	struct doc *d = s->d;
	if (s->in_title) {
		u64 l = strlen(d->title);
		if (l + (u64)n < sizeof d->title)
			memcpy(d->title + l, b, (u64)n), d->title[l + (u64)n] = 0;
		return;
	}
	if (!grow((void **)&d->text, &d->cap, d->n + n + 1, 1))
		return;
	struct mark m = {d->n, (short)(s->pre ? ST_PRE : s->head == 1 ? ST_H1 : s->head ? ST_H2 : s->bold ? ST_BOLD : ST_PLAIN), (short)s->link, (short)s->item};
	struct mark *last = d->nmarks ? &d->marks[d->nmarks - 1] : NULL;
	if ((!last || last->style != m.style || last->link != m.link || last->item != m.item) &&
	    grow((void **)&d->marks, &d->cap_marks, d->nmarks + 1, sizeof m))
		d->marks[d->nmarks++] = m;
	memcpy(d->text + d->n, b, (u64)n);
	d->n += n, d->text[d->n] = 0;
}

// Signs that the letters of the system lack, and what looks most like them.
static const char *like(u32 cp)
{
	static const struct { u16 cp; char as[5]; } T[] = {{0x2010, "-"}, {0x2011, "-"}, {0x2012, "–"}, {0x2015, "—"}, {0x2212, "–"}, {0x2032, "'"}, {0x2033, "\""}, {0x2030, "0/00"},
		{0x2044, "/"}, {0x25CF, "•"}, {0x25E6, "•"}, {0x25AA, "•"}, {0x2023, "•"}, {0x02BC, "’"}, {0x201B, "‘"}, {0x2009, " "}, {0x200A, " "}, {0x202F, " "}, {0x2002, " "}, {0x2003, " "}};
	static char digit[3];
	for (int i = 0; i < LEN(T); i++)
		if (T[i].cp == cp)
			return T[i].as;
	int above = (cp >= 0x2074 && cp <= 0x2079) || cp == 0x2070;  // A million must not become 106.
	digit[0] = '^', digit[1] = (char)('0' + cp % 16);
	return above ? digit : cp >= 0x2080 && cp <= 0x2089 ? digit + 1 : NULL;
}

static void put(struct state *s, u32 cp)
{
	const char *as = cp > 0x2BB && cp < 0x2600 ? like(cp) : NULL;
	if (as) {
		for (int c; (c = utf8_next(&as));)
			put(s, (u32)c);
		return;
	}
	char b[4];
	struct doc *d = s->d;
	if (cp == '\r' || cp == 0xAD || (cp >= 0x200B && cp <= 0x200F) || cp == 0xFEFF)
		return;
	if (cp == 0xA0)
		cp = ' ';
	if (blank((int)cp) && !s->pre) {
		s->space = 1;
		return;
	}
	if (cp < 32 && cp != '\n' && cp != '\t')
		return;
	if (cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000))
		cp = 0xFFFD;
	if (s->space) {
		int start = s->in_title ? !d->title[0] : !d->n || d->text[d->n - 1] == '\n';
		s->space = 0;
		if (!start)
			raw(s, " ", 1);
	}
	if (cp == '\t')
		raw(s, "    ", 4);
	else
		raw(s, b, utf8_put(b, cp));
}

static void words(struct state *s, const char *t)
{
	for (int c; (c = utf8_next(&t));)
		put(s, (u32)c);
}

// Ends the line, and with 2 leaves an empty one.
static void lines(struct state *s, int n)
{
	struct doc *d = s->d;
	int have = 0;
	s->space = 0;
	if (s->in_title)
		return;
	while (have < 2 && have < d->n && d->text[d->n - 1 - have] == '\n')
		have++;
	if (d->n && have < d->n)
		for (; have < n; have++)
			raw(s, "\n", 1);
}

static const char *entity(const char *p, const char *end, u32 *out)
{
	static const struct { const char *name; u32 cp; } T[] = {
		{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", ' '}, {"copy", 0xA9}, {"reg", 0xAE}, {"middot", 0xB7},
		{"bull", 0x2022}, {"hellip", 0x2026}, {"ndash", 0x2013}, {"mdash", 0x2014}, {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C},
		{"rdquo", 0x201D}, {"laquo", 0xAB}, {"raquo", 0xBB}, {"euro", 0x20AC}, {"times", 0xD7}, {"deg", 0xB0}, {"rarr", 0x2192}, {"larr", 0x2190},
		{"ccedil", 0xE7}, {"Ccedil", 0xC7}, {"ouml", 0xF6}, {"Ouml", 0xD6}, {"uuml", 0xFC}, {"Uuml", 0xDC}, {"auml", 0xE4}, {"Auml", 0xC4},
		{"szlig", 0xDF}, {"eacute", 0xE9}, {"egrave", 0xE8}, {"agrave", 0xE0}, {"acirc", 0xE2}, {"icirc", 0xEE}, {"ucirc", 0xFB}, {"shy", 0xAD},
		{"scedil", 0x15F}, {"Scedil", 0x15E}, {"gbreve", 0x11F}, {"Gbreve", 0x11E}, {"inodot", 0x131}, {"imath", 0x131}, {"Idot", 0x130}};
	const char *q = p;
	u32 v = 0;
	if (q < end && *q == '#') {
		int hex = ++q < end && low(*q) == 'x', d = 0;
		for (q += hex; q < end && d < 8; q++, d++) {
			int c = low(*q), x = c >= '0' && c <= '9' ? c - '0' : hex && c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
			if (x < 0)
				break;
			v = MIN(v * (hex ? 16 : 10) + (u32)x, 0x110000);
		}
		if (!d)
			return NULL;
		*out = v ? v : 0xFFFD;
		return q + (q < end && *q == ';');
	}
	for (int i = 0; i < LEN(T); i++) {
		int n = (int)strlen(T[i].name);
		if (end - p > n && !memcmp(p, T[i].name, (u64)n) && p[n] == ';') {
			*out = T[i].cp;
			return p + n + 1;
		}
	}
	return NULL;
}

// One sign of the page. Older Turkish pages use one byte for each letter.
static u32 letter(const struct state *s, const char **p, const char *end)
{
	static const u16 mid[32] = {0x20AC, 0, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0, 0, 0,
				    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0, 0, 0x178};
	u8 c = (u8)**p;
	if (c < 0x80 || s->turkish) {
		(*p)++;
		return c < 0x80 ? c : c < 0xA0 ? mid[c - 0x80] : c == 0xD0 ? 0x11E : c == 0xDD ? 0x130 : c == 0xDE ? 0x15E : c == 0xF0 ? 0x11F : c == 0xFD ? 0x131 : c == 0xFE ? 0x15F : c;
	}
	const char *q = *p;
	u32 v = (u32)utf8_next(&q);
	*p = q > end ? end : q;
	return v;
}

static void text_of(struct state *s, const char *p, const char *end)
{
	while (p < end) {
		u32 cp = 0;
		const char *q = *p == '&' ? entity(p + 1, end, &cp) : NULL;
		if (q)
			p = q;
		else
			cp = letter(s, &p, end);
		if (cp)
			put(s, cp);
	}
}

static int is_one(const char *name, const char *list)  // The list has a space before and after each word.
{
	char w[20];
	fmt(w, sizeof w, " %s ", name);
	return strstr(list, w) != NULL;
}

static int number(const char *s)
{
	int n = 0;
	for (; *s >= '0' && *s <= '9' && n < 100000; s++)
		n = n * 10 + *s - '0';
	return *s == '%' ? 0 : n;
}

static char *copy(const char *s)
{
	char *c = malloc(strlen(s) + 1);
	if (c)
		strlcpy(c, s, strlen(s) + 1);
	return c;
}

// A line of its own for a picture or a control. The text is what stands there while it cannot be shown.
static void item(struct state *s, int number, const char *t)
{
	lines(s, 1);
	s->item = number, s->space = 0;
	raw(s, t[0] ? t : "\xC2\xA0", t[0] ? (int)strlen(t) : 2);
	s->item = 0;
	lines(s, 1);
}

struct attrs { char href[512], src[512], alt[200], width[12], height[12], type[32], name[64], value[200], hint[200], action[512], method[32], packing[40]; int checked; };

static void image(struct state *s, const struct attrs *t)
{
	struct doc *d = s->d;
	int w = number(t->width), h = number(t->height);
	if (html_items && ((w && w < 4) || (h && h < 4)))
		return;  // A dot that nobody can see is there to count who reads.
	if (html_items && t->src[0] && strncmp(t->src, "data:", 5) && (!w || w > 48) && !s->in_title && d->npics < 300 &&
	    grow((void **)&d->pics, &d->cap_pics, d->npics + 1, sizeof *d->pics)) {
		char *c = copy(t->src);
		if (c)
			d->pics[d->npics++] = (struct pic){c, w, h}, item(s, d->npics, t->alt);
	} else if (t->alt[0]) {
		words(s, "["), words(s, t->alt), words(s, "] ");
	}
}

static void control(struct state *s, const struct attrs *t, const char *tag)
{
	static const char *const WRITE = " text search email url tel number ";
	struct doc *d = s->d;
	int sends = !strcmp(t->type, "submit") || (!strcmp(tag, "button") && !t->type[0]), checks = !strcmp(t->type, "checkbox") || !strcmp(t->type, "radio");
	int kind = sends ? CTL_SEND : !strcmp(t->type, "hidden") || (checks && t->checked) ? CTL_HIDDEN : CTL_TEXT;
	if (s->form && (is_one(t->type, " password file date time month week datetime-local ") || !strcmp(tag, "select")))
		d->forms[s->form - 1].lacks = 1;
	if (!strcmp(tag, "select"))
		return;
	// A box that is ticked before anybody saw it says nothing in the name of the person.
	if (s->form && d->forms[s->form - 1].post && !strcmp(t->type, "checkbox"))
		return;
	if (!s->form || s->in_title || d->nctls >= 200 || (kind == CTL_TEXT && t->type[0] && !is_one(t->type, WRITE)) || (kind != CTL_SEND && !t->name[0]))
		return;
	if (!grow((void **)&d->ctls, &d->cap_ctls, d->nctls + 1, sizeof *d->ctls))
		return;
	struct ctl *c = &d->ctls[d->nctls++];
	*c = (struct ctl){.kind = kind, .form = s->form};
	strlcpy(c->name, t->name, sizeof c->name), strlcpy(c->value, checks && !t->value[0] ? "on" : t->value, sizeof c->value);
	if (kind == CTL_TEXT)
		item(s, -d->nctls, t->hint);
}

// Reads the name and the attributes of a tag. Gives the place after it.
static const char *tag(struct state *s, const char *p, const char *end)
{
	struct doc *d = s->d;
	static struct attrs t;
	char name[16], *href = t.href;
	static const struct { const char *key; char *to; int max; } KEYS[] = {{"href", t.href, sizeof t.href}, {"src", t.src, sizeof t.src}, {"data-src", t.src, sizeof t.src},
		{"alt", t.alt, sizeof t.alt}, {"width", t.width, sizeof t.width}, {"height", t.height, sizeof t.height}, {"type", t.type, sizeof t.type}, {"name", t.name, sizeof t.name},
		{"value", t.value, sizeof t.value}, {"placeholder", t.hint, sizeof t.hint}, {"action", t.action, sizeof t.action}, {"method", t.method, sizeof t.method}, {"enctype", t.packing, sizeof t.packing}};
	memset(&t, 0, sizeof t);
	int close = *p == '/', n = 0, h;
	for (p += close; p < end && !blank(*p) && *p != '>' && *p != '/'; p++)
		if (n < 15)
			name[n++] = (char)low(*p);
	name[n] = 0;
	while (p < end && *p != '>') {
		char key[16];
		int k = 0;
		while (p < end && (blank(*p) || *p == '/'))
			p++;
		const char *was = p;
		for (; p < end && !blank(*p) && *p != '=' && *p != '>' && *p != '/'; p++)
			if (k < 15)
				key[k++] = (char)low(*p);
		key[k] = 0;
		while (p < end && blank(*p))
			p++;
		if (p < end && *p == '=') {
			for (p++; p < end && blank(*p);)
				p++;
			char q = p < end && (*p == '"' || *p == '\'') ? *p++ : 0;
			const char *v = p;
			while (p < end && (q ? *p != q : !blank(*p) && *p != '>'))
				p++;
			char *to = NULL;
			int max = 0, i = 0;
			for (int j = 0; j < LEN(KEYS); j++)
				if (!strcmp(key, KEYS[j].key))
					to = KEYS[j].to, max = KEYS[j].max;
			if (key[0] == 'c' && !strcmp(key, "checked"))
				t.checked = 1;
			if (to && p == v)
				to = NULL;
			for (const char *c = v; to && c < p && i < max - 5;) {
				u32 cp = 0;
				const char *e = *c == '&' ? entity(c + 1, p, &cp) : NULL;
				if (e)
					c = e;
				else
					cp = letter(s, &c, p);
				if (cp >= 32)
					i += utf8_put(to + i, cp);
				to[i] = 0;
			}
			if (to && i >= max - 5)
				to[0] = 0;
			p += q && p < end;
		} else if (!strcmp(key, "checked")) {
			t.checked = 1;
		} else if (p == was && p < end && *p != '>') {
			p++;
		}
	}
	p += p < end;

	for (char *c = t.type; *c; c++)
		*c = (char)low(*c);
	if (html_items && !strcmp(name, "form")) {
		s->form = 0;
		if (!close && low(t.packing[0]) != 'm' && d->nforms < 30 && grow((void **)&d->forms, &d->cap_forms, d->nforms + 1, sizeof *d->forms) && (d->forms[d->nforms].to = copy(t.action))) {
			d->forms[d->nforms].post = low(t.method[0]) == 'p', d->forms[d->nforms].lacks = 0;
			s->form = ++d->nforms;
		}
	}
	if (html_items && !close && is_one(name, " input textarea button select "))
		control(s, &t, name);
	if (!close && s->form && !strcmp(name, "button")) {  // Its words are not a part of the page.
		int at = find(p, end, "</button");
		return at < 0 ? end : p + at;
	}
	if (!close && is_one(name, " script style svg template iframe object select textarea math ")) {
		char stop[20];
		fmt(stop, sizeof stop, "</%s", name);
		int at = find(p, end, stop);
		p = at < 0 ? end : p + at;
		return p;
	}
	if (!close && !d->start && (!strcmp(name, "main") || (!strcmp(name, "h1") && find(p, end, "<main") < 0)))
		d->start = d->n;
	if (!strcmp(name, "title")) {
		s->in_title = !close && !d->title[0], s->space = 0;
	} else if (!strcmp(name, "base") && href[0]) {
		strlcpy(d->base, href, sizeof d->base);
	} else if (!strcmp(name, "br")) {
		s->pre ? raw(s, "\n", 1) : d->n && d->text[d->n - 1] == '\n' ? lines(s, 2) : lines(s, 1);
	} else if (!strcmp(name, "b") || !strcmp(name, "strong") || !strcmp(name, "th")) {
		if (name[0] == 't')
			s->space = 1, close ? words(s, "  ") : (void)0;
		s->bold = MAX(0, s->bold + (close ? -1 : 1));
	} else if (!strcmp(name, "td")) {
		if (close)
			put(s, ' ');
	} else if (!strcmp(name, "a")) {
		if (s->space && d->n && d->text[d->n - 1] != '\n' && !s->pre && !s->in_title)
			s->space = 0, raw(s, " ", 1);  // The space before a link is not a part of it.
		s->link = 0;
		if (!close && href[0] && href[0] != '#' && find(href, href + strlen(href), "javascript:") && d->nlinks < 30000 &&
		    grow((void **)&d->links, &d->cap_links, MAX(d->nlinks, 1) + 1, sizeof *d->links)) {
			d->nlinks = MAX(d->nlinks, 1);
			char *c = malloc(strlen(href) + 1);
			if (c)
				strlcpy(c, href, strlen(href) + 1), d->links[d->nlinks] = c, s->link = d->nlinks++;
		}
	} else if (!strcmp(name, "img")) {
		if (!close)
			image(s, &t);
	} else if (!strcmp(name, "hr")) {
		lines(s, 1), words(s, "————————"), lines(s, 1);
	} else if (!strcmp(name, "li")) {
		lines(s, 1);
		if (!close)
			words(s, "•"), s->space = 1;
	} else if (name[0] == 'h' && (h = name[1] - '0') >= 1 && h <= 6 && !name[2]) {
		lines(s, 2);
		s->head = close ? 0 : h;
	} else if (!strcmp(name, "pre")) {
		lines(s, 2);
		s->pre = MAX(0, s->pre + (close ? -1 : 1));
	} else if (is_one(name, " p ul ol dl table blockquote figure form body ")) {
		lines(s, 2);
	} else if (is_one(name, " div section article header footer nav main aside tr dt dd address fieldset option figcaption summary details center ")) {
		lines(s, 1);
	}
	return p;
}

void html_read(struct doc *d, const char *p, u64 n, const char *type)
{
	struct state s = {.d = d};
	const char *end = p + n;
	memset(d, 0, sizeof *d);
	int plain = !find(type, type + strlen(type), "text/plain");
	static const char *const old[] = {"iso-8859-9", "windows-1254", "iso-8859-1", "windows-1252", "latin1"};
	int told = find(type, type + strlen(type), "charset=") >= 0;
	for (int i = 0; i < LEN(old); i++)
		s.turkish |= told ? find(type, type + strlen(type), old[i]) >= 0 : !plain && find(p, p + MIN(n, 2048), old[i]) >= 0;
	if (plain) {
		s.pre = 1;
		while (p < end) {
			u32 cp = letter(&s, &p, end);
			if (cp)
				put(&s, cp);
		}
		return;
	}
	while (p < end) {
		const char *q = p;
		while (q < end && !(*q == '<' && q + 1 < end && (q[1] == '/' || q[1] == '!' || q[1] == '?' || (low(q[1]) >= 'a' && low(q[1]) <= 'z'))))
			q++;
		text_of(&s, p, q);
		if (q >= end)
			break;
		p = q + 1;
		if (*p == '!' || *p == '?') {
			int comment = end - p > 2 && p[1] == '-' && p[2] == '-', at = find(p, end, comment ? "-->" : ">");
			p = at < 0 ? end : p + at + (comment ? 3 : 1);
		} else {
			p = tag(&s, p, end);
		}
	}
	while (d->n && (d->text[d->n - 1] == '\n' || d->text[d->n - 1] == ' '))
		d->text[--d->n] = 0;
	while (d->nmarks && d->marks[d->nmarks - 1].at >= d->n)
		d->nmarks--;
	d->start = MIN(d->start, d->n);
}

void html_free(struct doc *d)
{
	for (int i = 1; i < d->nlinks; i++)
		free(d->links[i]);
	for (int i = 0; i < d->npics; i++)
		free(d->pics[i].src);
	for (int i = 0; i < d->nforms; i++)
		free(d->forms[i].to);
	free(d->pics), free(d->ctls), free(d->forms), free(d->links), free(d->marks), free(d->text);
	memset(d, 0, sizeof *d);
}
