// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// A Raspberry Pi 4: its mailbox, screen, SD card, random numbers, power and processors. The rest of
// the kernel is the same as on the virtual machine, and this file is asked only when `pi` is set.
//
// The board has memory from 0 on. Sense uses what begins at 1 GB, as on the virtual machine. The
// first gigabyte belongs to the graphics chip and its picture. It is mapped without a cache, so what
// is written there can be seen by the chip at once.
#include "kernel.h"

#define DEV 0xFE000000ull
#define MBOX (DEV + 0xB880)
#define PM (DEV + 0x100000)
#define RNG (DEV + 0x104000)
#define NOTE 0x70000ull         // Free memory in the first gigabyte, for what the chip is asked.

int pi;

static void wait_us(u64 us)
{
	for (u64 end = now_us() + us; now_us() < end;)
		asm volatile("yield");
}

// Asks the chip one thing: `n` numbers go in and come back in the same place.
static int ask(u32 tag, u32 *v, u32 n)
{
	u32 *b = p2v(NOTE);
	b[0] = (6 + n) * 4, b[1] = 0, b[2] = tag, b[3] = n * 4, b[4] = 0;
	for (u32 i = 0; i < n; i++)
		b[5 + i] = v[i];
	b[5 + n] = 0;
	barrier();
	while (r32(MBOX + 0x18) & 1u << 31)
		;
	w32(MBOX + 0x20, (u32)NOTE | 8);
	do {
		while (r32(MBOX + 0x18) & 1u << 30)
			;
	} while (r32(MBOX) != ((u32)NOTE | 8));
	barrier();
	for (u32 i = 0; i < n; i++)
		v[i] = b[5 + i];
	return b[1] == 0x80000000 ? 0 : E_IO;
}

// The number of the board says how much memory it has. The part above 3 GB is where the devices are.
u32 pi_ram_mb(void)
{
	u32 rev = 0;
	if (ask(0x00010002, &rev, 1) || !(rev & 1u << 23))
		return 0;
	u32 mb = 256u << (rev >> 20 & 7);
	return mb > 1024 ? MIN(mb, 3072) - 1024 : 0;
}

int pi_fb(int w, int h)
{
	// All in one question, since the chip makes the picture when it has the last answer.
	static const u32 q[] = {0, 0, 0x48003, 8, 0, 0, 0, 0x48004, 8, 0, 0, 0, 0x48005, 4, 0, 32, 0x48006, 4, 0, 0, 0x40001, 8, 0, 4096, 0, 0x40008, 4, 0, 0, 0};
	u32 *b = p2v(NOTE);
	for (u32 i = 0; i < sizeof q / 4; i++)
		b[i] = q[i];
	b[0] = sizeof q, b[5] = b[10] = (u32)w, b[6] = b[11] = (u32)h;
	barrier();
	while (r32(MBOX + 0x18) & 1u << 31)
		;
	w32(MBOX + 0x20, (u32)NOTE | 8);
	do {
		while (r32(MBOX + 0x18) & 1u << 30)
			;
	} while (r32(MBOX) != ((u32)NOTE | 8));
	barrier();
	if (b[1] != 0x80000000 || !b[23] || b[28] != (u32)w * 4 || b[5] != (u32)w || b[6] != (u32)h)
		return E_NOENT;
	fb = p2v(b[23] & 0x3FFFFFFF);
	fb_w = w, fb_h = h;
	return 0;
}

int pi_rng(void *buf, u32 n)
{
	static int there;  // The board that QEMU plays has none.
	if (!there)
		there = device_there(RNG) ? 1 : -1;
	if (there < 0)
		return E_IO;
	w32(RNG, r32(RNG) | 1);
	for (u32 i = 0; i < n; i += 4) {
		for (u64 end = now_us() + 100000; !(r32(RNG + 0x24) & 0xFF);)
			if (now_us() > end)
				return E_IO;
		u32 v = r32(RNG + 0x20);
		memcpy((u8 *)buf + i, &v, MIN(4, n - i));
	}
	return 0;
}

