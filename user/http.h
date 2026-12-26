// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Reading what comes from the web: addresses, answers of name servers, and HTTP.
// Nothing here talks to anybody, so tests/web_test.c can feed it with rubbish.
#pragma once
#include "sense.h"

#define URL_MAX 800
#define FORM_MAX 32768  // The words of a form, as they are sent.
struct url { int secure, port; char host[254], path[URL_MAX]; };
int url_parse(const char *s, struct url *u);              // Without a scheme it is https.
void url_text(const struct url *u, char *out);            // out has URL_MAX bytes.
int url_join(const char *base, const char *link, char *out);  // The same, for a link on a page.
u64 form_text(const char *const *name, const char *const *value, int n, char *out, u64 max);  // Zero when there is no room.
int url_ask(const char *action, const char *const *name, const char *const *value, int n, char *out);  // The address that a form asks for.
int ip_parse(const char *s, u32 *ip);
int is_private(u32 ip);                                   // An address of this machine or of the home.

int dns_ask(u8 *out, u16 id, const char *host);           // The length, at most 300.
int dns_read(const u8 *p, u64 n, u16 id, const char *host, u32 *ip);

struct http {
	int status, chunked, known, complete, packed;  // known: the length was told.
	u64 head, length;
	char type[96], place[URL_MAX];         // The place is where to look instead.
};
// Looks at all that has come so far. 1 when it is whole, 0 when more is needed,
// or an error. `end` tells that nothing more will come.
int http_read(struct http *h, u8 *b, u64 n, int end);
i64 http_body(struct http *h, u8 *b, u64 n);              // Moves the body to b, and gives its size.
