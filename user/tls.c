// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// TLS 1.3, the side of the client (RFC 8446). One way to agree on a key (X25519),
// two ciphers, and no shortcuts: no older versions, no return visits, no early data.
#include "tls.h"
#include "crypto.h"

#define REC 16384
#define HS_MAX (1u << 17)
enum { T_CCS = 20, T_ALERT, T_HANDSHAKE, T_DATA };
enum { SERVER_HELLO = 2, TICKET = 4, EXTENSIONS = 8, CERTIFICATE = 11, CERT_REQUEST = 13, CERT_VERIFY = 15, FINISHED = 20, KEY_UPDATE = 24 };

struct way { u8 secret[32], key[32], iv[12]; u64 seq; int on; };
struct tls {
	int fd, cipher, open, ended;
	struct way in, out;
	struct sha log;            // Of all that was said in the handshake.
	u8 rec[REC + 256 + 5], snd[REC + 32];
	u64 at, len;               // What is left of the last record.
	int type;
	u8 *hs;                    // Handshake messages that are not whole yet.
	u64 hs_at, hs_len;
};

static void expand(const u8 *secret, const char *label, const u8 *ctx, u64 clen, u8 *out, u64 n)
{
	u8 m[128], h[32];
	u64 l = strlen(label), k = 0;
	m[k++] = 0, m[k++] = (u8)n, m[k++] = (u8)(l + 6);
	memcpy(m + k, "tls13 ", 6), k += 6;
	memcpy(m + k, label, l), k += l;
	m[k++] = (u8)clen;
	memcpy(m + k, ctx, clen), k += clen;
	m[k++] = 1;  // Never more than the 32 bytes that one round gives.
	hmac(secret, 32, m, k, h);
	memcpy(out, h, n);
}

static void so_far(struct tls *t, u8 h[32])
{
	struct sha s = t->log;
	sha_end(&s, h);
}

static void set_way(struct tls *t, struct way *w, const u8 *secret)
{
	if (secret != w->secret)
		memcpy(w->secret, secret, 32);
	expand(w->secret, "key", NULL, 0, w->key, t->cipher == AES128_GCM ? 16 : 32);
	expand(w->secret, "iv", NULL, 0, w->iv, 12);
	w->seq = 0, w->on = 1;
}

static void nonce(struct way *w, u8 n[12])
{
	memcpy(n, w->iv, 12);
	for (int i = 0; i < 8; i++)
		n[11 - i] ^= (u8)(w->seq >> 8 * i);
	w->seq++;
}

static int put_all(int fd, const u8 *b, u64 n)
{
	while (n) {
		i64 k = write(fd, b, n);
		if (k <= 0)
			return k ? (int)k : E_RESET;
		b += k, n -= (u64)k;
	}
	return 0;
}

static int send(struct tls *t, int type, const u8 *b, u64 n)
{
	while (1) {
		u64 k = MIN(n, REC), m = k;
		u8 *s = t->snd, no[12];
		memcpy(s + 5, b, k);
		if (t->out.on)
			s[5 + m++] = (u8)type, m += 16;
		s[0] = (u8)(t->out.on ? T_DATA : type), s[1] = 3, s[2] = 3, s[3] = (u8)(m >> 8), s[4] = (u8)m;
		if (t->out.on) {
			nonce(&t->out, no);
			seal(t->cipher, t->out.key, no, s, 5, s + 5, m - 16);
		}
		int e = put_all(t->fd, s, 5 + m);
		b += k, n -= k;
		if (e || !n)
			return e;
	}
}

static int get_all(int fd, u8 *b, u64 n)
{
	while (n) {
		i64 k = read_wait(fd, b, n, 30000);
		if (k <= 0)
			return k ? (int)k : E_RESET;  // Cut off, without a goodbye.
		b += k, n -= (u64)k;
	}
	return 0;
}

static int fail(struct tls *t, int why)
{
	u8 alert[2] = {2, (u8)why};
	send(t, T_ALERT, alert, 2);
	t->ended = 1;
	return why == 42 ? E_CERT : E_TLS;
}

