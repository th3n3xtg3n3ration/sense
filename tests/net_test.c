// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Runs the kernel's network code on the host. A small server sits at the other
// end of a network that loses, repeats, delays and damages packets.
#include <stdio.h>
#include <stdlib.h>
#undef NULL
#include "../kernel/net.c"

#define CHECK(c) do { if (!(c)) { printf("net_test.c:%d: %s\n", __LINE__, #c); exit(1); } } while (0)

static u64 now = 1000000;
static u32 seed = 1;
static u32 dice(u32 n) { seed = seed * 1103515245 + 12345; return (seed >> 8) % n; }

void *kmalloc(u64 n) { return calloc(1, n ? n : 1); }
void kfree(void *p) { free(p); }
u64 now_us(void) { return now; }
void kprintf(const char *f, ...) { (void)f; }
void wake(void *c) { (void)c; }
int rng(void *b, u32 n) { for (u32 i = 0; i < n; i++) ((u8 *)b)[i] = (u8)dice(256); return 0; }

// The way between the two: packets with the time at which they arrive.
static struct { u8 b[1600]; u32 n; int to_us; u64 at; } way[512];
static int top;  // Places from here on are empty.
static int bad;  // Out of 100 packets, how many are lost, and as many each repeated, delayed, damaged.
static u8 last[1600];
static u32 last_n;
static int frames;

static void put(const u8 *f, u32 n, int to_us)
{
	CHECK(n >= 60 && n <= 1514);
	int copies = (int)dice(100) < bad ? 0 : (int)dice(100) < bad ? 2 : 1;
	for (int i = 0; i < 512 && copies; i++) {
		if (way[i].n)
			continue;
		memcpy(way[i].b, f, n);
		top = MAX(top, i + 1);
		way[i].n = n, way[i].to_us = to_us, way[i].at = now + 5000 + ((int)dice(100) < bad ? dice(60000) : 0);
		if ((int)dice(100) < bad)
			way[i].b[14 + dice(n - 14)] ^= (u8)(1 << dice(8));
		copies--;
	}
}

#define US 0x0A00020Fu
#define GW 0x0A000202u
#define FAR 0x5DB8D822u
static const u8 gw_mac[6] = {2, 0, 0, 0, 0, 9};

static void reply(u32 proto, u32 src, u32 dst, const u8 *body, u32 n)
{
	u8 f[1600] = {0};
	memcpy(f, net.mac, 6), memcpy(f + 6, gw_mac, 6), put16(f + 12, 0x800);
	put16(f + 14, 0x4500), put16(f + 16, 20 + n), f[22] = 64, f[23] = (u8)proto;
	put32(f + 26, src), put32(f + 30, dst), put16(f + 24, ~sum(0, f + 14, 20));
	memcpy(f + 34, body, n);
	put(f, MAX(34 + n, 60), 1);
}

// The server. It takes `want` bytes, and sends `give` bytes.
static struct { int on, fin_in, fin_out, closed; u32 rnxt, una, nxt, wnd, port, got, acked, give, want, slow, hold; u64 timer; } sv;
static u8 letter(u32 i, int side) { return (u8)(i * 7 + i / 251 + (u32)side * 13); }

static void sv_send(u32 seq, u32 n, int flags)
{
	u8 b[1500] = {0};
	u32 h = flags & SYN ? 24 : 20;
	put16(b, 80), put16(b + 2, sv.port), put32(b + 4, seq), put32(b + 8, sv.rnxt);
	b[12] = (u8)(h << 2), b[13] = (u8)flags;
	put16(b + 14, sv.hold ? 0 : 20000);
	if (h == 24)
		put32(b + 20, 0x020405B4);
	for (u32 i = 0; i < n; i++)
		b[h + i] = letter(sv.acked + (seq - sv.una) + i, 1);
	put16(b + 16, ~sum_with(FAR, US, 6, b, h + n));
	reply(6, FAR, US, b, h + n);
}

static void sv_push(int again)
{
	if (again)
		sv.nxt = sv.una, sv.fin_out = 0;
	while (sv.on == 2 && !sv.fin_out && !sv.closed) {
		u32 off = sv.acked + sv.nxt - sv.una, left = sv.give - off, room = sv.wnd - MIN(sv.wnd, sv.nxt - sv.una);
		u32 n = MIN(MIN(left, 1460), room);
		int fin = n == left && sv.got >= sv.want;
		if (!n && !fin)
			break;
		sv_send(sv.nxt, n, ACK | (fin ? FIN : 0));
		sv.nxt += n + (u32)fin, sv.fin_out = fin;
	}
	sv.timer = now + 300000;
}

