// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The network: ARP, IPv4, ICMP echo, UDP, DHCP, and TCP for connections that
// start here. A program with the right to the home may wait for one connection on a port,
// and only a machine of the same network can make it. Every length in a packet is checked
// against what has really arrived. tests/net_test.c runs this file against a bad network.
#include "kernel.h"

#define NSOCK 32
#define NARP 8
#define RX 65536u
#define TX 32768u
#define MSS 1460u
#define SEC 1000000ull

enum { FIN = 1, SYN = 2, RST = 4, PSH = 8, ACK = 16 };
enum { S_FREE, S_SYN, S_OPEN, S_WAIT, S_DEAD, S_UDP, S_LISTEN, S_CALLED };

struct sock {
	int state, err, orphan;
	u32 ip;
	u16 port, mine;
	u8 *tx, *rx;                       // Rings. A UDP socket keeps lengths in between.
	u32 tx_head, tx_tail, rx_head, rx_tail;
	u32 una, nxt, max;                 // Sent and not confirmed, next, and highest so far.
	u32 rnxt, edge;                    // Next to come, and the end of the window that was told.
	u32 wnd, cwnd, ssthresh, mss;
	int closing, fin_sent, fin_acked, fin_seen, dups, tries;
	u64 timer, rtt_at;
	u32 rtt_seq;
	u64 srtt, var, rto;
};

struct arp { u32 ip; u8 mac[6]; int known; u64 asked, seen; u8 *wait; u32 wait_len; };

static struct sock socks[NSOCK];
static struct arp arps[NARP];
struct sz_net net;
static u8 out[1600];
#define IP (out + 14)
#define BODY (out + 34)

static u32 get16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static u32 get32(const u8 *p) { return get16(p) << 16 | get16(p + 2); }
static void put16(u8 *p, u32 v) { p[0] = (u8)(v >> 8), p[1] = (u8)v; }
static void put32(u8 *p, u32 v) { put16(p, v >> 16), put16(p + 2, v); }

static u32 sum(u32 s, const u8 *p, u32 n)
{
	for (; n > 1; p += 2, n -= 2)
		s += get16(p);
	if (n)
		s += (u32)*p << 8;
	while (s >> 16)
		s = (s & 0xFFFF) + (s >> 16);
	return s;
}

// UDP and TCP also cover the two addresses with their sum.
static u32 sum_with(u32 a, u32 b, u32 proto, const u8 *p, u32 n)
{
	return sum((a >> 16) + (a & 0xFFFF) + (b >> 16) + (b & 0xFFFF) + proto + n, p, n);
}

static void frame(const u8 *to, u32 type, u8 *f, u32 len)
{
	memcpy(f, to, 6);
	memcpy(f + 6, net.mac, 6);
	put16(f + 12, type);
	if (len < 60)
		memset(f + len, 0, 60 - len), len = 60;
	net.sent += len;
	nic_send(f, len);
}

static void arp_send(int op, const u8 *to, u32 ip)
{
	static const u8 all[6] = {255, 255, 255, 255, 255, 255}, none[6];
	u8 f[60];
	put32(f + 14, 0x00010800), put32(f + 18, 0x06040000 | (u32)op);
	memcpy(f + 22, net.mac, 6), put32(f + 28, net.ip);
	memcpy(f + 32, op == 1 ? none : to, 6), put32(f + 38, ip);
	frame(op == 1 ? all : to, 0x0806, f, 42);
}

static void arp_drop(struct arp *a)
{
	kfree(a->wait);
	memset(a, 0, sizeof *a);
}

// Sends the packet in `out`. When nobody has yet said which card has the next
// address, the packet waits for the answer.
static void ip_send(u32 proto, u32 src, u32 dst, u32 n)
{
	static const u8 all[6] = {255, 255, 255, 255, 255, 255};
	static u16 id;
	u32 len = 34 + n;
	put16(IP, 0x4500), put16(IP + 2, 20 + n), put16(IP + 4, ++id), put16(IP + 6, 0x4000);
	IP[8] = 64, IP[9] = (u8)proto;
	put16(IP + 10, 0), put32(IP + 12, src), put32(IP + 16, dst);
	put16(IP + 10, ~sum(0, IP, 20));
	if (dst == ~0u) {
		frame(all, 0x0800, out, len);
		return;
	}
	u32 hop = (dst ^ net.ip) & net.mask ? net.gateway : dst;
	struct arp *a = NULL, *old = &arps[0];
	for (int i = 0; i < NARP; i++) {
		if (arps[i].ip == hop)
			a = &arps[i];
		if (!arps[i].ip || (old->ip && arps[i].seen < old->seen))
			old = &arps[i];
	}
	u64 t = now_us();
	if (!a) {
		arp_drop(old);
		a = old, a->ip = hop, a->seen = t;
	}
	if ((!a->known || t - a->seen > 60 * SEC) && (!a->asked || t - a->asked > SEC)) {
		a->asked = t;
		arp_send(1, NULL, hop);
	}
	if (a->known) {
		frame(a->mac, 0x0800, out, len);
	} else if (!a->wait && (a->wait = kmalloc(1600))) {
		memcpy(a->wait, out, len);
		a->wait_len = len;
	}
}

