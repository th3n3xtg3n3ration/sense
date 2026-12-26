// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "http.h"

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int starts(const char *s, const char *with)
{
	while (*with && lower(*s) == *with)
		s++, with++;
	return !*with;
}

int ip_parse(const char *s, u32 *ip)
{
	u32 v = 0;
	for (int i = 0; i < 4; i++) {
		u32 n = 0, d = 0;
		for (; *s >= '0' && *s <= '9' && d < 4; s++, d++)
			n = n * 10 + (u32)(*s - '0');
		if (!d || d > 3 || n > 255 || *s != (i < 3 ? '.' : 0))
			return 0;
		s += i < 3;
		v = v << 8 | n;
	}
	*ip = v;
	return 1;
}

int is_private(u32 a)
{
	return a >> 24 == 10 || a >> 24 == 127 || a >> 24 == 0 || a >> 20 == 0xAC1 || a >> 16 == 0xC0A8 || a >> 16 == 0xA9FE || a >> 22 == 0x191 || a >> 28 >= 14;
}

int url_parse(const char *s, struct url *u)
{
	memset(u, 0, sizeof *u);
	u->secure = 1;
	while (*s == ' ')
		s++;
	if (starts(s, "https://"))
		s += 8;
	else if (starts(s, "http://"))
		s += 7, u->secure = 0;
	else if (strstr(s, "://"))
		return E_INVAL;
	int n = 0, dot = 0;
	for (; *s && !strchr("/?#: ", *s); s++) {
		int c = lower(*s);
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_') || n > 252)
			return E_INVAL;
		if (c == '.' && (!n || u->host[n - 1] == '.'))
			return E_INVAL;
		dot |= c == '.';
		u->host[n++] = (char)c;
	}
	if (!n || !dot)
		return E_INVAL;
	u->port = u->secure ? 443 : 80;
	if (*s == ':') {
		int p = 0;
		for (s++; *s >= '0' && *s <= '9' && p < 100000; s++)
			p = p * 10 + *s - '0';
		if (!p || p > 65535 || (*s && !strchr("/?#", *s)))
			return E_INVAL;
		u->port = p;
	}
	// Only plain signs go out. A line break in an address must not start a new line of the request.
	n = 0;
	if (*s != '/')
		u->path[n++] = '/';
	for (; *s && *s != '#'; s++) {
		u8 c = (u8)*s;
		if (n > URL_MAX - 300)
			return E_INVAL;
		if (c <= ' ' || c >= 127 || c == '"' || c == '<' || c == '>') {
			if (c == ' ' && !strchr(s, '/') && !s[1])
				break;
			u->path[n++] = '%', u->path[n++] = "0123456789ABCDEF"[c >> 4], u->path[n++] = "0123456789ABCDEF"[c & 15];
		} else {
			u->path[n++] = (char)c;
		}
	}
	return 0;
}

void url_text(const struct url *u, char *out)
{
	int usual = u->port == (u->secure ? 443 : 80), n = fmt(out, URL_MAX, "%s://%s", u->secure ? "https" : "http", u->host);
	if (!usual)
		n += fmt(out + n, URL_MAX - (u64)n, ":%d", u->port);
	fmt(out + n, URL_MAX - (u64)n, "%s", u->path);
}

int url_join(const char *base, const char *link, char *out)
{
	struct url u, v;
	char p[2 * URL_MAX + 2];
	while (*link && (u8)*link <= ' ')
		link++;
	if (url_parse(base, &u) || strlen(link) >= URL_MAX)
		return E_INVAL;
	const char *colon = link;
	while (*colon && !strchr(":/?#", *colon))
		colon++;
	if (*colon == ':') {
		if (!starts(link, "http://") && !starts(link, "https://"))
			return E_INVAL;
		int e = url_parse(link, &v);
		if (!e)
			url_text(&v, out);
		return e;
	}
	if (link[0] == '/' && link[1] == '/') {
		fmt(p, sizeof p, "%s:%s", u.secure ? "https" : "http", link);
		int e = url_parse(p, &v);
		if (!e)
			url_text(&v, out);
		return e;
	}
	int n = 0;
	if (link[0] != '/') {
		// From the folder of this page, or from the page itself when only what follows "?" changes.
		while (u.path[n] && u.path[n] != '?')
			n++;
		while (link[0] && link[0] != '?' && link[0] != '#' && u.path[n - 1] != '/')
			n--;
		memcpy(p, u.path, (u64)n);
	}
	strlcpy(p + n, link, sizeof p - (u64)n);
	// Take "." and ".." out.
	char q[2 * URL_MAX + 2];
	int k = 0;
	const char *s = p;
	while (*s && *s != '?' && *s != '#') {
		const char *e = s + 1;
		while (*e && !strchr("/?#", *e))
			e++;
		int l = (int)(e - s);
		if (l == 3 && s[1] == '.' && s[2] == '.') {
			while (k && q[--k] != '/')
				;
			if (*e != '/')
				q[k++] = '/';
		} else if (l == 2 && s[1] == '.') {
			if (*e != '/')
				q[k++] = '/';
		} else {
			memcpy(q + k, s, (u64)l), k += l;
		}
		s = e;
	}
	strlcpy(q + k, s, sizeof q - (u64)k);
	char whole[3 * URL_MAX];
	fmt(whole, sizeof whole, "%s://%s:%d%s", u.secure ? "https" : "http", u.host, u.port, q);
	int e = url_parse(whole, &v);
	if (!e)
		url_text(&v, out);
	return e;
}

