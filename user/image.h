// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Pictures: PNG and JPEG files become dots.
#pragma once
#include "sense.h"

// Dots are 0xAARRGGBB. A large picture is made smaller while it is read, by a round factor, so that
// it needs at most IMAGE_DOTS. The file's own size is in full_w and full_h.
#define IMAGE_DOTS 6000000
struct image { u32 *px; int w, h, full_w, full_h; };
int image_open(struct image *p, const u8 *file, u64 size);  // 0, E_INVAL for no such picture, or E_NOMEM.

// A dot of the picture at another size, over the colour behind it. Smaller ones are averages.
u32 image_dot(const struct image *p, u32 bg, int x, int y, float scale);
#define PICTURE_TALL 1600  // The tallest picture on a page, in the units of a window.
