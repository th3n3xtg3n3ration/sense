// Pictures: PNG and JPEG files become dots. Also what "inflate" undoes, which PNG and web pages use.
#pragma once
#include "sense.h"

// Dots are 0xAARRGGBB. A large picture is made smaller while it is read, by a round factor, so that
// it needs at most IMAGE_DOTS. The file's own size is in full_w and full_h.
#define IMAGE_DOTS 6000000
struct image { u32 *px; int w, h, full_w, full_h; };
int image_open(struct image *p, const u8 *file, u64 size);  // 0, E_INVAL for no such picture, or E_NOMEM.

// Unpacks a raw stream of "deflate". Gives how many bytes came out, or -1 when it is broken or too large.
i64 inflate(const u8 *in, u64 size, u8 *out, u64 max);
