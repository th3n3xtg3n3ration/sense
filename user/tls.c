// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// TLS 1.3, the side of the client (RFC 8446), and 1.2 (RFC 5246) for servers that know no better.
// Two ways to agree on a key (X25519 and P-256), and no shortcuts: no return visits, no early data,
// and nothing of 1.2 that is known to be weak. There a key is always made for this one connection,
// and every record is sealed as a whole.
#include "tls.h"
#include "crypto.h"

#define REC 16384
#define HS_MAX (1u << 17)
enum { T_CCS = 20, T_ALERT, T_HANDSHAKE, T_DATA };
enum { SERVER_HELLO = 2, TICKET = 4, EXTENSIONS = 8, CERTIFICATE = 11, SERVER_KEY, CERT_REQUEST, HELLO_DONE, CERT_VERIFY, CLIENT_KEY, FINISHED = 20, KEY_UPDATE = 24 };
enum { X25519 = 0x001D, P256 = 0x0017 };

struct way { u8 secret[32], key[32], iv[12]; u64 seq; int on; };
struct tls {
	int fd, cipher, open, ended;
	int old, rsa, bound;       // It is TLS 1.2, signed with RSA, and its key is bound to all that was said.
	int bits;                  // Of the hash.
	int ready;                 // In TLS 1.2: the keys are there, and the other side has not begun to use them.
	struct way in, out;
	struct sha log, log384;    // Of all that was said in the handshake.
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

static void said(struct tls *t, const u8 *m, u64 n) { sha_add(&t->log, m, n), sha_add(&t->log384, m, n); }

static void so_far(struct tls *t, u8 *h)
{
	struct sha s = t->bits == 384 ? t->log384 : t->log;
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

// The nonce of a record, and what else its seal covers. Returns the length of the latter.
static u64 frame(struct tls *t, struct way *w, const u8 *head, u64 n, const u8 *sent, u8 no[12], u8 aad[13])
{
	if (!t->old) {
		nonce(w, no), memcpy(aad, head, 5);
		return 5;
	}
	for (int i = 0; i < 8; i++)
		aad[7 - i] = (u8)(w->seq >> 8 * i);
	memcpy(aad + 8, head, 3), aad[11] = (u8)(n >> 8), aad[12] = (u8)n;
	nonce(w, no);
	if (sent)
		memcpy(no, w->iv, 4), memcpy(no + 4, sent, 8);
	return 13;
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
		// With AES, TLS 1.2 sends a part of the nonce before the data. It is the number of the record.
		u64 k = MIN(n, REC), m = k, skip = t->out.on && t->old && t->cipher != CHACHA20 ? 8 : 0;
		u8 *s = t->snd, no[12], aad[13];
		memcpy(s + 5 + skip, b, k);
		if (t->out.on && !t->old)
			s[5 + m++] = (u8)type;
		u64 whole = skip + m + (t->out.on ? 16 : 0);
		s[0] = (u8)(t->out.on && !t->old ? T_DATA : type), s[1] = 3, s[2] = 3, s[3] = (u8)(whole >> 8), s[4] = (u8)whole;
		for (u64 i = 0; i < skip; i++)
			s[5 + i] = (u8)(t->out.seq >> (56 - 8 * i));
		if (t->out.on) {
			u64 alen = frame(t, &t->out, s, m, skip ? s + 5 : NULL, no, aad);
			seal(t->cipher, t->out.key, no, aad, alen, s + 5 + skip, m);
		}
		int e = put_all(t->fd, s, 5 + whole);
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
		u8 *r = t->rec, no[12], aad[13];
		int e = get_all(t->fd, r, 5);
		if (e)
			return e;
		u64 n = (u64)r[3] << 8 | r[4];
		if (r[1] != 3 || r[2] != 3 || !n || n > REC + (t->in.on ? 256 : 0))
			return fail(t, 22);
		if ((e = get_all(t->fd, r + 5, n)))
			return e;
		t->type = r[0], t->at = 5, t->len = n;
		if (t->type == T_CCS && !t->open && n == 1 && r[5] == 1 && !t->old)
			continue;  // Only there for old machines on the way.
		if (t->type == T_CCS && t->ready && n == 1 && r[5] == 1 && !t->hs_len) {
			t->ready = 0, t->in.on = 1;  // In TLS 1.2 it means: from now on all is sealed.
			continue;
		}
		if (!t->in.on && t->type == T_ALERT && n == 2 && r[5] == 1 && r[6] == 112)
			continue;  // "I do not know that name", only as a warning. The certificate will tell.
		if (!t->in.on)
			break;
		if (t->old) {
			u64 skip = t->cipher == CHACHA20 ? 0 : 8;
			if (n < skip + 16)
				return fail(t, 10);
			t->at = 5 + skip, t->len = n - skip - 16;
			u64 alen = frame(t, &t->in, r, t->len, skip ? r + 5 : NULL, no, aad);
			if (t->len > REC)
				return fail(t, 22);
			if (!unseal(t->cipher, t->in.key, no, aad, alen, r + t->at, t->len))
				return fail(t, 20);
			break;
		}
		if (t->type != T_DATA || n < 17)
			return fail(t, 10);
		u64 alen = frame(t, &t->in, r, n, NULL, no, aad);
		if (!unseal(t->cipher, t->in.key, no, aad, alen, r + 5, n - 16))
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

static void heard(struct tls *t, const u8 *m, u64 n) { said(t, m - 4, n + 4); }

static u8 *put(u8 *p, const char *hex)
{
	for (; *hex; hex += 2)
		*p++ = (u8)((hex[0] <= '9' ? hex[0] - '0' : hex[0] - 'a' + 10) << 4 | (hex[1] <= '9' ? hex[1] - '0' : hex[1] - 'a' + 10));
	return p;
}

int tls_plain;

// What both sides bring to the key.
struct deal {
	u8 xs[32], xp[32], ps[32], pp[65];  // Our secrets and points, on X25519 and on P-256.
	u8 id[32], random[64];              // Ours, then theirs.
	u8 theirs[65];
	int group;
};

static int shared(const struct deal *d, u8 out[32])
{
	static const u8 zero[32];
	u8 p[65];
	if (d->group == X25519) {
		x25519(out, d->xs, d->theirs);
		return !same(out, zero, 32);
	}
	if (!p256(p, d->ps, d->theirs))
		return 0;
	memcpy(out, p + 1, 32);
	return 1;
}

static int hello(struct tls *t, const char *host, struct deal *d)
{
	static const u8 base[32] = {9};
	u8 b[800], *p = b + 4, *ext;
	u64 h = strlen(host);
	int e;
	if ((e = random_bytes(d->xs, 32)) || (e = random_bytes(d->ps, 32)) || (e = random_bytes(d->id, 32)) || (e = random_bytes(d->random, 32)))
		return e;
	x25519(d->xp, d->xs, base);
	if (!p256(d->pp, d->ps, NULL))
		return E_TLS;
	p = put(p, "0303");
	memcpy(p, d->random, 32), p += 32, *p++ = 32;
	memcpy(p, d->id, 32), p += 32;
	p = put(p, tls_plain ? "00061303cca9cca80100" : "001013031301c02bc02fc02cc030cca9cca80100"), ext = p, p += 2;
	*p++ = 0, *p++ = 0, *p++ = 0, *p++ = (u8)(h + 5), *p++ = 0, *p++ = (u8)(h + 3), *p++ = 0, *p++ = 0, *p++ = (u8)h;
	memcpy(p, host, h), p += h;
	p = put(p, "000a00060004001d0017");                            // The groups: X25519 and P-256.
	p = put(p, "000d00140012040305030804080508060401050106010603");  // Signatures, all with SHA-2.
	p = put(p, "0010000b000908687474702f312e31");                  // "http/1.1"
	p = put(p, "002b00050403040303");                              // The versions: TLS 1.3, then 1.2.
	p = put(p, "000b00020100" "00170000" "ff01000100");            // Only for 1.2: whole points, bound keys, no second handshake.
	p = put(p, "0033006b0069" "001d0020");
	memcpy(p, d->xp, 32), p = put(p + 32, "00170041");
	memcpy(p, d->pp, 65), p += 65;
	u64 n = (u64)(p - ext) - 2;
	ext[0] = (u8)(n >> 8), ext[1] = (u8)n;
	n = (u64)(p - b) - 4;
	b[0] = 1, b[1] = 0, b[2] = (u8)(n >> 8), b[3] = (u8)n;
	said(t, b, n + 4);
	return send(t, T_HANDSHAKE, b, n + 4);
}

static int server_hello(struct tls *t, struct deal *d)
{
	u8 *m;
	u64 n;
	int e = expect(t, SERVER_HELLO, &m, &n), version = 0, safe = 0;
	if (e)
		return e;
	if (n < 38 || m[0] != 3 || m[1] != 3)
		return fail(t, n < 38 ? 50 : 70);
	u64 sid = m[34], i = 38 + sid;
	if (sid > 32 || n < i || m[i - 1] || (n > i && (n < i + 2 || (u64)(m[i] << 8 | m[i + 1]) != n - i - 2)))
		return fail(t, 47);
	int suite = m[i - 3] << 8 | m[i - 2];
	memcpy(d->random + 32, m + 2, 32);
	for (i += 2; i < n;) {
		u64 l = i + 4 <= n ? (u64)m[i + 2] << 8 | m[i + 3] : n;
		if (i + 4 + l > n)
			return fail(t, 50);
		const u8 *v = m + i + 4;
		int kind = m[i] << 8 | m[i + 1], group = l > 4 ? v[0] << 8 | v[1] : 0;
		if (kind == 43 && l == 2)
			version = v[0] << 8 | v[1];
		if (kind == 51 && ((group == X25519 && l == 36) || (group == P256 && l == 69)) && (u64)(v[2] << 8 | v[3]) == l - 4)
			memcpy(d->theirs, v + 4, l - 4), d->group = group;
		if (kind == 0x17 && !l)
			t->bound = 1;
		if (kind == 0xFF01 && l == 1 && !v[0])
			safe = 1;
		i += 4 + l;
	}
	heard(t, m, n);
	t->bits = 256;
	if (version) {
		if (version != 0x0304)
			return fail(t, 70);
		t->cipher = suite;
		if (sid != 32 || memcmp(m + 35, d->id, 32) || ((suite != AES128_GCM || tls_plain) && suite != CHACHA20))
			return fail(t, 47);
		// Without a key it asks for another group, and there is none.
		return !d->group ? fail(t, 40) : t->hs_at == t->hs_len ? 0 : fail(t, 10);
	}
	// TLS 1.2. A server that knows 1.3 says so in its random number. If it does, somebody on the way has
	// changed what we said, to get the older version.
	if (!memcmp(d->random + 56, "DOWNGRD", 7))
		return fail(t, 47);
	static const struct { int suite, cipher, rsa, bits; } S[] = {
		{0xC02B, AES128_GCM, 0, 256}, {0xC02F, AES128_GCM, 1, 256}, {0xC02C, AES256_GCM, 0, 384},
		{0xC030, AES256_GCM, 1, 384}, {0xCCA9, CHACHA20, 0, 256}, {0xCCA8, CHACHA20, 1, 256}};
	t->old = 1, t->cipher = 0, d->group = 0;
	for (int k = 0; k < LEN(S); k++)
		if (S[k].suite == suite && (!tls_plain || S[k].cipher == CHACHA20))
			t->cipher = S[k].cipher, t->rsa = S[k].rsa, t->bits = S[k].bits;
	return !t->cipher ? fail(t, 47) : safe ? 0 : fail(t, 40);
}

// The function of TLS 1.2 that makes many bytes out of a secret.
static void stretch(struct tls *t, const u8 *secret, u64 slen, const char *label, const u8 *seed, u64 n, u8 *out, u64 want)
{
	u8 b[48 + 32 + 64], h[48];
	u64 size = (u64)t->bits / 8, l = strlen(label);
	memcpy(b + size, label, l), memcpy(b + size + l, seed, n);
	hmac_with(t->bits, secret, slen, b + size, l + n, b);
	for (;;) {
		hmac_with(t->bits, secret, slen, b, size + l + n, h);
		memcpy(out, h, MIN(want, size));
		if (want <= size)
			return;
		out += size, want -= size;
		hmac_with(t->bits, secret, slen, b, size, h), memcpy(b, h, size);
	}
}

// The rest of the handshake in TLS 1.2.
static int handshake_old(struct tls *t, struct deal *d, const char *host, u64 now, const u8 *roots, u64 roots_len)
{
	u8 *m, h[48], secret[32], master[48], keys[88], b[80], seed[64], check[12];
	u64 n, len = 0;
	int e = expect(t, CERTIFICATE, &m, &n), type, asked = 0;
	if (e)
		return e;
	if (n < 6 || ((u64)m[0] << 16 | (u64)m[1] << 8 | m[2]) != n - 3)
		return fail(t, 50);
	heard(t, m, n);
	// The list as TLS 1.3 has it: two more bytes after each certificate. The shortest takes 4 here and 6 there.
	u8 *list = malloc(2 * n);
	if (!list)
		return E_NOMEM;
	for (u64 i = 3; i < n;) {
		u64 k = i + 3 <= n ? (u64)m[i] << 16 | (u64)m[i + 1] << 8 | m[i + 2] : 0;
		if (!k || i + 3 + k > n) {
			free(list);
			return fail(t, 50);
		}
		memcpy(list + len, m + i, 3 + k), len += 3 + k, i += 3 + k;
		list[len++] = 0, list[len++] = 0;
	}
	e = cert_check(list, len, host, now, roots, roots_len) ? fail(t, 42) : expect(t, SERVER_KEY, &m, &n);
	if (!e) {
		u64 plen = n > 4 ? m[3] : 0, k = 4 + plen;
		d->group = n > 4 && m[0] == 3 ? m[1] << 8 | m[2] : 0;
		if (!((d->group == X25519 && plen == 32) || (d->group == P256 && plen == 65)) || n < k + 4 || (u64)(m[k + 2] << 8 | m[k + 3]) != n - k - 4) {
			e = fail(t, 47);
		} else {
			// The key of the server is signed together with both random numbers, so it is from now and for us.
			u8 what[64 + 69];
			int scheme = m[k] << 8 | m[k + 1], rsa = scheme >> 8 == 8 || (scheme & 255) == 1;
			memcpy(what, d->random, 64), memcpy(what + 64, m, k), memcpy(d->theirs, m + 4, plen);
			if (rsa != t->rsa || !cert_signed(list, 1, scheme, what, 64 + k, m + k + 4, n - k - 4))
				e = fail(t, 42);
		}
	}
	free(list);
	if (e)
		return e;
	heard(t, m, n);
	if ((e = message(t, &type, &m, &n)))
		return e;
	if (type == CERT_REQUEST) {
		asked = 1, heard(t, m, n);
		if ((e = message(t, &type, &m, &n)))
			return e;
	}
	if (type != HELLO_DONE || n || t->hs_at != t->hs_len)
		return fail(t, 10);
	heard(t, m, n);

	if (!shared(d, secret))
		return fail(t, 47);
	if (asked) {  // It wants to know who we are. That is not told.
		static const u8 nobody[7] = {CERTIFICATE, 0, 0, 3};
		said(t, nobody, 7);
		if ((e = send(t, T_HANDSHAKE, nobody, 7)))
			return e;
	}
	u64 plen = d->group == X25519 ? 32 : 65;
	b[0] = CLIENT_KEY, b[1] = b[2] = 0, b[3] = (u8)(plen + 1), b[4] = (u8)plen;
	memcpy(b + 5, d->group == X25519 ? d->xp : d->pp, plen);
	said(t, b, plen + 5);
	if ((e = send(t, T_HANDSHAKE, b, plen + 5)))
		return e;
	u64 size = (u64)t->bits / 8, kl = t->cipher == AES128_GCM ? 16 : 32, il = t->cipher == CHACHA20 ? 12 : 4;
	so_far(t, h);
	if (t->bound)
		stretch(t, secret, 32, "extended master secret", h, size, master, 48);
	else
		stretch(t, secret, 32, "master secret", d->random, 64, master, 48);
	memset(secret, 0, 32);
	memcpy(seed, d->random + 32, 32), memcpy(seed + 32, d->random, 32);
	stretch(t, master, 48, "key expansion", seed, 64, keys, 2 * (kl + il));
	memcpy(t->out.key, keys, kl), memcpy(t->in.key, keys + kl, kl);
	memcpy(t->out.iv, keys + 2 * kl, il), memcpy(t->in.iv, keys + 2 * kl + il, il);
	if ((e = put_all(t->fd, (const u8 *)"\x14\x03\x03\x00\x01\x01", 6)))
		return e;
	t->out.on = 1, t->ready = 1;
	b[0] = FINISHED, b[1] = b[2] = 0, b[3] = 12;
	stretch(t, master, 48, "client finished", h, size, b + 4, 12);
	said(t, b, 16);
	if ((e = send(t, T_HANDSHAKE, b, 16)))
		return e;
	so_far(t, h);
	stretch(t, master, 48, "server finished", h, size, check, 12);
	memset(master, 0, 48), memset(keys, 0, sizeof keys);
	if ((e = expect(t, FINISHED, &m, &n)))
		return e;
	if (!t->in.on || t->hs_at != t->hs_len)
		return fail(t, 10);
	if (n != 12 || !same(m, check, 12))
		return fail(t, 51);
	t->open = 1;
	return 0;
}

static int handshake(struct tls *t, const char *host, u64 now, const u8 *roots, u64 roots_len)
{
	static const u8 zero[32];
	struct deal d = {0};
	u8 secret[32], none[32], h[32], early[32], step[32], hs[32], cs[32], ss[32], master[32], k[32];
	u8 *m;
	u64 n;
	int e, type, asked = 0;
	if ((e = hello(t, host, &d)) || (e = server_hello(t, &d)))
		return e;
	if (t->old) {
		e = handshake_old(t, &d, host, now, roots, roots_len);
		memset(&d, 0, sizeof d);
		return e;
	}
	int agreed = shared(&d, secret);
	memset(&d, 0, sizeof d);
	if (!agreed)
		return fail(t, 47);
	sha(256, "", 0, none);
	hmac(zero, 32, zero, 32, early);
	expand(early, "derived", none, 32, step, 32);
	hmac(step, 32, secret, 32, hs);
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
	if (!e && (n < 4 || (u64)(m[2] << 8 | m[3]) != n - 4 || !cert_signed(leaf, 0, m[0] << 8 | m[1], what, 130, m + 4, n - 4)))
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
		said(t, b, clen + 8);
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
	sha_init(&t->log, 256), sha_init(&t->log384, 384), t->bits = 256;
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
		if (t->old)
			return fail(t, 100);  // It wants to begin again, which is not done.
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
