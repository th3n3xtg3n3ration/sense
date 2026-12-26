// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "kernel.h"

u32 crc32(u32 crc, const void *data, u64 n)
{
	static u32 table[256];
	const u8 *p = data;
	if (!table[1])
		for (u32 i = 0; i < 256; i++) {
			u32 c = i;
			for (int k = 0; k < 8; k++)
				c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
			table[i] = c;
		}
	crc = ~crc;
	while (n--)
		crc = table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
	return ~crc;
}