static void arp_in(const u8 *p, u32 n)
{
	if (n < 28 || get32(p) != 0x00010800 || get16(p + 4) != 0x0604 || !net.ip)
		return;
	u32 op = get16(p + 6), from = get32(p + 14);
	// Only an address that was asked for is learnt.
	for (int i = 0; i < NARP; i++) {
		struct arp *a = &arps[i];
		if (!a->ip || a->ip != from || op != 2)
			continue;
		memcpy(a->mac, p + 8, 6);
		a->known = 1, a->seen = now_us(), a->asked = 0;
		if (a->wait) {
			frame(a->mac, 0x0800, a->wait, a->wait_len);
			kfree(a->wait);
			a->wait = NULL;
		}
	}
	if (op == 1 && get32(p + 24) == net.ip)
		arp_send(2, p + 8, from);
}

static void udp_send(u32 src, u32 sport, u32 dst, u32 dport, u32 n)
{
	put16(BODY, sport), put16(BODY + 2, dport), put16(BODY + 4, n + 8), put16(BODY + 6, 0);
	u32 s = ~sum_with(src, dst, 17, BODY, n + 8) & 0xFFFF;
	put16(BODY + 6, s ? s : 0xFFFF);
	ip_send(17, src, dst, n + 8);
}

// DHCP: asks the network for an address, and again when half of its time is over.
static struct { int state; u32 xid, offer, server; u64 next, ends, wait; } dhcp;

static void dhcp_send(int type)
{
	u8 *p = BODY + 8, *o = p + 240;
	memset(p, 0, 300);
	put32(p, 0x01010600), put32(p + 4, dhcp.xid), put16(p + 10, 0x8000);
	memcpy(p + 28, net.mac, 6);
	put32(p + 236, 0x63825363);
	*o++ = 53, *o++ = 1, *o++ = (u8)type;
	if (type == 3) {
		*o++ = 50, *o++ = 4, put32(o, dhcp.offer), o += 4;
		*o++ = 54, *o++ = 4, put32(o, dhcp.server), o += 4;
	}
	*o++ = 55, *o++ = 3, *o++ = 1, *o++ = 3, *o++ = 6, *o = 255;
	udp_send(0, 68, ~0u, 67, 300);
}

static void dhcp_tick(u64 t)
{
	if (net.ip && t >= dhcp.ends) {
		net.ip = net.mask = net.gateway = net.dns = 0;
		dhcp.state = 0, dhcp.next = t;
	}
	if (t < dhcp.next)
		return;
	if (!dhcp.xid)
		rng(&dhcp.xid, 4);
	dhcp.wait = MIN(MAX(dhcp.wait * 2, SEC), 32 * SEC);
	dhcp.next = t + dhcp.wait;
	if (dhcp.state == 1 && dhcp.wait >= 8 * SEC && !net.ip)
		dhcp.state = 0;  // The one who made the offer has gone.
	dhcp_send(dhcp.state ? 3 : 1);
}