// Reads the next record, and opens it.
static int record(struct tls *t)
{
	for (;;) {
		u8 *r = t->rec, no[12];
		int e = get_all(t->fd, r, 5);
		if (e)
			return e;
		u64 n = (u64)r[3] << 8 | r[4];
		if (r[1] != 3 || r[2] != 3 || !n || n > REC + (t->in.on ? 256 : 0))
			return fail(t, 22);
		if ((e = get_all(t->fd, r + 5, n)))
			return e;
		t->type = r[0], t->at = 5, t->len = n;
		if (t->type == T_CCS && !t->open && n == 1 && r[5] == 1)
			continue;  // Only there for old machines on the way.
		if (!t->in.on)
			break;
		if (t->type != T_DATA || n < 17)
			return fail(t, 10);
		nonce(&t->in, no);
		if (!unseal(t->cipher, t->in.key, no, r, 5, r + 5, n - 16))
			return fail(t, 20);
		for (n -= 16; n && !r[4 + n];)
			n--;  // Zeros at the end hide the true length.
		if (!n)
			return fail(t, 10);
		t->type = r[4 + n], t->len = n - 1;
		if (t->len > REC)
			return fail(t, 22);
		break;
	}
	if (t->type == T_ALERT) {
		t->ended = 1;
		return t->len == 2 && t->rec[t->at + 1] == 0 && t->open ? E_PIPE : E_TLS;
	}
	return t->type == T_HANDSHAKE || (t->type == T_DATA && t->open) ? 0 : fail(t, 10);
}

// The next whole handshake message. `m` stays good until the next call.
static int message(struct tls *t, int *type, u8 **m, u64 *n)
{
	if (t->hs_at) {
		memmove(t->hs, t->hs + t->hs_at, t->hs_len - t->hs_at);
		t->hs_len -= t->hs_at, t->hs_at = 0;
	}
	for (;;) {
		u64 want = t->hs_len < 4 ? 4 : 4 + ((u64)t->hs[1] << 16 | (u64)t->hs[2] << 8 | t->hs[3]);
		if (want > HS_MAX)
			return fail(t, 50);
		if (t->hs_len >= 4 && t->hs_len >= want) {
			*type = t->hs[0], *m = t->hs + 4, *n = want - 4, t->hs_at = want;
			return 0;
		}
		int e = record(t);
		if (e)
			return e;
		if (t->type != T_HANDSHAKE || !t->len || t->hs_len + t->len > HS_MAX + REC)
			return fail(t, 10);
		memcpy(t->hs + t->hs_len, t->rec + t->at, t->len);
		t->hs_len += t->len, t->len = 0;
	}
}

static int expect(struct tls *t, int want, u8 **m, u64 *n)
{
	int type, e = message(t, &type, m, n);
	return e ? e : type != want ? fail(t, 10) : 0;
}

static void heard(struct tls *t, const u8 *m, u64 n) { sha_add(&t->log, m - 4, n + 4); }

static u8 *put(u8 *p, const char *hex)
{
	for (; *hex; hex += 2)
		*p++ = (u8)((hex[0] <= '9' ? hex[0] - '0' : hex[0] - 'a' + 10) << 4 | (hex[1] <= '9' ? hex[1] - '0' : hex[1] - 'a' + 10));
	return p;
}

int tls_plain;

static int hello(struct tls *t, const char *host, const u8 mine[32], u8 id[32])
{
	u8 b[700], *p = b + 4, *ext, random[32];
	u64 h = strlen(host);
	int e = random_bytes(random, 32);
	if (e || (e = random_bytes(id, 32)))
		return e;
	p = put(p, "0303");
	memcpy(p, random, 32), p += 32, *p++ = 32;
	memcpy(p, id, 32), p += 32;
	p = put(p, tls_plain ? "000213030100" : "0004130313010100"), ext = p, p += 2;
	*p++ = 0, *p++ = 0, *p++ = 0, *p++ = (u8)(h + 5), *p++ = 0, *p++ = (u8)(h + 3), *p++ = 0, *p++ = 0, *p++ = (u8)h;
	memcpy(p, host, h), p += h;
	p = put(p, "000a00040002001d");                                // The group: X25519.
	p = put(p, "000d00140012040305030804080508060401050106010603");  // Signatures, all with SHA-2.
	p = put(p, "0010000b000908687474702f312e31");                  // "http/1.1"
	p = put(p, "002b0003020304");                                  // The version: TLS 1.3.
	p = put(p, "003300260024001d0020");
	memcpy(p, mine, 32), p += 32;
	u64 n = (u64)(p - ext) - 2;
	ext[0] = (u8)(n >> 8), ext[1] = (u8)n;
	n = (u64)(p - b) - 4;
	b[0] = 1, b[1] = 0, b[2] = (u8)(n >> 8), b[3] = (u8)n;
	sha_add(&t->log, b, n + 4);
	return send(t, T_HANDSHAKE, b, n + 4);
}

