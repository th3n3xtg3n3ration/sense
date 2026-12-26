// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Reports of keyboards, mice and tablets, right ones and broken ones.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../kernel/hid.h"

static struct { u16 type, code; i32 value; } got[64];
static int ngot;
static void emit(u16 type, u16 code, i32 value)
{
	if (type == 3 && (value < 0 || value > 32767))
		printf("FAILED: the pointer is at %d\n", value), exit(1);
	if (ngot < 64)
		got[ngot].type = type, got[ngot].code = code, got[ngot++].value = value;
}
static void want(const char *what, int n, const int (*w)[3])
{
	int ok = n == ngot;
	for (int i = 0; ok && i < n; i++)
		ok = got[i].type == w[i][0] && got[i].code == w[i][1] && got[i].value == w[i][2];
	if (!ok) {
		printf("FAILED: %s\n", what);
		for (int i = 0; i < ngot; i++)
			printf("  %d %d %d\n", got[i].type, got[i].code, got[i].value);
		exit(1);
	}
	ngot = 0;
}
#define WANT(what, ...) do { static const int w[][3] = {__VA_ARGS__}; want(what, sizeof w / sizeof *w, w); } while (0)

// A plain mouse with a wheel, a tablet, and a receiver whose mouse has 12-bit steps in report 2, behind keys in report 1.
static const u8 mouse[] = {5, 1, 9, 2, 0xA1, 1, 9, 1, 0xA1, 0, 5, 9, 0x19, 1, 0x29, 3, 0x15, 0, 0x25, 1, 0x95, 3, 0x75, 1, 0x81, 2, 0x95, 1, 0x75, 5, 0x81, 1,
			   5, 1, 9, 0x30, 9, 0x31, 9, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 8, 0x95, 3, 0x81, 6, 0xC0, 0xC0};
static const u8 tablet[] = {5, 1, 9, 2, 0xA1, 1, 9, 1, 0xA1, 0, 5, 9, 0x19, 1, 0x29, 3, 0x15, 0, 0x25, 1, 0x95, 3, 0x75, 1, 0x81, 2, 0x95, 1, 0x75, 5, 0x81, 1,
			    5, 1, 9, 0x30, 9, 0x31, 0x15, 0, 0x26, 0xFF, 0x7F, 0x35, 0, 0x46, 0xFF, 0x7F, 0x75, 16, 0x95, 2, 0x81, 2,
			    5, 1, 9, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x35, 0, 0x45, 0, 0x75, 8, 0x95, 1, 0x81, 6, 0xC0, 0xC0};
static const u8 receiver[] = {5, 1, 9, 6, 0xA1, 1, 0x85, 1, 5, 7, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0, 0x25, 1, 0x75, 1, 0x95, 8, 0x81, 2, 0xC0,
			      5, 1, 9, 2, 0xA1, 1, 0x85, 2, 9, 1, 0xA1, 0, 5, 9, 0x19, 1, 0x29, 16, 0x15, 0, 0x25, 1, 0x95, 16, 0x75, 1, 0x81, 2,
			      5, 1, 0x16, 1, 0xF8, 0x26, 0xFF, 7, 0x75, 12, 0x95, 2, 9, 0x30, 9, 0x31, 0x81, 6, 0xC0, 0xC0};

int main(void)
{
	struct hid_map m;
	struct hid_point p = {16384, 16384, 0};
	if (hid_parse(mouse, sizeof mouse, &m) || !m.x.rel || m.ids)
		return puts("FAILED: the mouse"), 1;
	hid_move(&m, &p, (u8[]){1, 10, 0xF6, 0}, 4, emit);
	WANT("a mouse moves with a button", {3, 0, 16640}, {3, 1, 15975}, {1, 272, 1});
	hid_move(&m, &p, (u8[]){2, 0, 0, 0xFF}, 4, emit);
	WANT("the other button and the wheel", {1, 272, 0}, {1, 273, 1}, {2, 8, -1});
	hid_move(&m, &p, (u8[]){2, 0}, 2, emit);
	want("a short report", 0, NULL);
	if (hid_parse(tablet, sizeof tablet, &m) || m.x.rel)
		return puts("FAILED: the tablet"), 1;
	hid_move(&m, &p, (u8[]){0, 0, 0x40, 0xFF, 0x7F, 1}, 6, emit);
	WANT("a tablet", {3, 0, 16384}, {3, 1, 32767}, {1, 273, 0}, {2, 8, 1});
	if (hid_parse(receiver, sizeof receiver, &m) || m.id != 2 || !m.ids || m.x.size != 12 || m.button[0].at != 0)
		return puts("FAILED: the receiver"), 1;
	hid_move(&m, &p, (u8[]){2, 1, 0, 0xFF, 0x0F, 0x80}, 6, emit);
	WANT("12-bit steps", {3, 0, 16359}, {3, 1, 0}, {1, 272, 1});
	hid_move(&m, &p, (u8[]){1, 0, 0, 5, 0, 0}, 6, emit);
	want("the report of the keys", 0, NULL);
	u8 none[8] = {0}, a[8] = {2, 0, 4}, ab[8] = {0, 0, 5, 4}, full[8] = {0, 0, 1, 1, 1, 1, 1, 1};
	hid_keys(none, a, emit);
	WANT("shift and a", {1, 42, 1}, {1, 30, 1});
	hid_keys(a, ab, emit);
	WANT("b as well", {1, 42, 0}, {1, 48, 1});
	hid_keys(ab, full, emit);
	want("too many keys", 0, NULL);
	static const u16 known[][2] = {{0x28, 28}, {0x29, 1}, {0x2C, 57}, {0x3A, 59}, {0x45, 88}, {0x4C, 111}, {0x4F, 106}, {0x50, 105}, {0x51, 108}, {0x52, 103}, {0x58, 96}, {0x64, 86}, {0xE6, 100}, {0, 0}, {0xFF, 0}, {0x38, 53}};
	for (u32 i = 0; i < sizeof known / sizeof *known; i++)
		if (hid_key((u8)known[i][0]) != known[i][1])
			return printf("FAILED: key %x is %d\n", known[i][0], hid_key((u8)known[i][0])), 1;
	srand(7);
	int good = 0;
	for (int i = 0; i < 400000; i++) {
		static const struct { const u8 *d; u32 n; } from[] = {{mouse, sizeof mouse}, {tablet, sizeof tablet}, {receiver, sizeof receiver}};
		u32 k = (u32)rand() % 3, n = from[k].n;
		u8 *d = malloc(n);
		memcpy(d, from[k].d, n);
		for (int c = rand() % 6; c >= 0; c--)
			d[(u32)rand() % n] = (u8)rand();
		n = rand() % 4 ? n : (u32)rand() % (n + 1);
		if (!hid_parse(d, n, &m)) {
			good++;
			u32 len = (u32)rand() % 20;
			u8 *r = malloc(len + 1);
			for (u32 j = 0; j < len; j++)
				r[j] = (u8)rand();
			if (len && rand() % 2)
				r[0] = m.id;
			ngot = 0, hid_move(&m, &p, r, len, emit);
			free(r);
		}
		free(d);
	}
	printf("hid: ok, 400000 broken descriptions, %d of them could still move a pointer\n", good);
	return 0;
}