static void dhcp_in(const u8 *p, u32 n)
{
	if (n < 241 || p[0] != 2 || get32(p + 4) != dhcp.xid || memcmp(p + 28, net.mac, 6) || get32(p + 236) != 0x63825363)
		return;
	u32 type = 0, mask = 0, gw = 0, dns = 0, lease = 3600, server = 0, ip = get32(p + 16);
	for (u32 i = 240; i + 1 < n && p[i] != 255;) {
		if (!p[i]) {
			i++;
			continue;
		}
		u32 l = p[i + 1];
		const u8 *v = p + i + 2;
		if (i + 2 + l > n)
			return;
		if (p[i] == 53 && l)
			type = *v;
		if (l >= 4) {
			u32 x = get32(v);
			switch (p[i]) {
			case 1: mask = x; break;
			case 3: gw = x; break;
			case 6: dns = x; break;
			case 51: lease = x; break;
			case 54: server = x; break;
			}
		}
		i += 2 + l;
	}
	u64 t = now_us();
	if (type == 2 && !dhcp.state && ip) {
		dhcp.offer = ip, dhcp.server = server, dhcp.state = 1, dhcp.wait = 0, dhcp.next = t;
		dhcp_tick(t);
	} else if (type == 5 && dhcp.state && ip) {
		lease = MAX(lease, 60);
		net.ip = ip, net.mask = mask ? mask : 0xFFFFFF00, net.gateway = gw, net.dns = dns;
		dhcp.offer = ip, dhcp.wait = 0;
		dhcp.next = t + lease * SEC / 2, dhcp.ends = t + lease * SEC;
		wake(&net);
	} else if (type == 6 && dhcp.state) {
		dhcp.state = 0, dhcp.wait = 0, dhcp.next = t + SEC;
		dhcp.ends = 0;
	}
}

// TCP.

static u32 room(struct sock *s) { return MIN(RX - (s->rx_head - s->rx_tail), 65535); }

static void segment(struct sock *s, u32 seq, u32 n, int flags)
{
	u8 *p = BODY;
	u32 h = flags & SYN ? 24 : 20, w = room(s);
	put16(p, s->mine), put16(p + 2, s->port), put32(p + 4, seq), put32(p + 8, flags & ACK ? s->rnxt : 0);
	p[12] = (u8)(h << 2), p[13] = (u8)flags;
	put16(p + 14, w), put32(p + 16, 0);
	if (flags & SYN)
		put32(p + 20, 0x02040000 | MSS);
	for (u32 i = 0, at = s->tx_tail + (seq - s->una); i < n; i++)
		p[h + i] = s->tx[(at + i) % TX];
	put16(p + 16, ~sum_with(net.ip, s->ip, 6, p, h + n));
	s->edge = s->rnxt + w;
	ip_send(6, net.ip, s->ip, h + n);
}

static void ack(struct sock *s) { segment(s, s->nxt, 0, ACK); }

static void sock_free(struct sock *s)
{
	kfree(s->rx), kfree(s->tx);
	memset(s, 0, sizeof *s);
}

static void die(struct sock *s, int err)
{
	s->state = S_DEAD, s->err = err, s->timer = 0;
	wake(s);
	if (s->orphan)
		sock_free(s);
}

// Sends what the window of the other side and the state of the way allow.
static void push(struct sock *s)
{
	u64 t = now_us();
	while (s->state == S_OPEN && !s->fin_sent) {
		u32 flying = s->nxt - s->una, left = s->tx_head - s->tx_tail - flying;
		u32 win = MIN(s->wnd, s->cwnd), n = MIN(MIN(left, s->mss), win > flying ? win - flying : 0);
		int fin = s->closing && n == left;
		if ((!n && !fin) || (n < s->mss && n < left && flying))
			break;
		segment(s, s->nxt, n, ACK | (n ? PSH : 0) | (fin ? FIN : 0));
		s->nxt += n + (u32)fin, s->fin_sent = fin;
		if ((i32)(s->nxt - s->max) > 0) {
			s->max = s->nxt;
			if (!s->rtt_at)
				s->rtt_at = t, s->rtt_seq = s->nxt;
		}
		if (!s->timer)
			s->timer = t + s->rto;
	}
	if (!s->timer && s->state == S_OPEN && s->tx_head != s->tx_tail)
		s->timer = t + s->rto;  // The window is closed. Ask again later.
}

static void measured(struct sock *s, u64 r)
{
	if (!s->srtt) {
		s->srtt = r, s->var = r / 2;
	} else {
		u64 d = r > s->srtt ? r - s->srtt : s->srtt - r;
		s->var = (3 * s->var + d) / 4;
		s->srtt = (7 * s->srtt + r) / 8;
	}
	s->rto = MIN(MAX(s->srtt + 4 * s->var, SEC / 5), 60 * SEC);
}

// Waits for somebody. The socket becomes the connection, so there is one for each wait.
static void listen(struct sock *s)
{
	s->state = S_LISTEN, s->ip = 0, s->port = 0, s->timer = 0, s->tries = 0;
}

