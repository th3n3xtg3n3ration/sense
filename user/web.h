// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#pragma once
#include "http.h"

struct page { int status; char type[96], url[URL_MAX]; u8 *body; u64 size; };
int web_find(const char *host, u32 *ip);  // Asks the name server.
// Fetches a page. `from` is the page whose link this is, or NULL when a person
// wrote the address. The caller frees the body, which ends with a zero.
int web_get(const char *url, const char *from, struct page *p);
// The same, and gives the server the words of a form. They are sent once: only the server that they
// were written for may ask for them at another place.
int web_send(const char *url, const char *from, const char *words, u64 n, struct page *p);
