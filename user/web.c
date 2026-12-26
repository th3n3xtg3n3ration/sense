// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Fetches pages: finds the server, makes the connection secure, asks, and
// follows when it is sent elsewhere.
#include "web.h"
#include "inflate.h"
#include "tls.h"

#define SIZE_MAX (24u << 20)
asm(".section .rodata\n.balign 16\nroots: .incbin \"assets/roots.bin\"\nroots_end:\n.text");
extern const u8 roots[] __attribute__((visibility("hidden"))), roots_end[] __attribute__((visibility("hidden")));

int web_find(const char *host, u32 *ip)
{
	struct sz_net net;
	u8 q[300], a[1500];
	u16 id;
	if (ip_parse(host, ip))
		return 0;
	int e = E_NONET, fd;
	for (int i = 0; i < 3; i++) {
		// The first call may come before the machine has an address.
		for (int k = 0; k < 50 && !SYS(SYS_NET, &net) && net.up && !net.dns; k++)
			sleep_ms(100);
		if (!net.dns)
			return E_NONET;
		if ((e = random_bytes(&id, 2)))
			return e;
		int n = dns_ask(q, id, host);
		if (n < 0)
			return n;
		fd = (int)SYS(SYS_CONNECT, NET_UDP, net.dns, 53, 3000);
		if (fd < 0)
			return fd;
		e = E_TIMEOUT;
		if (write(fd, q, (u64)n) == n)
			for (u64 end = now_us() + 2500000; now_us() < end;) {
				i64 k = read_wait(fd, a, sizeof a, 2500);
				if (k <= 0)
					break;
				int r = dns_read(a, (u64)k, id, host, ip);
				if (r)
					e = r > 0 ? 0 : r;
				if (r)
					break;
			}
		close(fd);
		if (e != E_TIMEOUT)
			return e;
	}
	return e;
}

static int once(const struct url *u, int inside, const char *words, u64 nwords, struct http *h, u8 **body, u64 *size)
{
	char q[URL_MAX + 800], more[100] = "";
	struct sz_time t;
	u32 ip;
	int e = web_find(u->host, &ip);
	if (e)
		return e;
	// A page on the internet must not lead into this machine or into the home.
	if (!inside && is_private(ip))
		return E_PERM;
	int fd = (int)SYS(SYS_CONNECT, NET_TCP, ip, u->port, 15000);
	if (fd < 0)
		return fd;
	struct tls *s = NULL;
	SYS(SYS_TIME, &t);
	struct sz_info can;
	if (SYS(SYS_INFO, &can) >= 0)
		tls_plain = !(can.cpu & CPU_AES);
	if (u->secure && !(s = tls_open(fd, u->host, t.unix_s, roots, (u64)(roots_end - roots), &e))) {
		close(fd);
		return e;
	}
	char port[8] = "";
	if (u->port != (u->secure ? 443 : 80))
		fmt(port, sizeof port, ":%d", u->port);
	if (words)
		fmt(more, sizeof more, "Content-Type: application/x-www-form-urlencoded\r\nContent-Length: %d\r\n", (int)nwords);
	int n = fmt(q, sizeof q, "%s %s HTTP/1.1\r\nHost: %s%s\r\nUser-Agent: Sense\r\nAccept: text/html, text/plain, */*;q=0.5\r\n"
		    "Accept-Language: %s\r\nAccept-Encoding: gzip\r\n%sConnection: close\r\n\r\n",
		    words ? "POST" : "GET", u->path, u->host, port, lang_get() ? "en, tr;q=0.5" : "tr, en;q=0.5", more);
	i64 k = s ? tls_write(s, q, (u64)n) : write(fd, q, (u64)n);
	for (u64 at = 0; k >= 0 && words && at < nwords; at += (u64)k)
		if (!(k = s ? tls_write(s, words + at, MIN(nwords - at, 1024)) : write(fd, words + at, MIN(nwords - at, 1024))))
			k = E_RESET;
	u64 have = 0, cap = 1 << 16;
	u8 *b = malloc(cap + 1);
	e = k < 0 ? (int)k : b ? 0 : E_NOMEM;
	for (u64 end = now_us() + 120000000ull; !e;) {
		if (have == cap) {
			u8 *more = cap < SIZE_MAX ? realloc(b, MIN(cap * 2, SIZE_MAX) + 1) : NULL;
			if (!more) {
				e = cap < SIZE_MAX ? E_NOMEM : E_NOSPC;
				break;
			}
			b = more, cap = MIN(cap * 2, SIZE_MAX);
		}
		k = s ? tls_read(s, b + have, cap - have) : read_wait(fd, b + have, cap - have, 30000);
		if (k < 0 || now_us() > end) {
			e = k < 0 ? (int)k : E_TIMEOUT;
			break;
		}
		have += (u64)k;
		e = http_read(h, b, have, !k);
	}
	if (s)
		tls_close(s);
	close(fd);
	if (e < 0) {
		free(b);
		return e;
	}
	k = http_body(h, b, have);
	if (k < 0) {
		free(b);
		return (int)k;
	}
	b[k] = 0;
	if (h->packed && k) {
		u8 *plain;
		k = gunzip(b, (u64)k, &plain, SIZE_MAX);
		free(b), b = plain;
		if (k < 0)
			return E_ANSWER;
	}
	*body = b, *size = (u64)k;
	return 0;
}

int web_get(const char *address, const char *from, struct page *p) { return web_send(address, from, NULL, 0, p); }

int web_send(const char *address, const char *from, const char *words, u64 n, struct page *p)
{
	struct url u, f;
	struct http h;
	u32 ip;
	memset(p, 0, sizeof *p);
	int e = url_parse(address, &u), inside = !from;
	if (e)
		return e;
	if (from && !(e = url_parse(from, &f)) && !(e = web_find(f.host, &ip)))
		inside = is_private(ip);
	if (e)
		return e;
	for (int i = 0; i < 6; i++) {
		int was = inside;
		memset(&h, 0, sizeof h);
		url_text(&u, p->url);
		if ((e = once(&u, inside, words, n, &h, &p->body, &p->size)))
			return e;
		p->status = h.status;
		strlcpy(p->type, h.type, sizeof p->type);
		if ((h.status != 301 && h.status != 302 && h.status != 303 && h.status != 307 && h.status != 308) || !h.place[0])
			return 0;
		free(p->body);
		p->body = NULL;
		char next[URL_MAX];
		struct url v;
		if ((e = url_join(p->url, h.place, next)) || (e = url_parse(next, &v)))
			return e;
		if (u.secure && !v.secure)
			return E_TLS;  // From a secure page to one that is not.
		if (h.status < 307)
			words = NULL;  // The server has them, and shows its answer there.
		else if (words && (u.secure != v.secure || u.port != v.port || strcmp(u.host, v.host)))
			return E_PERM;
		// Only an address inside may go on to another one inside.
		inside = was && !web_find(u.host, &ip) && is_private(ip);
		u = v;
	}
	return E_ANSWER;
}
