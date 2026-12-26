// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Fetches a page over TLS on the host: tls_test PORT NAME ROOTS TIME. Writes what
// came to its output. Ends with 0, or with the number of the error.
// With "vectors" it compares the ciphers with published values.
#include "../user/tls.h"
#include "../user/crypto.h"

int socket(int, int, int), connect(int, const void *, u32), poll(void *, u32, int), openat(int, const char *, int, ...);
void arc4random_buf(void *, unsigned long);
long atol(const char *);
int puts(const char *);
struct file;

int random_bytes(void *b, u64 n) { arc4random_buf(b, n); return 0; }
i64 read_wait(int fd, void *b, u64 n, int ms)
{
	struct { int fd; short want, have; } p = {fd, 1, 0};
	if (poll(&p, 1, MIN(ms, 5000)) <= 0)
		return E_TIMEOUT;
	i64 k = read(fd, b, n);
	return k < 0 ? E_RESET : k;
}

static void from(u8 *o, const char *s)
{
	for (; *s; s += 2)
		*o++ = (u8)((s[0] <= '9' ? s[0] - '0' : s[0] - 'a' + 10) << 4 | (s[1] <= '9' ? s[1] - '0' : s[1] - 'a' + 10));
}

#define CHECK(c) do { if (!(c)) { puts(#c); return 1; } } while (0)

static int vectors(void)
{
	u8 k[32], p[32], o[64], w[64], n[12], a[20], d[200];
	// RFC 7748
	from(k, "a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4");
	from(p, "e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c");
	from(w, "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552");
	x25519(o, k, p);
	CHECK(!memcmp(o, w, 32));
	u8 u[32] = {9}, kk[32] = {9};
	for (int i = 0; i < 1000; i++)
		x25519(o, kk, u), memcpy(u, kk, 32), memcpy(kk, o, 32);
	from(w, "684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51");
	CHECK(!memcmp(kk, w, 32));
	// RFC 8439
	const char *text = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.";
	memcpy(d, text, 114);
	for (int i = 0; i < 32; i++)
		k[i] = (u8)(0x80 + i);
	from(n, "070000004041424344454647"), from(a, "50515253c0c1c2c3c4c5c6c7");
	seal(CHACHA20, k, n, a, 12, d, 114);
	from(w, "1ae10b594f09e26a7e902ecbd0600691");
	CHECK(!memcmp(d + 114, w, 16));
	d[3] ^= 1;
	CHECK(!unseal(CHACHA20, k, n, a, 12, d, 114));
	d[3] ^= 1;
	CHECK(unseal(CHACHA20, k, n, a, 12, d, 114) && !memcmp(d, text, 114));
	// The fourth example of the paper on Galois/Counter mode
	from(k, "feffe9928665731c6d6a8f9467308308"), from(n, "cafebabefacedbaddecaf888"), from(a, "feedfacedeadbeeffeedfacedeadbeefabaddad2");
	from(d, "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39");
	seal(AES128_GCM, k, n, a, 20, d, 60);
	from(w, "5bc94fbc3221a5db94fae95ae7121a47");
	CHECK(!memcmp(d + 60, w, 16));
	d[70] ^= 1;
	CHECK(!unseal(AES128_GCM, k, n, a, 20, d, 60));
	return 0;
}

int main(int c, char **v)
{
	static u8 roots[200000], b[70000];
	if (c < 5)
		return vectors();
	int port = (int)atol(v[1]), f = openat(-2, v[3], 0), e = 0, s = socket(2, 1, 0);
	u64 rl = (u64)read(f, roots, sizeof roots);
	u8 at[16] = {16, 2, (u8)(port >> 8), (u8)port, 127, 0, 0, 1};
	if (connect(s, at, 16))
		return 99;
	tls_plain = c > 6;
	struct tls *t = tls_open(s, v[2], (u64)atol(v[4]), roots, rl, &e);
	if (!t)
		return -e;
	const char *q = c > 5 ? v[5] : "GET /file HTTP/1.0\r\n\r\n";
	if (tls_write(t, q, strlen(q)) < 0)
		return 98;
	i64 k;
	while ((k = tls_read(t, b, sizeof b)) > 0)
		write(1, b, (u64)k);
	tls_close(t);
	return (int)-k;
}