static int server_hello(struct tls *t, const u8 id[32], u8 theirs[32])
{
	u8 *m;
	u64 n;
	int e = expect(t, SERVER_HELLO, &m, &n), version = 0, key = 0;
	if (e)
		return e;
	if (n < 74 || m[0] != 3 || m[1] != 3 || m[34] != 32 || memcmp(m + 35, id, 32) || m[69])
		return fail(t, 47);
	t->cipher = m[67] << 8 | m[68];
	if (((t->cipher != AES128_GCM || tls_plain) && t->cipher != CHACHA20) || (u64)(m[70] << 8 | m[71]) != n - 72)
		return fail(t, 47);
	for (u64 i = 72; i < n;) {
		u64 l = i + 4 <= n ? (u64)m[i + 2] << 8 | m[i + 3] : n;
		if (i + 4 + l > n)
			return fail(t, 50);
		const u8 *v = m + i + 4;
		if (m[i] == 0 && m[i + 1] == 43 && l == 2)
			version = v[0] << 8 | v[1];
		if (m[i] == 0 && m[i + 1] == 51 && l == 36 && v[0] == 0 && v[1] == 29 && v[2] == 0 && v[3] == 32)
			memcpy(theirs, v + 4, 32), key = 1;
		i += 4 + l;
	}
	// Without a key it asks for another group, and there is none.
	if (version != 0x0304 || !key)
		return fail(t, version != 0x0304 ? 70 : 40);
	heard(t, m, n);
	return t->hs_at == t->hs_len ? 0 : fail(t, 10);
}

static int handshake(struct tls *t, const char *host, u64 now, const u8 *roots, u64 roots_len)
{
	static const u8 zero[32], base[32] = {9};
	u8 secret[32], mine[32], theirs[32], id[32], shared[32], none[32], h[32], early[32], step[32], hs[32], cs[32], ss[32], master[32], k[32];
	u8 *m;
	u64 n;
	int e = random_bytes(secret, 32), type, asked = 0;
	if (e)
		return e;
	x25519(mine, secret, base);
	if ((e = hello(t, host, mine, id)) || (e = server_hello(t, id, theirs)))
		return e;
	x25519(shared, secret, theirs);
	memset(secret, 0, 32);
	if (same(shared, zero, 32))
		return fail(t, 47);
	sha(256, "", 0, none);
	hmac(zero, 32, zero, 32, early);
	expand(early, "derived", none, 32, step, 32);
	hmac(step, 32, shared, 32, hs);
	so_far(t, h);
	expand(hs, "c hs traffic", h, 32, cs, 32), expand(hs, "s hs traffic", h, 32, ss, 32);
	expand(hs, "derived", none, 32, step, 32), hmac(step, 32, zero, 32, master);
	if ((e = put_all(t->fd, (const u8 *)"\x14\x03\x03\x00\x01\x01", 6)))
		return e;
	set_way(t, &t->in, ss), set_way(t, &t->out, cs);

	if ((e = expect(t, EXTENSIONS, &m, &n)))
		return e;
	heard(t, m, n);
	if ((e = message(t, &type, &m, &n)))
		return e;
	u8 context[256];
	u64 clen = 0;
	if (type == CERT_REQUEST) {
		if (!n || (clen = m[0]) + 1 > n)
			return fail(t, 50);
		memcpy(context, m + 1, clen);
		asked = 1;
		heard(t, m, n);
		if ((e = message(t, &type, &m, &n)))
			return e;
	}
	if (type != CERTIFICATE || n < 9 || m[0] || ((u64)m[1] << 16 | (u64)m[2] << 8 | m[3]) != n - 4)
		return fail(t, 10);
	if (cert_check(m + 4, n - 4, host, now, roots, roots_len))
		return fail(t, 42);
	u8 *leaf = malloc(n);
	if (!leaf)
		return E_NOMEM;
	memcpy(leaf, m + 4, n - 4);
	heard(t, m, n);

	u8 what[130];
	memset(what, ' ', 64), memcpy(what + 64, "TLS 1.3, server CertificateVerify", 34);
	so_far(t, what + 98);
	e = expect(t, CERT_VERIFY, &m, &n);
	if (!e && (n < 4 || (u64)(m[2] << 8 | m[3]) != n - 4 || !cert_signed(leaf, m[0] << 8 | m[1], what, 130, m + 4, n - 4)))
		e = fail(t, 42);
	free(leaf);
	if (e)
		return e;
	heard(t, m, n);

	expand(ss, "finished", NULL, 0, k, 32);
	so_far(t, h);
	hmac(k, 32, h, 32, step);
	if ((e = expect(t, FINISHED, &m, &n)))
		return e;
	if (n != 32 || !same(m, step, 32))
		return fail(t, 51);
	heard(t, m, n);
	if (t->hs_at != t->hs_len)
		return fail(t, 10);

	u8 cap[32], sap[32], b[300];
	so_far(t, h);
	expand(master, "c ap traffic", h, 32, cap, 32), expand(master, "s ap traffic", h, 32, sap, 32);
	if (asked) {  // It wants to know who we are. That is not told.
		b[0] = CERTIFICATE, b[1] = 0, b[2] = (u8)((clen + 4) >> 8), b[3] = (u8)(clen + 4), b[4] = (u8)clen;
		memcpy(b + 5, context, clen), memset(b + 5 + clen, 0, 3);
		sha_add(&t->log, b, clen + 8);
		if ((e = send(t, T_HANDSHAKE, b, clen + 8)))
			return e;
	}
	expand(cs, "finished", NULL, 0, k, 32);
	so_far(t, h);
	b[0] = FINISHED, b[1] = b[2] = 0, b[3] = 32;
	hmac(k, 32, h, 32, b + 4);
	if ((e = send(t, T_HANDSHAKE, b, 36)))
		return e;
	set_way(t, &t->in, sap), set_way(t, &t->out, cap);
	t->open = 1;
	return 0;
}

