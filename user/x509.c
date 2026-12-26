// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Certificates: who a server is, and who says so. Everything here comes from a
// stranger, so each length is checked against the piece that it is in.
#include "tls.h"
#include "crypto.h"

struct der { const u8 *p, *e; };
struct key { int kind; struct der n, x; };  // kind: 1 is RSA, 256 and 384 are curves.
struct cert {
	struct der tbs, issuer, subject, spki, sig, names;
	int alg, bits;             // alg: 1 is RSA, 2 is ECDSA.
	int ca, max_below, sign, server, strange;
	u64 from, until;
};

static u64 size(struct der d) { return (u64)(d.e - d.p); }
static int equal(struct der a, struct der b) { return size(a) == size(b) && !memcmp(a.p, b.p, size(a)); }
static int is(struct der a, const char *hex)  // Compares with bytes written as text.
{
	u64 n = strlen(hex) / 2;
	for (u64 i = 0; i < n && size(a) == n; i++) {
		int h = hex[2 * i], l = hex[2 * i + 1];
		if (a.p[i] != (u8)((h <= '9' ? h - '0' : h - 'a' + 10) << 4 | (l <= '9' ? l - '0' : l - 'a' + 10)))
			return 0;
	}
	return size(a) == n;
}

// Takes the next piece out of d. With tag 0 any kind will do. `all` gets the piece
// with its head.
static int take(struct der *d, int tag, struct der *out, struct der *all)
{
	const u8 *start = d->p;
	if (size(*d) < 2 || (tag && *d->p != tag) || (*d->p & 31) == 31)
		return 0;
	u64 n = d->p[1];
	d->p += 2;
	if (n & 0x80) {
		int k = (int)(n & 0x7F);
		if (k < 1 || k > 3 || size(*d) < (u64)k)
			return 0;
		for (n = 0; k--;)
			n = n << 8 | *d->p++;
	}
	if (n > size(*d))
		return 0;
	*out = (struct der){d->p, d->p + n};
	d->p += n;
	if (all)
		*all = (struct der){start, d->p};
	return 1;
}

static int read_key(struct der spki, struct key *k)
{
	struct der s, alg, oid, curve, bits, rsa;
	if (!take(&spki, 0x30, &s, NULL) || !take(&s, 0x30, &alg, NULL) || !take(&alg, 6, &oid, NULL) || !take(&s, 3, &bits, NULL) || !size(bits) || *bits.p++)
		return 0;
	if (is(oid, "2a864886f70d010101")) {
		k->kind = 1;
		return take(&bits, 0x30, &rsa, NULL) && take(&rsa, 2, &k->n, NULL) && take(&rsa, 2, &k->x, NULL);
	}
	if (!is(oid, "2a8648ce3d0201") || !take(&alg, 6, &curve, NULL))
		return 0;
	k->kind = is(curve, "2a8648ce3d030107") ? 256 : is(curve, "2b81040022") ? 384 : 0;
	k->n = bits;
	return k->kind;
}

static int check(const struct key *k, int alg, int pss, int bits, const u8 *hash, struct der sig)
{
	struct der both, r, s;
	if (alg == 1)
		return k->kind == 1 && rsa_check(pss, bits, hash, k->n.p, size(k->n), k->x.p, size(k->x), sig.p, size(sig));
	return k->kind > 1 && take(&sig, 0x30, &both, NULL) && !size(sig) && take(&both, 2, &r, NULL) && take(&both, 2, &s, NULL) && !size(both) &&
	       ecdsa_check(k->kind, hash, (u64)bits / 8, k->n.p, size(k->n), r.p, size(r), s.p, size(s));
}