void pi_power(int how)
{
	if (how == POWER_OFF)  // The firmware takes this place to start from as "stay off".
		w32(PM + 0x20, 0x5A000555 | (r32(PM + 0x20) & 0xFFFFFAAA));
	w32(PM + 0x24, 0x5A00000A);
	w32(PM + 0x1C, 0x5A000020 | (r32(PM + 0x1C) & 0xFFFFFFCF));
	wait_us(1000000);
}

// The other three wait in the firmware until an address is at their place.
int pi_cpu(int i, u64 at)
{
	if (i > 3)
		return 0;
	*(volatile u64 *)p2v(0xD8 + (u64)i * 8) = at;
	asm volatile("dsb sy; sev");
	return 1;
}

// The SD card, by the simple way: the processor moves each word itself.
enum { S_BLOCK = 0x04, S_ARG = 0x08, S_CMD = 0x0C, S_ANSWER = 0x10, S_DATA = 0x20, S_STATE = 0x24, S_POWER = 0x28, S_CLOCK = 0x2C, S_EVENT = 0x30, S_MASK = 0x34 };
enum { CMD_48 = 2 << 16, CMD_136 = 1 << 16, CMD_BUSY = 3 << 16, CMD_CRC = 1 << 19, CMD_DATA = 1 << 21, CMD_READ = 1 << 4, CMD_MANY = 1 << 5 | 1 << 2 | 1 << 1 };
static u64 SD;                  // The reader. The board has two, and the card is in the second. QEMU puts it in the first.
static u32 sd_rca, sd_base;
static int sd_high;

static int sd_event(u32 want)
{
	for (u64 end = now_us() + 1000000; now_us() < end;) {
		u32 e = r32(SD + S_EVENT);
		if (e & 0xFFFF8000) {
			w32(SD + S_EVENT, e);
			w32(SD + S_CLOCK, r32(SD + S_CLOCK) | 3u << 25);  // The lines start afresh.
			while (r32(SD + S_CLOCK) & 3u << 25 && now_us() < end)
				;
			return E_IO;
		}
		if (e & want) {
			w32(SD + S_EVENT, want);
			return 0;
		}
	}
	return E_IO;
}

static int sd_cmd(u32 n, u32 how, u32 arg)
{
	for (u64 end = now_us() + 1000000; r32(SD + S_STATE) & 3;)
		if (now_us() > end)
			return E_IO;
	w32(SD + S_EVENT, 0xFFFFFFFF);
	w32(SD + S_ARG, arg);
	w32(SD + S_CMD, n << 24 | how);
	return sd_event(1);
}

static void sd_speed(u32 hz)
{
	u32 rate[2] = {SD & 0x40000 ? 12 : 1, 0};  // The clock of this reader.
	if (ask(0x00030002, rate, 2) || !rate[1])
		rate[1] = 100000000;
	u32 d = (rate[1] / 2 + hz - 1) / hz, c = r32(SD + S_CLOCK) & ~(0xFFFFu);
	w32(SD + S_CLOCK, c);
	c = (c & ~(0xFu << 16)) | 0xEu << 16 | (d & 0xFF) << 8 | (d >> 8 & 3) << 6 | 1;
	w32(SD + S_CLOCK, c);
	for (u64 end = now_us() + 100000; !(r32(SD + S_CLOCK) & 2) && now_us() < end;)
		;
	w32(SD + S_CLOCK, c | 4);
	wait_us(2000);
}

int pi_disk_rw(u64 sector, void *buf, u32 count, int write)
{
	u32 *p = buf;
	sector += sd_base;
	while (count) {
		u32 n = MIN(count, 256);
		w32(SD + S_BLOCK, n << 16 | 512);
		int e = sd_cmd((write ? 24 : 17) + (n > 1), CMD_48 | CMD_CRC | 1 << 20 | CMD_DATA | (write ? 0 : CMD_READ) | (n > 1 ? CMD_MANY : 0), (u32)(sd_high ? sector : sector * 512));
		for (u32 i = 0; i < n && !e; i++) {
			if ((e = sd_event(write ? 1 << 4 : 1 << 5)))
				break;
			for (int k = 0; k < 128; k++, p++)
				if (write)
					w32(SD + S_DATA, *p);
				else
					*p = r32(SD + S_DATA);
		}
		if (e || (e = sd_event(2)))
			return e;
		sector += n, count -= n;
	}
	return 0;
}

