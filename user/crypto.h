// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#pragma once
#include "sense.h"

struct sha { u64 h[8], n; int size, block; u8 b[128]; };
void sha_init(struct sha *s, int bits);  // 256, 384 or 512.
void sha_add(struct sha *s, const void *data, u64 n);
void sha_end(struct sha *s, u8 *out);
void sha(int bits, const void *data, u64 n, u8 *out);
void hmac(const u8 *key, u64 klen, const void *data, u64 n, u8 out[32]);  // With SHA-256.
void hmac_with(int bits, const u8 *key, u64 klen, const void *data, u64 n, u8 *out);
int same(const void *a, const void *b, u64 n);  // Always takes the same time.

enum { AES128_GCM = 0x1301, AES256_GCM = 0x1302, CHACHA20 = 0x1303 };
// Both work in place. The tag is the 16 bytes after the data.
void seal(int cipher, const u8 *key, const u8 nonce[12], const u8 *aad, u64 alen, u8 *d, u64 n);
int unseal(int cipher, const u8 *key, const u8 nonce[12], const u8 *aad, u64 alen, u8 *d, u64 n);

void x25519(u8 out[32], const u8 secret[32], const u8 point[32]);
// The same on the curve P-256. A point is a 4 and its two numbers, and NULL is the point that all begin with.
// 0 when the point is not on the curve.
int p256(u8 out[65], const u8 secret[32], const u8 *point);
// 1 when the signature is right.
int rsa_check(int pss, int bits, const u8 *hash, const u8 *n, u64 nlen, const u8 *e, u64 elen, const u8 *sig, u64 slen);
int ecdsa_check(int curve, const u8 *hash, u64 hlen, const u8 *key, u64 klen, const u8 *r, u64 rlen, const u8 *s, u64 slen);
