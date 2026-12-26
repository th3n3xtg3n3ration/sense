// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#pragma once
#include "../include/abi.h"

// The ciphers of the disk. All of them work with plain numbers only, since the kernel uses no
// vector registers, and none looks anything up at a place that depends on a secret, except for
// the second half of Argon2id, which is made that way.
void chacha(const u8 key[32], const u8 nonce[24], u64 block, u8 *d, u64 n);  // XChaCha20, from a block of 64 bytes on. Twice is nothing.
void seal_tag(const u8 key[32], const u8 nonce[24], const u8 *d, u64 n, u8 tag[16]);  // Poly1305 with a key from XChaCha20. Not for a nonce of chacha().
int same(const u8 *a, const u8 *b, u32 n);                                   // Takes as long, wherever the difference is.
void blake2b(u8 *out, u32 len, const void *a, u64 an, const void *b, u64 bn);
struct argon { u64 v[128]; };
// Argon2id with one lane. `m` has `kb` places of 1 KB, and kb is a multiple of 4.
void argon2id(const u8 *word, u32 n, const u8 salt[16], u32 rounds, struct argon *m, u32 kb, u8 out[32]);