u64 form_text(const char *const *name, const char *const *value, int n, char *out, u64 max)
{
	u64 k = 0;
	for (int i = 0; i < 2 * n; i++) {
		if (k + 5 > max)
			return 0;
		if (i)
			out[k++] = i % 2 ? '=' : '&';
		for (const char *c = i % 2 ? value[i / 2] : name[i / 2]; *c; c++) {
			if (k + 5 > max)
				return 0;
			if ((*c >= '0' && *c <= '9') || ((*c | 32) >= 'a' && (*c | 32) <= 'z') || strchr("-_.", *c))
				out[k++] = *c;
			else if (*c == ' ')
				out[k++] = '+';
			else
				k += (u64)fmt(out + k, 4, "%%%c%c", "0123456789ABCDEF"[(u8)*c >> 4], "0123456789ABCDEF"[*c & 15]);
		}
	}
	out[k] = 0;
	return k;
}

int url_ask(const char *action, const char *const *name, const char *const *value, int n, char *out)
{
	u64 k = 0;
	while (action[k] && action[k] != '?' && action[k] != '#' && k < URL_MAX - 1)
		out[k] = action[k], k++;
	if (!n || k + 1 >= URL_MAX) {
		out[k] = 0;
		return n ? E_INVAL : 0;
	}
	out[k++] = '?';
	return form_text(name, value, n, out + k, URL_MAX - k) ? 0 : E_INVAL;
}

int dns_ask(u8 *o, u16 id, const char *host)
{
	static const u8 head[10] = {1, 0, 0, 1, 0, 0, 0, 0, 0, 0};
	int n = 12;
	o[0] = (u8)(id >> 8), o[1] = (u8)id;
	memcpy(o + 2, head, 10);
	while (*host) {
		int l = 0;
		while (host[l] && host[l] != '.')
			l++;
		if (!l || l > 63 || n + l > 280)
			return E_NOHOST;
		o[n++] = (u8)l;
		memcpy(o + n, host, (u64)l);
		n += l, host += l + (host[l] == '.');
	}
	o[n++] = 0, o[n++] = 0, o[n++] = 1, o[n++] = 0, o[n++] = 1;
	return n;
}

// Zero when this is not the answer to the question that was asked.
int dns_read(const u8 *p, u64 n, u16 id, const char *host, u32 *ip)
{
	u8 q[300];
	int k = dns_ask(q, id, host);
	if (k < 0)
		return k;
	if (n < (u64)k || p[0] != q[0] || p[1] != q[1] || !(p[2] & 0x80) || p[4] || p[5] != 1)
		return 0;
	for (int i = 12; i < k; i++)
		if (lower(p[i]) != lower(q[i]))
			return 0;
	int code = p[3] & 15, answers = p[6] << 8 | p[7];
	if (code)
		return code == 3 ? E_NOHOST : E_ANSWER;
	u64 at = (u64)k;
	while (answers--) {
		while (at < n && p[at] && p[at] < 0xC0)
			at += p[at] + 1u;
		at += at < n && p[at] ? 2 : 1;
		if (at + 10 > n)
			break;
		int type = p[at] << 8 | p[at + 1], class = p[at + 2] << 8 | p[at + 3];
		u64 l = (u64)p[at + 8] << 8 | p[at + 9];
		at += 10;
		if (at + l > n)
			break;
		if (type == 1 && class == 1 && l == 4) {
			*ip = (u32)p[at] << 24 | (u32)p[at + 1] << 16 | (u32)p[at + 2] << 8 | p[at + 3];
			return 1;
		}
		at += l;  // Another name for it. Its address comes later in the same answer.
	}
	return E_NOHOST;
}