struct tls *tls_open(int fd, const char *host, u64 unix_s, const u8 *roots, u64 roots_len, int *err)
{
	struct tls *t = malloc(sizeof *t);
	*err = E_NOMEM;
	if (!t)
		return NULL;
	memset(t, 0, sizeof *t);
	t->fd = fd;
	t->hs = malloc(HS_MAX + REC);
	sha_init(&t->log, 256);
	if (t->hs)
		*err = strlen(host) > 250 ? E_INVAL : handshake(t, host, unix_s, roots, roots_len);
	if (!*err)
		return t;
	t->ended = 1;
	tls_close(t);
	return NULL;
}

i64 tls_read(struct tls *t, void *b, u64 n)
{
	while (!t->len || t->type != T_DATA) {
		if (t->ended)
			return 0;
		int e = record(t), type;
		if (e)
			return e == E_PIPE ? 0 : e;
		if (t->type != T_HANDSHAKE)
			continue;
		// Messages may still come: tickets, which are not used, and new keys.
		if (t->hs_len - t->hs_at + t->len > HS_MAX || !t->len)
			return fail(t, 10);
		memmove(t->hs, t->hs + t->hs_at, t->hs_len - t->hs_at), t->hs_len -= t->hs_at, t->hs_at = 0;
		memcpy(t->hs + t->hs_len, t->rec + t->at, t->len);
		t->hs_len += t->len, t->len = 0;
		while (t->hs_len - t->hs_at >= 4) {
			u8 *m = t->hs + t->hs_at;
			u64 k = (u64)m[1] << 16 | (u64)m[2] << 8 | m[3];
			if (k + 4 > HS_MAX)
				return fail(t, 10);
			if (t->hs_len - t->hs_at < k + 4)
				break;
			type = m[0], t->hs_at += k + 4;
			if (type == KEY_UPDATE && k == 1 && t->hs_at == t->hs_len) {
				u8 next[32], answer[5] = {KEY_UPDATE, 0, 0, 1, 0};
				expand(t->in.secret, "traffic upd", NULL, 0, next, 32), set_way(t, &t->in, next);
				if (m[4] == 1) {
					if ((e = send(t, T_HANDSHAKE, answer, 5)))
						return e;
					expand(t->out.secret, "traffic upd", NULL, 0, next, 32), set_way(t, &t->out, next);
				}
			} else if (type != TICKET) {
				return fail(t, 10);
			}
		}
	}
	n = MIN(n, t->len);
	memcpy(b, t->rec + t->at, n);
	t->at += n, t->len -= n;
	return (i64)n;
}

i64 tls_write(struct tls *t, const void *b, u64 n)
{
	int e = t->ended ? E_PIPE : n ? send(t, T_DATA, b, n) : 0;
	return e ? e : (i64)n;
}

void tls_close(struct tls *t)
{
	static const u8 bye[2] = {1, 0};
	if (!t->ended)
		send(t, T_ALERT, bye, 2);
	free(t->hs);
	memset(t, 0, sizeof *t);
	free(t);
}