static void tcp_timer(struct sock *s, u64 t)
{
	s->timer = 0;
	if (s->state == S_CALLED && ++s->tries > 4) {  // It called and went away.
		listen(s);
		return;
	}
	if (s->state == S_CALLED) {
		s->rto = MIN(s->rto * 2, 60 * SEC), s->rtt_at = 0, s->timer = t + s->rto;
		segment(s, s->una, 0, SYN | ACK);
		return;
	}
	if (s->state == S_WAIT) {
		sock_free(s);
		return;
	}
	if (s->state == S_OPEN && s->fin_acked) {  // The other side never said goodbye.
		die(s, E_TIMEOUT);
		return;
	}
	if (++s->tries > (s->state == S_SYN || s->orphan ? 5 : 9)) {
		die(s, E_TIMEOUT);
		return;
	}
	s->rto = MIN(s->rto * 2, 60 * SEC), s->rtt_at = 0;
	if (s->state == S_SYN) {
		segment(s, s->una, 0, SYN);
	} else if (!s->wnd && s->tx_head != s->tx_tail) {
		segment(s, s->una, 1, ACK | PSH);  // One byte, to hear how wide the window is.
		if (s->max == s->una)
			s->max++;
	} else {
		s->ssthresh = MAX((s->nxt - s->una) / 2, 2 * s->mss), s->cwnd = s->mss;
		s->nxt = s->una, s->fin_sent = 0;
		push(s);
	}
	s->timer = t + s->rto;
}

static void tcp_reset(u32 ip, const u8 *p, u32 n, int flags)
{
	u32 port = get16(p), mine = get16(p + 2), seq = get32(p + 4), ackn = get32(p + 8);
	u32 len = n - (p[12] >> 4) * 4u + !!(flags & SYN) + !!(flags & FIN);
	u8 *o = BODY;
	put16(o, mine), put16(o + 2, port), put32(o + 4, flags & ACK ? ackn : 0), put32(o + 8, seq + len);
	o[12] = 80, o[13] = flags & ACK ? RST : RST | ACK;
	put32(o + 14, 0), put16(o + 18, 0);
	put16(o + 16, ~sum_with(net.ip, ip, 6, o, 20));
	ip_send(6, net.ip, ip, 20);
}

static void tcp_ack(struct sock *s, u32 ackn, u32 wnd, int empty)
{
	u32 d = ackn - s->una, data = s->tx_head - s->tx_tail;
	if ((i32)d < 0 || (i32)(ackn - s->max) > 0)
		return;
	if (d) {
		u64 t = now_us();
		s->tx_tail += MIN(d, data);
		if (d > data)
			s->fin_acked = s->fin_sent = 1;
		s->una = ackn;
		if ((i32)(s->nxt - ackn) < 0)
			s->nxt = ackn;
		if (s->rtt_at && (i32)(ackn - s->rtt_seq) >= 0)
			measured(s, t - s->rtt_at), s->rtt_at = 0;
		else if (s->tries)  // It gets through again, so the long wait is over.
			s->rto = s->srtt ? MIN(MAX(s->srtt + 4 * s->var, SEC / 5), 60 * SEC) : SEC;
		s->cwnd = MIN(s->cwnd + (s->cwnd < s->ssthresh ? MIN(d, s->mss) : s->mss * s->mss / s->cwnd + 1), 1u << 20);
		s->tries = s->dups = 0;
		s->timer = s->nxt != s->una ? t + s->rto : 0;
		if (s->fin_acked && s->orphan)
			s->timer = t + 30 * SEC;
		wake(s);
	} else if (empty && wnd == s->wnd && s->nxt != s->una && ++s->dups == 3 && data) {
		s->ssthresh = s->cwnd = MAX((s->nxt - s->una) / 2, 2 * s->mss);
		s->rtt_at = 0;
		segment(s, s->una, MIN(data, s->mss), ACK | PSH);
	}
	s->wnd = wnd;
	if (!wnd && !s->orphan)
		s->tries = 0;  // It is busy, not gone.
	if (!d && s->nxt == s->una && !s->fin_acked)
		s->timer = 0;
}