static int read_time(struct der *d, u64 *out)
{
	struct der t;
	int year = 0, v[5], long_year = size(*d) && *d->p == 0x18;
	if (!take(d, long_year ? 0x18 : 0x17, &t, NULL) || size(t) != (long_year ? 15 : 13) || t.e[-1] != 'Z')
		return 0;
	for (const u8 *p = t.p; p < t.e - 1; p++)
		if (*p < '0' || *p > '9')
			return 0;
	for (int i = 0; i < (long_year ? 4 : 2); i++)
		year = year * 10 + *t.p++ - '0';
	if (!long_year)
		year += year < 50 ? 2000 : 1900;
	for (int i = 0; i < 5; i++, t.p += 2)
		v[i] = (t.p[0] - '0') * 10 + t.p[1] - '0';
	if (year < 1970 || v[0] < 1 || v[0] > 12 || v[1] < 1 || v[1] > 31)
		return 0;
	i64 y = year - (v[0] <= 2), era = y / 400, yoe = y - era * 400;
	i64 doy = (153 * (v[0] + (v[0] > 2 ? -3 : 9)) + 2) / 5 + v[1] - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	*out = (u64)((era * 146097 + doe - 719468) * 86400 + v[2] * 3600 + v[3] * 60 + v[4]);
	return 1;
}

static int read_extensions(struct der list, struct cert *c)
{
	struct der x, oid, crit, v, s, t;
	while (size(list)) {
		if (!take(&list, 0x30, &x, NULL) || !take(&x, 6, &oid, NULL))
			return 0;
		int critical = size(x) && *x.p == 1;
		if (critical && (!take(&x, 1, &crit, NULL) || size(crit) != 1))
			return 0;
		if (!take(&x, 4, &v, NULL))
			return 0;
		if (is(oid, "551d13")) {  // Whether it may sign others, and how many below it.
			if (!take(&v, 0x30, &s, NULL))
				return 0;
			if (size(s) && *s.p == 1)
				c->ca = take(&s, 1, &t, NULL) && size(t) == 1 && *t.p;
			if (size(s)) {
				if (!take(&s, 2, &t, NULL) || size(t) != 1 || *t.p > 127)
					return 0;
				c->max_below = *t.p;
			}
		} else if (is(oid, "551d0f")) {  // What the key is for.
			if (!take(&v, 3, &s, NULL) || size(s) < 2)
				return 0;
			c->sign = !!(s.p[1] & 4);
		} else if (is(oid, "551d25")) {
			if (!take(&v, 0x30, &s, NULL))
				return 0;
			for (c->server = 0; size(s);) {
				if (!take(&s, 6, &t, NULL))
					return 0;
				c->server |= is(t, "2b06010505070301") || is(t, "551d2500");
			}
		} else if (is(oid, "551d11")) {
			if (!take(&v, 0x30, &c->names, NULL))
				return 0;
		} else if (is(oid, "551d1e") || critical) {
			c->strange = 1;  // A limit that is not understood here. Better not to trust it.
		}
	}
	return 1;
}

static int read_cert(struct der d, struct cert *c)
{
	struct der all, t, x, alg, inner, oid, when, v;
	*c = (struct cert){.max_below = 127, .sign = 1, .server = 1};
	if (!take(&d, 0x30, &all, NULL) || size(d) || !take(&all, 0x30, &t, &c->tbs) || !take(&all, 0x30, &x, &alg) || !take(&all, 3, &c->sig, NULL) ||
	    size(all) || !size(c->sig) || *c->sig.p++)
		return 0;
	if (!take(&t, 0xA0, &v, NULL) || !take(&t, 2, &v, NULL) || !take(&t, 0x30, &v, &inner) || !equal(alg, inner) || !take(&t, 0x30, &v, &c->issuer) ||
	    !take(&t, 0x30, &when, NULL) || !read_time(&when, &c->from) || !read_time(&when, &c->until) || !take(&t, 0x30, &v, &c->subject) ||
	    !take(&t, 0x30, &v, &c->spki) || !take(&x, 6, &oid, NULL))
		return 0;
	static const struct { const char *oid; int alg, bits; } A[] = {
		{"2a864886f70d01010b", 1, 256}, {"2a864886f70d01010c", 1, 384}, {"2a864886f70d01010d", 1, 512},
		{"2a8648ce3d040302", 2, 256}, {"2a8648ce3d040303", 2, 384}, {"2a8648ce3d040304", 2, 512}};
	for (int i = 0; i < LEN(A); i++)
		if (is(oid, A[i].oid))
			c->alg = A[i].alg, c->bits = A[i].bits;
	while (size(t)) {
		int tag = *t.p;
		if (!take(&t, 0, &v, NULL))
			return 0;
		if (tag == 0xA3 && (!take(&v, 0x30, &x, NULL) || !read_extensions(x, c)))
			return 0;
	}
	return 1;
}

