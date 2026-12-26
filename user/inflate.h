// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#pragma once
#include "sense.h"

// Unpacks a raw stream of "deflate". Gives how many bytes came out, or -1 when it is broken or too large.
i64 inflate(const u8 *in, u64 size, u8 *out, u64 max);
i64 gunzip(const u8 *in, u64 size, u8 **out, u64 max);  // The same for "gzip". A zero stands after the bytes.