static void sv_tcp(const u8 *p, u32 n)
{
	u32 h = (p[12] >> 4) * 4u, seq = get32(p + 4), len = n - h;
	int f = p[13];
	if (sum_with(US, FAR, 6, p, n) != 0xFFFF)
		return;
	if (f & RST) {
		sv.closed = 2;
		return;
	}
	if (f & SYN) {
		if (!sv.on)
			sv.on = 1, sv.port = get16(p), sv.una = 0xFFFFF000u, sv.nxt = sv.una + 1;  // The numbers will run over.
		sv.rnxt = seq + 1;
		sv_send(sv.una, 0, SYN | ACK);
		return;
	}
	if (get16(p) != sv.port || !sv.on)
		return;
	u32 a = get32(p + 8) - sv.una;
	if (a && a <= sv.nxt - sv.una) {
		if (sv.on == 1)
			a--, sv.una++, sv.on = 2;
		sv.acked = MIN(sv.acked + a, sv.give), sv.una += a;
		if ((i32)(sv.nxt - sv.una) < 0)
			sv.nxt = sv.una;
		if (sv.fin_out && sv.nxt == sv.una)
			sv.closed = 1;
	}
	sv.wnd = get16(p + 14);
	if (len || f & FIN) {
		if (seq == sv.rnxt && !(sv.hold && len > 1)) {
			for (u32 i = 0; i < len; i++)
				CHECK(p[h + i] == letter(sv.got + i, 0));
			sv.got += len, sv.rnxt += len;
			if (f & FIN)
				sv.rnxt++, sv.fin_in = 1;
		}
		sv_send(sv.nxt, 0, ACK);
	}
	sv_push(0);
}

void nic_send(const void *f, u32 n)
{
	frames++;
	memcpy(last, f, n), last_n = n;
	put(f, n, 0);
}

static void gateway(const u8 *f, u32 n)
{
	u8 b[1600] = {0};
	if (get16(f + 12) == 0x806 && get16(f + 20) == 1) {
		memcpy(b, f + 6, 6), memcpy(b + 6, gw_mac, 6), put16(b + 12, 0x806);
		memcpy(b + 14, f + 14, 8), b[21] = 2;
		memcpy(b + 22, gw_mac, 6), put32(b + 28, get32(f + 38));
		memcpy(b + 32, f + 22, 10);
		put(b, 60, 1);
		return;
	}
	if (get16(f + 12) != 0x800 || sum(0, f + 14, 20) != 0xFFFF)
		return;
	const u8 *p = f + 34;
	u32 len = get16(f + 16) - 20;
	CHECK(len + 34 <= n);
	if (f[23] == 6 && get32(f + 30) == FAR)
		sv_tcp(p, len);
	if (f[23] == 6 && get32(f + 30) == US)  // To itself, as if from another machine at home.
		reply(6, US, US, p, len);
	if (f[23] == 17 && get16(p + 2) == 67) {
		u8 *o = b + 8;
		memcpy(o, p + 8, 240), o[0] = 2, put32(o + 16, US);
		u8 *t = o + 240;
		*t++ = 53, *t++ = 1, *t++ = p[8 + 242] == 1 ? 2 : 5;
		put16(t, 0x0104), put32(t + 2, 0xFFFFFF00), t += 6;
		put16(t, 0x0304), put32(t + 2, GW), t += 6;
		put16(t, 0x3304), put32(t + 2, 3600), t += 6;
		put16(t, 0x3604), put32(t + 2, GW), t += 6;
		put16(t, 0x0604), put32(t + 2, 0x0A000203), t += 6, *t++ = 255;
		put16(b, 67), put16(b + 2, 68), put16(b + 4, (u32)(t - b));
		reply(17, GW, ~0u, b, (u32)(t - b));
	}
}

static void step(void)
{
	now += 5000;
	while (top && !way[top - 1].n)
		top--;
	for (int i = 0; i < top; i++)
		if (way[i].n && way[i].at <= now) {
			u8 b[1600];
			u32 n = way[i].n;
			memcpy(b, way[i].b, n);
			way[i].n = 0;
			// The exact size on the heap, so that reading beyond it is found.
			u8 *x = malloc(n);
			memcpy(x, b, n);
			way[i].to_us ? net_input(x, n) : gateway(x, n);
			free(x);
		}
	if (sv.on && now >= sv.timer) {
		if (sv.on == 1)
			sv_send(sv.una, 0, SYN | ACK), sv.timer = now + 300000;
		else if (sv.nxt != sv.una || sv.acked < sv.give || sv.fin_in)
			sv_push(1);
	}
	net_tick();
}