// Cuts the next line out of b. The end of the line has to be there.
static char *next_line(u8 *b, u64 n, u64 *at)
{
	u64 i = *at;
	char *s = (char *)b + i;
	while (i < n && b[i] != '\n')
		i++;
	if (i == n)
		return NULL;
	*at = i + 1;
	b[i] = 0;
	if (i && b[i - 1] == '\r' && (char *)b + i > s)
		b[i - 1] = 0;
	return s;
}

static int read_head(struct http *h, u8 *b, u64 n)
{
	u64 end = 0, at = 0;
	for (u64 i = 1; i < n && !end; i++)
		if (b[i] == '\n' && (b[i - 1] == '\n' || (i > 2 && b[i - 1] == '\r' && b[i - 2] == '\n')))
			end = i + 1;
	if (!end)
		return n > 65536 ? E_ANSWER : 0;
	char *s = next_line(b, end, &at);
	if (!s || strncmp(s, "HTTP/1.", 7) || !s[7] || s[8] != ' ')
		return E_ANSWER;
	h->status = 0;
	for (int i = 9; i < 12; i++) {
		if (s[i] < '0' || s[i] > '9')
			return E_ANSWER;
		h->status = h->status * 10 + s[i] - '0';
	}
	while (at < end && (s = next_line(b, end, &at)) && *s) {
		char *v = strchr(s, ':');
		if (!v)
			continue;
		for (v++; *v == ' ' || *v == '\t';)
			v++;
		if (starts(s, "content-length:")) {
			u64 l = 0;
			int d = 0;
			for (; v[d] >= '0' && v[d] <= '9'; d++)
				if (d < 15)
					l = l * 10 + (u64)(v[d] - '0');
			if (!d || d > 14 || (v[d] && v[d] != ' ') || (h->known && l != h->length))
				return E_ANSWER;
			h->known = 1, h->length = l;
		} else if (starts(s, "transfer-encoding:")) {
			if (!starts(v, "chunked"))
				return E_ANSWER;
			h->chunked = 1;
		} else if (starts(s, "content-type:")) {
			strlcpy(h->type, v, sizeof h->type);
		} else if (starts(s, "location:")) {
			strlcpy(h->place, v, sizeof h->place);
		} else if (starts(s, "content-encoding:") && !starts(v, "identity")) {
			if (!starts(v, "gzip") && !starts(v, "x-gzip"))
				return E_ANSWER;  // Packed in a way that nobody asked for.
			h->packed = 1;
		}
	}
	if (h->status == 204 || h->status == 304)
		h->known = 1, h->length = 0, h->chunked = 0;
	h->head = end;
	return 1;
}

// Walks over the pieces, and moves them together when `move` is set.
static i64 pieces(u8 *b, u64 n, u64 at, int move)
{
	u64 out = 0;
	for (;;) {
		u64 l = 0;
		int d = 0;
		for (; at < n; at++, d++) {
			int c = lower(b[at]), v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
			if (v < 0)
				break;
			if (d > 7)
				return E_ANSWER;
			l = l << 4 | (u64)v;
		}
		if (at == n)
			return E_AGAIN;
		if (!d)
			return E_ANSWER;
		while (at < n && b[at] != '\n')
			at++;
		if (at == n)
			return E_AGAIN;
		at++;
		if (!l)
			return (i64)out;
		if (l + 2 > n - at)
			return E_AGAIN;
		if (move)
			memmove(b + out, b + at, l);
		out += l, at += l;
		if (b[at] == '\r')
			at++;
		if (b[at++] != '\n')
			return E_ANSWER;
	}
}

int http_read(struct http *h, u8 *b, u64 n, int end)
{
	if (!h->head) {
		int e = read_head(h, b, n);
		if (e <= 0)
			return e < 0 ? e : end ? E_ANSWER : 0;
		if (h->status < 200)  // Nobody asked for an answer in two steps.
			return E_ANSWER;
	}
	if (h->chunked) {
		// It is looked at again only when the last piece may have come.
		if (!end && !(n >= 5 && !memcmp(b + n - 5, "0\r\n\r\n", 5)) && !(n >= 2 && b[n - 1] == '\n' && b[n - 2] == '\n'))
			return 0;
		i64 k = pieces(b, n, h->head, 0);
		return k >= 0 ? 1 : k == E_AGAIN && !end ? 0 : k == E_AGAIN ? E_RESET : (int)k;
	}
	if (h->known)
		return n - h->head >= h->length ? 1 : end ? E_RESET : 0;
	return end;
}

i64 http_body(struct http *h, u8 *b, u64 n)
{
	if (h->chunked)
		return pieces(b, n, h->head, 1);
	u64 l = h->known ? h->length : n - h->head;
	memmove(b, b + h->head, l);
	return (i64)l;
}