// The card says for itself when what it was given is safe.
int pi_disk_flush(void)
{
	for (u64 end = now_us() + 2000000; now_us() < end;)
		if (!sd_cmd(13, CMD_48 | CMD_CRC | 1 << 20, sd_rca) && (r32(SD + S_ANSWER) >> 9 & 15) == 4)
			return 0;
	return E_IO;
}

static u64 sd_open(void)
{
	w32(SD + S_POWER, 0);
	w32(SD + S_CLOCK, 1u << 24);
	for (u64 end = now_us() + 100000; r32(SD + S_CLOCK) & 1u << 24;)
		if (now_us() > end)
			return 0;
	w32(SD + S_POWER, 0xF << 8);
	wait_us(2000);
	w32(SD + S_MASK, 0xFFFFFFFF);
	sd_speed(400000);
	sd_cmd(0, 0, 0);
	int two = !sd_cmd(8, CMD_48 | CMD_CRC | 1 << 20, 0x1AA);
	u32 ocr = 0;
	for (u64 end = now_us() + 1000000; !(ocr & 1u << 31);) {
		if (now_us() > end || sd_cmd(55, CMD_48 | CMD_CRC | 1 << 20, 0) || sd_cmd(41, CMD_48, 0x00FF8000 | (two ? 1u << 30 : 0)))
			return 0;
		ocr = r32(SD + S_ANSWER);
	}
	sd_high = ocr >> 30 & 1;
	if (sd_cmd(2, CMD_136 | CMD_CRC, 0) || sd_cmd(3, CMD_48 | CMD_CRC | 1 << 20, 0))
		return 0;
	sd_rca = r32(SD + S_ANSWER) & 0xFFFF0000;
	if (sd_cmd(9, CMD_136 | CMD_CRC, sd_rca))
		return 0;
	u32 a[4];  // The card's own description, without its last 8 bits.
	for (int i = 0; i < 4; i++)
		a[i] = r32(SD + S_ANSWER + (u64)i * 4);
	u64 sectors;
	if (a[3] >> 22 & 3)
		sectors = ((u64)(a[1] >> 8 & 0x3FFFFF) + 1) * 1024;
	else
		sectors = ((u64)((a[2] & 3) << 10 | a[1] >> 22) + 1) << ((a[1] >> 7 & 7) + 2 + (a[2] >> 8 & 15) - 9);
	if (sd_cmd(7, CMD_BUSY | CMD_CRC | 1 << 20, sd_rca) || sd_event(2))
		return 0;
	if (!sd_cmd(55, CMD_48 | CMD_CRC | 1 << 20, sd_rca) && !sd_cmd(6, CMD_48 | CMD_CRC | 1 << 20, 2))
		w32(SD + S_POWER, r32(SD + S_POWER) | 2);  // Four lines instead of one.
	sd_speed(25000000);
	return sd_cmd(16, CMD_48 | CMD_CRC | 1 << 20, 512) ? 0 : sectors;
}

// The card also holds what the board starts from. The files of Sense are in the part of the kind 0xDA.
// A card that has no parts at all belongs to Sense as a whole.
u64 pi_disk(void)
{
	static u8 b[512] __attribute__((aligned(4)));
	u64 all = 0;
	for (int i = 1; i >= 0 && !all; i--)
		SD = DEV + (i ? 0x340000 : 0x300000), all = sd_open();
	sd_base = 0;
	if (!all || pi_disk_rw(0, b, 1, 0))
		return 0;
	if (b[510] != 0x55 || b[511] != 0xAA)
		return all;
	for (int i = 0; i < 4; i++) {
		u32 at, n;
		memcpy(&at, b + 446 + i * 16 + 8, 4), memcpy(&n, b + 446 + i * 16 + 12, 4);
		if (b[446 + i * 16 + 4] == 0xDA && at && at < all && n <= all - at) {
			sd_base = at;
			return n;
		}
	}
	return 0;
}