static int hold;

static int in_use(void)
{
	int n = 0;
	for (int i = 0; i < NSOCK; i++)
		n += !!socks[i].state;
	return n;
}

static void transfer(int badness, u32 up, u32 down)
{
	int e;
	bad = badness;
	memset(&sv, 0, sizeof sv);
	sv.want = up, sv.give = down, sv.slow = (u32)hold;
	struct sock *s = sock_open(0, FAR, 80, &e);
	CHECK(s && !e);
	u64 end = now + 3000 * SEC, begin = now;
	u32 sent = 0, got = 0;
	while (now < end) {
		step();
		if (sock_ready(s) != 1) {
			CHECK(!sock_ready(s));
			continue;
		}
		sv.hold = sv.slow && sv.got > up / 2 && now - begin < 40 * SEC;
		u8 b[5000];
		u32 n = 1 + dice(5000);
		n = MIN(n, up - sent);
		for (u32 i = 0; i < n; i++)
			b[i] = letter(sent + i, 0);
		i64 k = n ? sock_give(s, b, n) : 0;
		CHECK(k >= 0);
		sent += (u32)k;
		k = sock_poll(s);
		if (k == E_PIPE)
			break;
		CHECK(k >= 0);
		if (dice(3)) {  // Sometimes the reader is slow.
			u32 m = sock_take(s, b, 1 + dice(5000));
			for (u32 i = 0; i < m; i++)
				CHECK(b[i] == letter(got + i, 1));
			got += m;
		}
	}
	CHECK(sent == up && got == down && sv.got == up);
	sock_close(s);
	for (int i = 0; i < 40000 && in_use(); i++)
		step();
	CHECK(!in_use());
	CHECK(badness || sv.fin_in);
}

// One end waits and the other calls it. Both are this code, and both send at the same time.
static void at_home(int badness, u32 up, u32 down)
{
	int e;
	bad = badness;
	struct sock *w = sock_wait(7474, &e), *c;
	CHECK(w && !e && !sock_wait(7474, &e) && e == E_EXIST);
	CHECK((c = sock_open(0, US, 7474, &e)) && !e);
	struct sock *s[2] = {c, w};
	u32 all[2] = {up, down}, sent[2] = {0, 0}, got[2] = {0, 0};
	for (u64 end = now + 600 * SEC; now < end && (got[0] < down || got[1] < up);) {
		step();
		CHECK(sock_ready(c) >= 0 && sock_ready(w) >= 0);
		for (int i = 0; i < 2; i++) {
			u8 b[5000];
			if (sock_ready(s[i]) != 1)
				continue;
			u32 n = 1 + dice(5000);
			n = MIN(n, all[i] - sent[i]);
			for (u32 k = 0; k < n; k++)
				b[k] = letter(sent[i] + k, i);
			i64 k = n ? sock_give(s[i], b, n) : 0;
			CHECK(k >= 0);
			sent[i] += (u32)k;
			CHECK(sock_poll(s[i]) >= 0);
			u32 m = dice(3) ? sock_take(s[i], b, 1 + dice(5000)) : 0;
			for (u32 j = 0; j < m; j++)
				CHECK(b[j] == letter(got[i] + j, !i));
			got[i] += m;
		}
	}
	CHECK(got[0] == down && got[1] == up);
	sock_close(c), sock_close(w);
	for (int i = 0; i < 60000 && in_use(); i++)
		step();
	CHECK(!in_use());
}

// A packet that begins a connection to the waiting port, from anywhere.
static int answers(u32 from, u32 port)
{
	u8 b[24] = {0};
	put16(b, 999), put16(b + 2, port), put32(b + 4, 5), b[12] = 6 << 4, b[13] = SYN, put16(b + 14, 9000), put32(b + 20, 0x020405B4);
	put16(b + 16, ~sum_with(from, US, 6, b, 24));
	reply(6, from, US, b, 24);
	last_n = 0;
	for (int i = 0; i < 4; i++)
		step();
	return last_n && last[23] == 6 && last[47] == (SYN | ACK);
}