static u32 mss_of(const u8 *p, u32 h)
{
	u32 mss = 536;
	for (u32 i = 20; i < h && p[i];) {
		u32 l = p[i] == 1 ? 1 : i + 1 < h ? p[i + 1] : 0;
		if (!l || (p[i] != 1 && l < 2) || i + l > h)
			break;
		if (p[i] == 2 && l == 4)
			mss = MIN(MAX(get16(p + i + 2), 64), MSS);
		i += l;
	}
	return mss;
}

// Both sides know the numbers of each other.
static void opened(struct sock *s, u32 ackn, u32 wnd)
{
	s->una = s->nxt = s->max = ackn;
	s->wnd = wnd, s->cwnd = 10 * s->mss, s->ssthresh = 1 << 20;
	s->timer = 0, s->state = S_OPEN;
	if (!s->tries)
		measured(s, now_us() - s->rtt_at);
	s->tries = 0, s->rtt_at = 0;
	wake(s);
}

int net_home(u32 ip) { return ip && net.ip && net.mask && !((ip ^ net.ip) & net.mask); }

// Somebody at home calls a port. Whoever comes through the router from outside has another address.
static int called(u32 from, const u8 *p, u32 h, int f)
{
	if ((f & (SYN | ACK | RST | FIN)) != SYN || !net_home(from))
		return 0;
	for (int i = 0; i < NSOCK; i++) {
		struct sock *s = &socks[i];
		if (s->state != S_LISTEN || s->mine != get16(p + 2) || !get16(p))
			continue;
		s->ip = from, s->port = (u16)get16(p), s->mss = mss_of(p, h), s->rnxt = get32(p + 4) + 1;
		rng(&s->una, 4);
		s->nxt = s->max = s->una + 1;
		s->state = S_CALLED, s->rto = SEC, s->rtt_at = now_us(), s->timer = s->rtt_at + s->rto;
		segment(s, s->una, 0, SYN | ACK);
		return 1;
	}
	return 0;
}

static void tcp_in(u32 from, const u8 *p, u32 n)
{
	if (n < 20 || sum_with(from, net.ip, 6, p, n) != 0xFFFF)
		return;
	u32 h = (p[12] >> 4) * 4u, seq = get32(p + 4), ackn = get32(p + 8), wnd = get16(p + 14);
	int f = p[13];
	if (h < 20 || h > n)
		return;
	struct sock *s = NULL;
	for (int i = 0; i < NSOCK; i++)
		if (socks[i].state && socks[i].state != S_UDP && socks[i].state != S_DEAD && socks[i].state != S_LISTEN && socks[i].ip == from &&
		    socks[i].port == get16(p) && socks[i].mine == get16(p + 2))
			s = &socks[i];
	if (!s) {
		if (!called(from, p, h, f) && !(f & RST))
			tcp_reset(from, p, n, f);
		return;
	}
	if (s->state == S_SYN) {
		if (f & ACK && ackn != s->una + 1) {
			if (!(f & RST))
				tcp_reset(from, p, n, f);
			return;
		}
		if (f & RST) {
			if (f & ACK)
				die(s, E_REFUSED);
			return;
		}
		if ((f & (SYN | ACK)) != (SYN | ACK))
			return;
		s->mss = mss_of(p, h), s->rnxt = seq + 1;
		opened(s, ackn, wnd);
		ack(s);
		return;
	}
	if (s->state == S_CALLED) {
		if (f & RST) {
			if (seq == s->rnxt)
				listen(s);
			return;
		}
		if (f & SYN) {
			if (seq + 1 == s->rnxt)
				segment(s, s->una, 0, SYN | ACK);
			return;
		}
		if (!(f & ACK))
			return;
		if (ackn != s->una + 1) {
			tcp_reset(from, p, n, f);
			return;
		}
		opened(s, ackn, wnd);  // This packet may have brought something already.
	}
	i32 old = (i32)(s->rnxt - seq);
	if (f & RST) {
		// Only the exact number counts, so that a stranger cannot guess it.
		if (!old)
			die(s, E_RESET);
		else if (old < 0 && (u32)-old < RX)
			ack(s);
		return;
	}
	if (f & SYN || !(f & ACK)) {
		ack(s);
		return;
	}
	const u8 *d = p + h;
	u32 len = n - h;
	tcp_ack(s, ackn, wnd, !len && !(f & FIN));
	if (len || f & FIN || old > 0) {
		if (old >= 0 && (u32)old <= len && !s->fin_seen) {
			u32 fresh = len - (u32)old, take = MIN(fresh, RX - (s->rx_head - s->rx_tail));
			if (fresh && s->orphan) {  // Nobody is left to read it.
				tcp_reset(from, p, n, f);
				die(s, E_RESET);
				return;
			}
			for (u32 i = 0; i < take; i++)
				s->rx[(s->rx_head + i) % RX] = d[(u32)old + i];
			s->rx_head += take, s->rnxt += take;
			if (f & FIN && take == fresh)
				s->rnxt++, s->fin_seen = 1;
			wake(s);
		}
		ack(s);
	}
	push(s);
	if (s->fin_acked && s->fin_seen) {
		if (!s->orphan || s->state == S_WAIT)
			return;
		s->state = S_WAIT, s->timer = now_us() + 2 * SEC;
	}
}

