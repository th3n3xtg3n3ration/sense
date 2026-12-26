// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The network in the shell: "getir ADDRESS" writes a page to its output, "adres
// NAME" tells the number of a computer, and "net" how this one is connected. The
// browser uses "getir --sayfa FROM ADDRESS", which tells first what is coming. With "--gonder" the words
// of a form come from the input, where no list of programs shows them.
#include "web.h"

static void ip_text(char *o, u64 n, u32 a) { fmt(o, n, "%u.%u.%u.%u", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255); }

static int fail(const char *what, i64 e)
{
	eprint("%s: %s\n", what, error_text(e));
	return 1;
}

static int status(void)
{
	struct sz_net n;
	char a[16], g[16], d[16], s[32], r[32];
	SYS(SYS_NET, &n);
	if (!n.up || !n.ip) {
		print("%s\n", n.up ? L("ağ bağlantısı yok") : L("ağ kartı yok"));
		return 1;
	}
	ip_text(a, 16, n.ip), ip_text(g, 16, n.gateway), ip_text(d, 16, n.dns);
	size_text(s, sizeof s, n.sent), size_text(r, sizeof r, n.received);
	print(L("adres     %s\ngeçit     %s\nad sorma  %s\n"), a, g, d);
	print(L("giden     %s\ngelen     %s\n"), s, r);
	return 0;
}

static int put_all(const u8 *b, u64 n)
{
	while (n) {
		i64 k = write(1, b, MIN(n, 65536));
		if (k <= 0)
			return (int)k;
		b += k, n -= (u64)k;
	}
	return 0;
}

int main(int c, char **v)
{
	struct page p;
	char a[16];
	u32 ip;
	int e;
	if (!strcmp(v[0], "net"))
		return status();
	if (!strcmp(v[0], "lookup")) {
		if (c != 2)
			return fail(L("lookup AD"), E_INVAL);
		if ((e = web_find(v[1], &ip)))
			return fail(v[1], e);
		ip_text(a, 16, ip);
		print("%s\n", a);
		return 0;
	}
	int sends = c == 4 && !strcmp(v[1], "--gonder");
	if (sends || (c == 4 && !strcmp(v[1], "--sayfa"))) {
		static char words[FORM_MAX + 1];
		u64 n = 0;
		for (i64 k; sends && n < sizeof words && (k = read(0, words + n, sizeof words - n)) > 0;)
			n += (u64)k;
		memset(&p, 0, sizeof p);
		e = n > FORM_MAX ? E_NOSPC : web_send(v[3], v[2][0] ? v[2] : NULL, sends ? words : NULL, n, &p);
		print("%d\n%s\n%s\n", e ? e : p.status, p.type, p.url);
		return e ? 1 : put_all(p.body, p.size) != 0;
	}
	if (c != 2)
		return fail(L("fetch ADRES"), E_INVAL);
	if ((e = web_get(v[1], NULL, &p)))
		return fail(p.url[0] ? p.url : v[1], e);
	if (p.status != 200)
		eprint(L("%s: sunucu %d dedi\n"), p.url, p.status);
	e = put_all(p.body, p.size);
	return e ? fail(p.url, e) : p.status != 200;
}