static int signed_by(const struct cert *c, struct der spki)
{
	struct key k;
	u8 h[64];
	if (!c->alg || !read_key(spki, &k))
		return 0;
	sha(c->bits, c->tbs.p, size(c->tbs), h);
	return check(&k, c->alg, 0, c->bits, h, c->sig);
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int is_for(const struct cert *c, const char *host)
{
	struct der all = c->names, n;
	while (size(all)) {
		int tag = *all.p;
		if (!take(&all, 0, &n, NULL))
			return 0;
		if (tag != 0x82)
			continue;
		const char *h = host;
		if (size(n) > 2 && n.p[0] == '*' && n.p[1] == '.') {  // The star is one word, and not all there is.
			while (*h && *h != '.')
				h++;
			n.p++;
			if (h == host || !*h || !strchr(h + 1, '.'))
				continue;
		}
		u64 i = 0;
		while (i < size(n) && h[i] && lower(h[i]) == lower(n.p[i]))
			i++;
		if (i == size(n) && !h[i] && i)
			return 1;
	}
	return 0;
}

int cert_check(const u8 *list, u64 len, const char *host, u64 now, const u8 *roots, u64 roots_len)
{
	static struct cert c[10];
	struct cert *at = &c[0];
	int n = 0, used = 1;
	while (len) {
		if (len < 3)
			return E_CERT;
		u64 k = (u64)list[0] << 16 | (u64)list[1] << 8 | list[2];
		if (k + 5 > len)
			return E_CERT;
		u64 ext = (u64)list[3 + k] << 8 | list[4 + k];
		if (k + 5 + ext > len)
			return E_CERT;
		if (n < LEN(c) && read_cert((struct der){list + 3, list + 3 + k}, &c[n]))
			n++;
		else if (!n)
			return E_CERT;  // The first one has to be readable. Others may not be needed.
		list += k + 5 + ext, len -= k + 5 + ext;
	}
	if (!n || !is_for(at, host) || !at->server)
		return E_CERT;
	for (int below = 0; below < 6; below++) {
		if (now < at->from || now > at->until || at->strange)
			return E_CERT;
		for (const u8 *r = roots; r < roots + roots_len;) {
			u64 sl = (u64)r[0] | (u64)r[1] << 8, kl = (u64)r[2] | (u64)r[3] << 8, until;
			memcpy(&until, r + 4, 8);
			struct der who = {r + 12, r + 12 + sl}, key = {who.e, who.e + kl};
			if (equal(who, at->issuer) && now <= until && signed_by(at, key))
				return 0;
			r = key.e;
		}
		struct cert *up = NULL;
		for (int i = used; i < n && !up; i++)
			if (equal(c[i].subject, at->issuer) && c[i].ca && c[i].sign && c[i].server && c[i].max_below >= below && signed_by(at, c[i].spki))
				up = &c[i];
		if (!up)
			return E_CERT;
		at = up;
	}
	return E_CERT;
}

int cert_signed(const u8 *list, int old, int scheme, const u8 *data, u64 n, const u8 *sig, u64 slen)
{
	struct cert c;
	struct key k;
	u8 h[64];
	u64 len = (u64)list[0] << 16 | (u64)list[1] << 8 | list[2];
	int plain = old && (scheme == 0x0401 || scheme == 0x0501 || scheme == 0x0601), pss = scheme >> 8 == 8, rsa = plain || pss;
	int bits = plain ? (scheme >> 8) * 128 - 256 : scheme == 0x0403 || scheme == 0x0804 ? 256 : scheme == 0x0503 || scheme == 0x0805 ? 384 : scheme == 0x0806 ? 512 : 0;
	if (!bits || !read_cert((struct der){list + 3, list + 3 + len}, &c) || !read_key(c.spki, &k) || (!rsa && !old && k.kind != bits))
		return 0;
	sha(bits, data, n, h);
	return check(&k, rsa ? 1 : 2, pss, bits, h, (struct der){sig, sig + slen});
}