static void udp_in(u32 from, const u8 *p, u32 n)
{
	if (n < 8)
		return;
	u32 len = get16(p + 4), sport = get16(p), dport = get16(p + 2);
	if (len <= 8 || len > n)
		return;
	if (get16(p + 6) && net.ip && dport != 68 && sum_with(from, net.ip, 17, p, len) != 0xFFFF)
		return;
	if (dport == 68 && sport == 67) {
		dhcp_in(p + 8, len - 8);
		return;
	}
	len -= 8;
	for (int i = 0; i < NSOCK; i++) {
		struct sock *s = &socks[i];
		if (s->state != S_UDP || s->ip != from || s->port != sport || s->mine != dport)
			continue;
		if (RX - (s->rx_head - s->rx_tail) < len + 2)
			return;
		s->rx[s->rx_head++ % RX] = (u8)(len >> 8), s->rx[s->rx_head++ % RX] = (u8)len;
		for (u32 k = 0; k < len; k++)
			s->rx[s->rx_head++ % RX] = p[8 + k];
		wake(s);
	}
}

void net_input(const u8 *f, u32 n)
{
	net.received += n;
	if (n < 14 || (memcmp(f, net.mac, 6) && !(f[0] & 1)))
		return;
	u32 type = get16(f + 12);
	f += 14, n -= 14;
	if (type == 0x0806)
		arp_in(f, n);
	if (type != 0x0800 || n < 20 || f[0] >> 4 != 4)
		return;
	u32 h = (f[0] & 15) * 4u, len = get16(f + 2), from = get32(f + 12), to = get32(f + 16);
	// Pieces of a packet are not put together. Nothing here asks for such large ones.
	if (h < 20 || len < h || len > n || sum(0, f, h) != 0xFFFF || get16(f + 6) & 0x3FFF)
		return;
	const u8 *p = f + h;
	n = len - h;
	if (f[9] == 17 && (to == net.ip || to == ~0u || !net.ip))
		udp_in(from, p, n);
	if (!net.ip || to != net.ip)
		return;
	if (f[9] == 6)
		tcp_in(from, p, n);
	if (f[9] == 1 && n >= 8 && n <= 1480 && p[0] == 8 && sum(0, p, n) == 0xFFFF) {
		memcpy(BODY, p, n);
		BODY[0] = 0, put16(BODY + 2, 0);
		put16(BODY + 2, ~sum(0, BODY, n));
		ip_send(1, net.ip, from, n);
	}
}

void net_tick(void)
{
	if (!net.up)
		return;
	u64 t = now_us();
	dhcp_tick(t);
	for (int i = 0; i < NSOCK; i++)
		if (socks[i].timer && socks[i].timer <= t)
			tcp_timer(&socks[i], t);
	for (int i = 0; i < NARP; i++)
		if (arps[i].ip && t - arps[i].seen > (arps[i].known ? 120 : 5) * SEC)
			arp_drop(&arps[i]);
}

// What the calls of programs need.

struct sock *sock_open(int udp, u32 ip, u32 port, int *err)
{
	struct sock *s = NULL;
	*err = !net.ip ? E_NONET : !port || port > 65535 || !ip || ip >> 28 >= 14 || ip >> 24 == 127 ? E_INVAL : 0;
	for (int i = 0; i < NSOCK && !s; i++)
		if (!socks[i].state)
			s = &socks[i];
	if (!*err && !s)
		*err = E_AGAIN;
	if (*err)
		return NULL;
	u16 r;
	for (int again = 1; again;) {  // A number that nobody can guess, and that is free.
		again = 0;
		rng(&r, 2);
		r = (u16)(r | 0xC000);
		for (int i = 0; i < NSOCK; i++)
			again |= socks[i].state && socks[i].mine == r;
	}
	s->rx = kmalloc(RX), s->tx = udp ? NULL : kmalloc(TX);
	if (!s->rx || (!udp && !s->tx)) {
		sock_free(s);
		*err = E_NOMEM;
		return NULL;
	}
	s->ip = ip, s->port = (u16)port, s->mine = r;
	s->state = udp ? S_UDP : S_SYN;
	if (!udp) {
		rng(&s->una, 4);
		s->nxt = s->max = s->una + 1;
		s->rto = SEC, s->rtt_at = now_us(), s->timer = s->rtt_at + s->rto;
		segment(s, s->una, 0, SYN);
	}
	return s;
}