int main(void)
{
	memcpy(net.mac, (u8[]){2, 0, 0, 0, 0, 1}, 6);
	net.up = 1;
	int e;
	CHECK(!sock_open(0, FAR, 80, &e) && e == E_NONET);
	bad = 20;
	for (int i = 0; i < 40000 && !net.ip; i++)
		step();
	CHECK(net.ip == US && net.gateway == GW && net.dns == 0x0A000203 && net.mask == 0xFFFFFF00);
	transfer(0, 3, 0);
	transfer(0, 100000, 3000000);
	hold = 1;  // The server says for 40 seconds that it is busy.
	transfer(0, 100000, 10);
	hold = 0;
	for (int i = 0; i < 25; i++)
		transfer(2 + i % 3 * 4, dice(120000), dice(120000));

	for (int i = 0; i < 12; i++)
		at_home(i % 3 * 4, dice(150000), dice(150000));
	bad = 0;
	struct sock *h = sock_wait(7474, &e);
	CHECK(h && !sock_wait(80, &e) && !answers(FAR, 7474) && !answers(0x0A000302, 7474) && !answers(0x0A000207, 7475) && h->state == S_LISTEN);
	CHECK(answers(0x0A000207, 7474) && h->state == S_CALLED);
	for (int i = 0; i < 20000 && h->state != S_LISTEN; i++)
		step();
	CHECK(h->state == S_LISTEN && answers(0x0A000208, 7474));  // The first one went away, so the next has its turn.
	sock_close(h);
	CHECK(!in_use() && !answers(0x0A000207, 7474));

	// Nobody answers, or somebody says no.
	struct sock *s = sock_open(0, 0x01020304, 9, &e);
	for (int i = 0; i < 40000 && !sock_ready(s); i++)
		step();
	CHECK(sock_ready(s) == E_TIMEOUT);
	sock_close(s);
	s = sock_open(0, 0x01020304, 9, &e);
	step(), step(), step(), step();
	u8 b[1500] = {0};
	put16(b, 9), put16(b + 2, s->mine), put32(b + 8, s->una + 2), b[12] = 80, b[13] = RST | ACK;
	put16(b + 16, ~sum_with(0x01020304, US, 6, b, 20));
	reply(6, 0x01020304, US, b, 20);
	step(), step(), step();
	CHECK(!sock_ready(s));  // The number is wrong, so it does not count.
	put32(b + 8, s->una + 1), put16(b + 16, 0), put16(b + 16, ~sum_with(0x01020304, US, 6, b, 20));
	reply(6, 0x01020304, US, b, 20);
	step(), step(), step();
	CHECK(sock_ready(s) == E_REFUSED);
	sock_close(s);
	CHECK(!in_use());

	// Damaged and invented packets, with sums that are right again.
	memset(&sv, 0, sizeof sv);
	sv.give = 1u << 30, sv.want = 1;
	s = sock_open(0, FAR, 80, &e);
	struct sock *u = sock_open(1, 0x0A000203, 53, &e);
	CHECK(u && s);
	for (int i = 0; i < 300000; i++) {
		static u8 seen[1600] = {0};
		static u32 seen_n = 60;
		if (i % 8 == 0)
			step();
		for (int k = 0; k < top; k++)
			if (way[k].n && way[k].to_us && dice(4) == 0)
				memcpy(seen, way[k].b, seen_n = way[k].n);
		u32 n = dice(4) ? seen_n : 1 + dice(1514);
		u8 *x = malloc(n);
		memcpy(x, seen, n);
		if (n > 60 && dice(5) == 0) {  // An answer to the open UDP socket, or to DHCP.
			x[23] = 17, put32(x + 26, 0x0A000203), put16(x + 34, dice(2) ? 53 : 67), put16(x + 36, dice(2) ? u->mine : 68);
			put16(x + 38, n - 34);
		}
		for (u32 k = dice(6); k--;)
			x[dice(dice(4) && n > 100 ? 100 : n)] = (u8)dice(256);
		if (n >= 34) {
			u32 h = MIN((x[14] & 15) * 4u, n - 14), len = get16(x + 16);
			put16(x + 24, 0), put16(x + 24, ~sum(0, x + 14, h));
			if (len > h && len <= n - 14 && x[23] == 6 && len - h >= 20) {
				u8 *t = x + 14 + h;
				put16(t + 16, 0), put16(t + 16, ~sum_with(get32(x + 26), net.ip, 6, t, len - h));
			}
		}
		net_input(x, n);
		free(x);
		u8 t[3000];
		if (sock_poll(u) > 0)
			sock_take(u, t, sizeof t);
		if (sock_poll(s) > 0)
			sock_take(s, t, sizeof t);
		if (sock_ready(s) < 0) {
			sock_close(s);
			memset(&sv, 0, sizeof sv);
			sv.give = 1u << 30, sv.want = 1;
			while (!(s = sock_open(0, FAR, 80, &e)))
				step();
		}
	}
	printf("net: ok, %d packets sent\n", frames);
	return 0;
}
