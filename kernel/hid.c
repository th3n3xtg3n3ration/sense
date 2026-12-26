// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// What keyboards, mice and tablets say (USB HID). The bytes come from whatever is plugged in, so
// nothing here trusts a number in them.
#include "hid.h"

// From the numbers of USB, from 4 on, to those that the virtual keyboard sends as well.
static const u8 KEYS[] = {30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38, 50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44,  // a to z
			  2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 28, 1, 14, 15, 57, 12, 13, 26, 27, 43, 43, 39, 40, 41, 51, 52, 53, 58,
			  59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 87, 88, 99, 70, 119, 110, 102, 104, 111, 107, 109, 106, 105, 108, 103,
			  69, 98, 55, 74, 78, 96, 79, 80, 81, 75, 76, 77, 71, 72, 73, 82, 83, 86, 127};
static const u8 SIDES[] = {29, 42, 56, 125, 97, 54, 100, 126};

int hid_key(u8 usage)
{
	if (usage >= 0xE0 && usage < 0xE8)
		return SIDES[usage - 0xE0];
	return usage >= 4 && usage - 4u < sizeof KEYS ? KEYS[usage - 4] : 0;
}

static int among(const u8 *r, u8 k)
{
	for (int i = 2; i < 8; i++)
		if (r[i] == k)
			return 1;
	return 0;
}

void hid_keys(const u8 was[8], const u8 now[8], hid_emit *emit)
{
	if (now[2] == 1)  // Too many keys at once: the keyboard does not know which.
		return;
	for (int i = 0; i < 8; i++)
		if ((was[0] ^ now[0]) >> i & 1)
			emit(1, SIDES[i], now[0] >> i & 1);
	for (int i = 2; i < 8; i++)
		if (hid_key(was[i]) && !among(now, was[i]))
			emit(1, (u16)hid_key(was[i]), 0);
	for (int i = 2; i < 8; i++)
		if (hid_key(now[i]) && !among(was, now[i]))
			emit(1, (u16)hid_key(now[i]), 1);
}

int hid_parse(const u8 *d, u32 n, struct hid_map *m)
{
	u32 page = 0, size = 0, count = 0, id = 0, usages[16], nu = 0, lo = 0, hi = 0, bits[256] = {0};
	i32 min = 0, max = 0;
	*m = (struct hid_map){0};
	for (u32 i = 0; i < n;) {
		u8 b = d[i++];
		u32 k = (b & 3) == 3 ? 4 : b & 3, v = 0;
		if (b == 0xFE) {  // A long item. Nobody uses them.
			i += i < n ? 2u + d[i] : 0;
			continue;
		}
		if (k > n - i)
			break;
		for (u32 j = 0; j < k; j++)
			v |= (u32)d[i + j] << 8 * j;
		i += k;
		i32 s = k == 1 ? (signed char)v : k == 2 ? (short)v : (i32)v;
		switch (b & 0xFC) {
		case 0x04: page = v & 0xFFFF; break;
		case 0x14: min = s; break;
		case 0x24: max = min < 0 ? s : (i32)v; break;
		case 0x74: size = v; break;
		case 0x94: count = v; break;
		case 0x84: id = v & 0xFF, m->ids = 1; break;
		case 0x08:
			if (nu < 16)
				usages[nu++] = k == 4 ? v : page << 16 | v;
			break;
		case 0x18: lo = k == 4 ? v : page << 16 | v; break;
		case 0x28: hi = k == 4 ? v : page << 16 | v; break;
		case 0x80:
			if (size > 32 || count > 4096 || bits[id] + size * count > 32768)
				return -1;
			for (u32 j = 0; j < count && !(v & 1) && size; j++) {  // Bit 0 is set for bits that mean nothing.
				u32 u = nu ? usages[j < nu ? j : nu - 1] : lo && lo + j <= hi ? lo + j : 0;
				struct hid_field f = {(u16)(bits[id] + j * size), (u8)size, v >> 2 & 1, min, max}, *to = 0;
				if (u == 0x10030)
					to = &m->x;
				else if (u == 0x10031)
					to = &m->y;
				else if (u == 0x10038)
					to = &m->wheel;
				else if (u > 0x90000 && u <= 0x90003)
					to = &m->button[u - 0x90001];
				if (!to || to->size || (m->id != id && m->x.size))
					continue;
				if (to == &m->x) {  // What came before belongs to another report.
					if (m->id != id)
						*m = (struct hid_map){.ids = m->ids};
					m->id = (u8)id;
				} else if (!m->x.size && m->id != id) {
					*m = (struct hid_map){.ids = m->ids, .id = (u8)id};
					to->size = 0;
				}
				*to = f;
			}
			bits[id] += size * count;
			// fall through
		case 0x90: case 0xB0: case 0xA0: case 0xC0:  // The other main items end the short notes too.
			nu = 0, lo = hi = 0;
		}
	}
	return m->x.size && m->y.size && m->x.rel == m->y.rel && (m->x.rel || (m->x.max > m->x.min && m->y.max > m->y.min)) ? 0 : -1;
}

static int value(const struct hid_field *f, const u8 *r, u32 n, i32 *out)
{
	u64 v = 0;
	if (!f->size || (u32)f->at + f->size > n * 8)
		return 0;
	for (u32 i = 0; i < f->size; i++)
		v |= (u64)(r[(f->at + i) / 8] >> (f->at + i) % 8 & 1) << i;
	if (f->min < 0 && v >> (f->size - 1) & 1)
		v |= ~0ull << f->size;
	*out = (i32)v;
	return 1;
}

static i32 clamp(i64 v) { return v < 0 ? 0 : v > 32767 ? 32767 : (i32)v; }

void hid_move(const struct hid_map *m, struct hid_point *p, const u8 *r, u32 n, hid_emit *emit)
{
	i32 x, y, v;
	if (m->ids) {
		if (!n || r[0] != m->id)
			return;
		r++, n--;
	}
	if (value(&m->x, r, n, &x) && value(&m->y, r, n, &y)) {
		if (m->x.rel)  // The screen is 1280 wide and 800 high, and one step is one dot of it.
			x = clamp(p->x + (i64)x * 32768 / 1280), y = clamp(p->y + (i64)y * 32768 / 800);
		else
			x = clamp(((i64)x - m->x.min) * 32767 / ((i64)m->x.max - m->x.min)), y = clamp(((i64)y - m->y.min) * 32767 / ((i64)m->y.max - m->y.min));
		if (x != p->x)
			emit(3, 0, x);
		if (y != p->y)
			emit(3, 1, y);
		p->x = x, p->y = y;
	}
	for (int i = 0; i < 3; i++)
		if (value(&m->button[i], r, n, &v) && !v != !(p->buttons >> i & 1))
			p->buttons ^= (u8)(1 << i), emit(1, (u16)(272 + i), !!v);
	if (value(&m->wheel, r, n, &v) && v)
		emit(2, 8, v < -8 ? -8 : v > 8 ? 8 : v);
}
