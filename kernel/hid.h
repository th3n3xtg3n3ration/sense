// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#pragma once
#include "../include/abi.h"

// What a mouse or a tablet says about its own reports. A place is counted in bits.
struct hid_field { u16 at; u8 size, rel; i32 min, max; };
struct hid_map { struct hid_field x, y, wheel, button[3]; u8 id, ids; };
struct hid_point { i32 x, y; u8 buttons; };  // Where the pointer is, from 0 to 32767.
typedef void hid_emit(u16 type, u16 code, i32 value);

int hid_parse(const u8 *d, u32 n, struct hid_map *m);  // 0 when it can move a pointer.
void hid_move(const struct hid_map *m, struct hid_point *p, const u8 *report, u32 n, hid_emit *emit);
void hid_keys(const u8 was[8], const u8 now[8], hid_emit *emit);
int hid_key(u8 usage);                                 // The number that the rest of the system knows, or 0.