// A socket for the next machine at home that calls the port.
struct sock *sock_wait(u32 port, int *err)
{
	struct sock *s = NULL;
	*err = !net.ip ? E_NONET : port < 1024 || port >= 0xC000 ? E_INVAL : 0;
	for (int i = 0; i < NSOCK; i++) {
		if (!socks[i].state && !s)
			s = &socks[i];
		if ((socks[i].state == S_LISTEN || socks[i].state == S_CALLED) && socks[i].mine == port)
			*err = E_EXIST;
	}
	if (!*err && !s)
		*err = E_AGAIN;
	if (*err)
		return NULL;
	s->rx = kmalloc(RX), s->tx = kmalloc(TX);
	if (!s->rx || !s->tx) {
		sock_free(s);
		*err = E_NOMEM;
		return NULL;
	}
	s->mine = (u16)port;
	listen(s);
	return s;
}

// Zero while it is not known yet, 1 when open, or an error.
void sock_peer(struct sock *s, u32 *ip, u32 *port) { *ip = s->ip, *port = s->port; }
int sock_ready(struct sock *s) { return s->state == S_SYN || s->state == S_LISTEN || s->state == S_CALLED ? 0 : s->state == S_DEAD ? s->err : 1; }

int sock_is_udp(struct sock *s) { return s->state == S_UDP; }

void sock_close(struct sock *s)
{
	if (s->state == S_OPEN && s->rx_head == s->rx_tail) {
		s->orphan = 1, s->closing = 1, s->tries = 0;
		push(s);
		if (s->fin_acked)
			s->state = S_WAIT;
		if (!s->timer)
			s->timer = now_us() + 2 * SEC;
		return;
	}
	if (s->state == S_OPEN)
		segment(s, s->nxt, 0, RST | ACK);
	sock_free(s);
}

// How much can be read, or E_PIPE at the end.
i64 sock_poll(struct sock *s)
{
	u32 n = s->rx_head - s->rx_tail;
	if (n && s->state == S_UDP)
		return s->rx[s->rx_tail % RX] << 8 | s->rx[(s->rx_tail + 1) % RX];
	return n ? (i64)n : s->state == S_DEAD ? s->err : s->fin_seen ? E_PIPE : 0;
}

// Takes up to n bytes that are there. A UDP packet is taken whole.
u32 sock_take(struct sock *s, u8 *b, u32 n)
{
	u32 have = s->rx_head - s->rx_tail, end = s->rx_head;
	if (have && s->state == S_UDP) {
		have = (u32)sock_poll(s);
		s->rx_tail += 2, end = s->rx_tail + have;
	}
	n = MIN(n, have);
	for (u32 i = 0; i < n; i++)
		b[i] = s->rx[s->rx_tail++ % RX];
	if (s->state == S_UDP)
		s->rx_tail = end;
	else if (s->state == S_OPEN && !s->fin_seen && s->rnxt + room(s) - s->edge >= 2 * MSS)
		ack(s);
	return n;
}

// How many of the n bytes were taken. Zero means that there is no room now.
i64 sock_give(struct sock *s, const u8 *b, u32 n)
{
	if (s->state == S_UDP) {
		if (!net.ip)
			return E_NONET;
		if (n > 1472)
			return E_INVAL;
		memcpy(BODY + 8, b, n);
		udp_send(net.ip, s->mine, s->ip, s->port, n);
		return n;
	}
	if (s->state != S_OPEN)
		return s->state == S_DEAD ? s->err : E_PIPE;
	n = MIN(n, TX - (s->tx_head - s->tx_tail));
	for (u32 i = 0; i < n; i++)
		s->tx[s->tx_head++ % TX] = b[i];
	push(s);
	return n;
}
