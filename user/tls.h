// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#pragma once
#include "sense.h"

// A secure connection (TLS 1.3, or 1.2 with a server that knows no better) over a file that is already open. The roots are
// the ones who may say who a server is (tools/roots.py). NULL and *err when it
// cannot be made, or when the server cannot prove that it is `host`.
struct tls;
extern int tls_plain;  // Set for a processor without AES. Then only ChaCha20 is offered, which needs nothing special.
struct tls *tls_open(int fd, const char *host, u64 unix_s, const u8 *roots, u64 roots_len, int *err);
i64 tls_read(struct tls *t, void *b, u64 n);  // 0 only when the other side has said that this is all.
i64 tls_write(struct tls *t, const void *b, u64 n);
void tls_close(struct tls *t);  // Leaves the file open.

// x509.c. The list is as it comes in the message of TLS 1.3.
int cert_check(const u8 *list, u64 len, const char *host, u64 now, const u8 *roots, u64 roots_len);
// In TLS 1.2 (`old`) RSA may still sign without its random part, and any curve goes with any hash.
int cert_signed(const u8 *list, int old, int scheme, const u8 *data, u64 n, const u8 *sig, u64 slen);
