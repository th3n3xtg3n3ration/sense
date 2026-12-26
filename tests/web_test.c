// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Runs the web library in a made-up world with its own name server and its own
// servers, some of them hostile, and then feeds it with random rubbish.
#include "../user/sense.h"
#undef SYS_
#define SYS_(n, a, b, c, d, e, ...) world(n, (u64)(a), (u64)(b), (u64)(c), (u64)(d), (u64)(e))
static i64 world(i64 n, u64 a, u64 b, u64 c, u64 d, u64 e);
#define asm(...) _Static_assert(1, "")
#include "../user/web.c"
#undef asm
#include "../user/html.h"

int printf(const char *, ...), snprintf(char *, unsigned long, const char *, ...), puts(const char *);
void abort(void);
const u8 roots[1], roots_end[1];

static u32 seed = 7;
static u32 rnd(u32 n) { seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5; return seed % n; }
#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); abort(); } } while (0)

// What the library needs from user/lib.c.
int fmt(char *o, u64 n, const char *f, ...)
{
	__builtin_va_list a;
	int vsnprintf(char *, unsigned long, const char *, __builtin_va_list);
	__builtin_va_start(a, f);
	int k = vsnprintf(o, n, f, a);
	__builtin_va_end(a);
	return k;
}
int utf8_next(const char **s)
{
	const u8 *p = (const u8 *)*s;
	int c = *p, n = c < 0x80 ? 0 : c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
	if (!c)
		return 0;
	(*s)++;
	if (n < 0)
		return 0xFFFD;
	c = n ? c & (0x3F >> n) : c;
	for (; n; n--, (*s)++) {
		if ((*(const u8 *)*s & 0xC0) != 0x80)
			return 0xFFFD;
		c = c << 6 | (**s & 0x3F);
	}
	return c ? c : 0xFFFD;
}
int utf8_put(char *o, u32 c)
{
	if (c < 0x80)
		return o[0] = (char)c, 1;
	if (c < 0x800)
		return o[0] = (char)(0xC0 | c >> 6), o[1] = (char)(0x80 | (c & 63)), 2;
	if (c < 0x10000)
		return o[0] = (char)(0xE0 | c >> 12), o[1] = (char)(0x80 | (c >> 6 & 63)), o[2] = (char)(0x80 | (c & 63)), 3;
	return o[0] = (char)(0xF0 | c >> 18), o[1] = (char)(0x80 | (c >> 12 & 63)), o[2] = (char)(0x80 | (c >> 6 & 63)), o[3] = (char)(0x80 | (c & 63)), 4;
}
int random_bytes(void *b, u64 n) { for (u64 i = 0; i < n; i++) ((u8 *)b)[i] = (u8)rnd(256); return 0; }
int lang_get(void) { return 0; }
static u64 clock_us;
u64 now_us(void) { return clock_us += 10; }
void sleep_ms(u64 ms) { clock_us += ms * 1000; }

// The world: names, and what each server says.
#define IP(a, b, c, d) ((u32)(a) << 24 | (b) << 16 | (c) << 8 | (d))
static const struct { const char *name; u32 ip; } NAMES[] = {{"iyi.test", IP(93, 1, 1, 1)}, {"kotu.test", IP(93, 1, 1, 2)}, {"icerisi.test", IP(127, 0, 0, 1)},
	{"ev.test", IP(192, 168, 1, 5)}};
static const struct { u32 ip; const char *path, *answer; } PAGES[] = {
	{IP(93, 1, 1, 1), "/", "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 7\r\n\r\nmerhaba"},
	{IP(93, 1, 1, 1), "/parca", "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nmer\r\n4;x=y\r\nhaba\r\n0\r\n\r\n"},
	{IP(93, 1, 1, 1), "/sonsuz", "HTTP/1.0 200 OK\n\nmerhaba"},
	{IP(93, 1, 1, 1), "/git", "HTTP/1.1 302 Found\r\nLocation: a/../\r\nContent-Length: 0\r\n\r\n"},
	{IP(93, 1, 1, 1), "/yarim", "HTTP/1.1 200 OK\r\nContent-Length: 70\r\n\r\nmerhaba"},
	{IP(93, 1, 1, 1), "/yarimparca", "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nmer\r\n"},
	{IP(93, 1, 1, 1), "/iki", "HTTP/1.1 200 OK\r\nContent-Length: 7\r\nContent-Length: 5\r\n\r\nmerhaba"},
	{IP(93, 1, 1, 1), "/sikisik", "HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\nContent-Length: 1\r\n\r\nx"},
	{IP(93, 1, 1, 1), "/dusur", "HTTP/1.1 301 Moved\r\nLocation: http://iyi.test/\r\nContent-Length: 0\r\n\r\n"},
	{IP(93, 1, 1, 2), "/sayi", "HTTP/1.1 302 Found\r\nLocation: http://10.0.2.2/\r\nContent-Length: 0\r\n\r\n"},
	{IP(93, 1, 1, 2), "/ad", "HTTP/1.1 302 Found\r\nLocation: http://icerisi.test/\r\nContent-Length: 0\r\n\r\n"},
	{IP(93, 1, 1, 2), "/dosya", "HTTP/1.1 302 Found\r\nLocation: file:///ayar\r\nContent-Length: 0\r\n\r\n"},
	{IP(93, 1, 1, 2), "/dongu", "HTTP/1.1 302 Found\r\nLocation: /dongu\r\nContent-Length: 0\r\n\r\n"},
	{IP(93, 1, 1, 1), "/sonra", "HTTP/1.1 303 See\r\nLocation: /\r\nContent-Length: 0\r\n\r\n"},
	{IP(93, 1, 1, 1), "/yine", "HTTP/1.1 307 Again\r\nLocation: /\r\nContent-Length: 0\r\n\r\n"},
	{IP(93, 1, 1, 1), "/baskasina", "HTTP/1.1 307 Again\r\nLocation: http://kotu.test/al\r\nContent-Length: 0\r\n\r\n"},
	{IP(10, 0, 2, 2), "/", "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\ngizli"},
	{IP(127, 0, 0, 1), "/", "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\ngizli"},
	{IP(192, 168, 1, 5), "/", "HTTP/1.1 302 Found\r\nLocation: http://10.0.2.2/\r\nContent-Length: 0\r\n\r\n"},
	{IP(192, 168, 1, 5), "/dis", "HTTP/1.1 302 Found\r\nLocation: http://kotu.test/sayi\r\nContent-Length: 0\r\n\r\n"},
};
static int sent;  // How often the words of a form came whole.
static struct { int used, udp, lies, waits;  u32 ip; u8 out[8192]; u64 n, at; } S[16];
static int lost, lie, inside_touched, step = 1000;

static i64 world(i64 n, u64 a, u64 b, u64 c, u64 d, u64 e)
{
	(void)d, (void)e;
	if (n == SYS_NET) {
		struct sz_net *s = (struct sz_net *)a;
		memset(s, 0, sizeof *s);
		s->up = 1, s->ip = IP(10, 0, 2, 15), s->dns = IP(10, 0, 2, 3);
		return 0;
	}
	if (n == SYS_TIME)
		return memset((void *)a, 0, sizeof(struct sz_time)), 0;
	if (n == SYS_INFO)
		return memset((void *)a, 0, sizeof(struct sz_info)), 0;
	CHECK(n == SYS_CONNECT);
	int f = 0;
	while (S[f].used)
		CHECK(++f < 16);
	memset(&S[f], 0, sizeof S[f]);
	S[f].used = 1, S[f].udp = a == NET_UDP, S[f].ip = (u32)b;
	CHECK(S[f].udp ? c == 53 : c == 80 || c == 443);
	if (!S[f].udp && is_private((u32)b))
		inside_touched++;
	return f + 100;
}

i64 write(int fd, const void *b, u64 n)
{
	int f = fd - 100;
	const u8 *q = b;
	CHECK(S[f].used && n < 1500);
	if (S[f].udp) {
		if (lost-- > 0)
			return (i64)n;
		char name[256];
		int k = 0;
		for (u64 i = 12; q[i]; i += q[i] + 1u)
			k += fmt(name + k, 256 - (u64)k, "%s%.*s", k ? "." : "", q[i], (const char *)q + i + 1);
		u8 *o = S[f].out;
		memcpy(o, q, n);
		o[2] |= 0x80, S[f].n = n;
		int i = 0;
		while (i < LEN(NAMES) && strcmp(NAMES[i].name, name))
			i++;
		if (i == LEN(NAMES)) {
			o[3] |= 3;
			return (i64)n;
		}
		// First another name for it, then the address.
		static const u8 other[] = {0xC0, 12, 0, 5, 0, 1, 0, 0, 0, 9, 0, 3, 1, 'x', 0};
		u8 rec[] = {1, 'x', 0, 0, 1, 0, 1, 0, 0, 0, 9, 0, 4, (u8)(NAMES[i].ip >> 24), (u8)(NAMES[i].ip >> 16), (u8)(NAMES[i].ip >> 8), (u8)NAMES[i].ip};
		o[7] = 2;
		memcpy(o + n, other, sizeof other), memcpy(o + n + sizeof other, rec, sizeof rec);
		S[f].n += sizeof other + sizeof rec;
		S[f].lies = lie;
		return (i64)n;
	}
	char path[1000];
	if (S[f].waits) {
		CHECK(n == 7 && !memcmp(q, "q=a+%26", 7));
		return sent++, S[f].waits = 0, (i64)n;
	}
	char head[1500];
	memcpy(head, q, n), head[n] = 0;
	int post = !memcmp(q, "POST ", 5);
	CHECK((post || !memcmp(q, "GET ", 4)) && !memcmp(q + n - 4, "\r\n\r\n", 4));
	CHECK(post == !!strstr(head, "\r\nContent-Length: 7\r\n") && post == !!strstr(head, "x-www-form-urlencoded"));
	S[f].waits = post, q += post;
	int k = 0;
	while (q[4 + k] != ' ')
		path[k] = (char)q[4 + k], k++;
	path[k] = 0;
	const char *answer = "HTTP/1.1 404 No\r\nContent-Length: 3\r\n\r\nyok";
	for (int i = 0; i < LEN(PAGES); i++)
		if (PAGES[i].ip == S[f].ip && !strcmp(PAGES[i].path, path))
			answer = PAGES[i].answer;
	S[f].n = strlen(answer);
	memcpy(S[f].out, answer, S[f].n);
	return (i64)n;
}
i64 read_wait(int fd, void *b, u64 n, int ms)
{
	int f = fd - 100;
	CHECK(S[f].used);
	if (S[f].udp) {
		if (S[f].lies-- > 0) {  // Somebody else answers first, and has to guess the number.
			memcpy(b, S[f].out, S[f].n);
			((u8 *)b)[0] ^= 1, ((u8 *)b)[S[f].n - 1] = 66;
			return (i64)S[f].n;
		}
		if (!S[f].n)
			return clock_us += (u64)ms * 1000, E_TIMEOUT;
	}
	u64 k = MIN(MIN(n, S[f].n - S[f].at), S[f].udp ? 9999 : (u64)step);
	memcpy(b, S[f].out + S[f].at, k);
	S[f].at += k;
	return (i64)k;
}
int close(int fd) { CHECK(S[fd - 100].used); return S[fd - 100].used = 0; }

// The secure connection of this world is the plain one.
struct tls { int fd; };
int tls_plain;
struct tls *tls_open(int fd, const char *h, u64 t, const u8 *r, u64 n, int *e)
{
	static struct tls s;
	(void)h, (void)t, (void)r, (void)n, (void)e;
	return s.fd = fd, &s;
}
i64 tls_read(struct tls *t, void *b, u64 n) { return read_wait(t->fd, b, n, 1000); }
i64 tls_write(struct tls *t, const void *b, u64 n) { return write(t->fd, b, n); }
void tls_close(struct tls *t) { (void)t; }

static void get(const char *url, const char *from, int want, const char *body)
{
	struct page p;
	int e = web_get(url, from, &p);
	if (e != want || (!e && strcmp((char *)p.body, body))) {
		printf("%s: %d, not %d: %s\n", url, e, want, e ? "" : (char *)p.body);
		abort();
	}
	if (!e)
		free(p.body);
	for (int i = 0; i < 16; i++)
		CHECK(!S[i].used);
}

static void give(const char *url, const char *from, int want, int times)
{
	struct page p;
	sent = 0;
	int e = web_send(url, from, "q=a+%26", 7, &p);
	CHECK(e == want && sent == times && (e || !strcmp((char *)p.body, "merhaba")));
	if (!e)
		free(p.body);
}

static void joins(void)
{
	static const char *const T[][3] = {
		{"https://a.b/x/y?z", "w", "https://a.b/x/w"}, {"https://a.b/x/y", "../w", "https://a.b/w"}, {"https://a.b/x/", "../../../w", "https://a.b/w"},
		{"https://a.b", "w", "https://a.b/w"}, {"https://a.b/x/y?q=1", "?z=2", "https://a.b/x/y?z=2"}, {"https://a.b/x", "//c.d/e", "https://c.d/e"},
		{"http://a.b:81/x", "/y/./z", "http://a.b:81/y/z"}, {"https://a.b/x", "HTTP://C.D", "http://c.d/"}, {"https://a.b/x/y", "", "https://a.b/x/y"},
		{"https://a.b/x", "ş", "https://a.b/%C5%9F"}, {"https://a.b/x", "a/b/..", "https://a.b/a/"}, {"https://a.b/x", "y#z", "https://a.b/y"},
		{"https://a.b/x", "c?u=http://d/", "https://a.b/c?u=http://d/"},
		{"https://a.b/x", "javascript:alert(1)", NULL}, {"https://a.b/x", "mailto:x@y.z", NULL}, {"https://a.b/x", "file:///x", NULL},
	};
	char o[URL_MAX];
	for (int i = 0; i < LEN(T); i++) {
		int e = url_join(T[i][0], T[i][1], o);
		if (T[i][2] ? e || strcmp(o, T[i][2]) : !e) {
			printf("%s and %s give %s\n", T[i][0], T[i][1], e ? "nothing" : o);
			abort();
		}
	}
	struct url u;
	CHECK(!url_ask("https://a.b/s?old=1#x", (const char *[]){"q", "h"}, (const char *[]){"van gölü&", "1"}, 2, o) && !strcmp(o, "https://a.b/s?q=van+g%C3%B6l%C3%BC%26&h=1"));
	CHECK(form_text((const char *[]){"a b", "c"}, (const char *[]){"1=2", ""}, 2, o, sizeof o) == 12 && !strcmp(o, "a+b=1%3D2&c="));
	CHECK(!url_ask("https://a.b/s?old", NULL, NULL, 0, o) && !strcmp(o, "https://a.b/s"));
	static char wide[URL_MAX];
	memset(wide, '%', URL_MAX - 1);
	CHECK(url_ask("https://a.b/", (const char *[]){"q"}, (const char *[]){wide}, 1, o));
	static const char *const bad[] = {"", "a", "https://", "http://a@b.c/", "a..b", ".a.b", "a.b:0", "a.b:70000", "a.b:8x", "ftp://a.b", "a.b\r\nX: y", "a b.c", "a.b\\c"};
	for (int i = 0; i < LEN(bad); i++)
		CHECK(url_parse(bad[i], &u));
	CHECK(!url_parse("a.b/x\r\nEvil: 1", &u) && !strcmp(u.path, "/x%0D%0AEvil:%201"));
	u32 ip;
	CHECK(ip_parse("10.0.2.2", &ip) && ip == IP(10, 0, 2, 2) && !ip_parse("1.2.3", &ip) && !ip_parse("1.2.3.256", &ip) && !ip_parse("1.2.3.4.5", &ip));
	CHECK(is_private(IP(172, 31, 0, 1)) && !is_private(IP(172, 32, 0, 1)) && is_private(IP(169, 254, 169, 254)) && !is_private(IP(8, 8, 8, 8)) && is_private(IP(0, 0, 0, 0)));
}

static void page(const char *in, const char *type, const char *want)
{
	struct doc d;
	html_read(&d, in, strlen(in), type);
	if (strcmp(d.text ? d.text : "", want)) {
		printf("%s\ngives\n%s\nand not\n%s\n", in, d.text, want);
		abort();
	}
	html_free(&d);
}

static void pages(void)
{
	page("<title>Ad</title><h1>Baş&#351;lık</h1><p>Bir  iki\n üç<br>dört</p><script>if (a < b) kötü()</script><ul><li>x<li>y</ul>son", "text/html",
	     "Başşlık\n\nBir iki üç\ndört\n\n• x\n• y\n\nson");
	page("a &lt;b&gt; &amp; c&nbsp;d &yok; 1 < 2 <!-- gizli <b> --> <b>e</b>", "", "a <b> & c d &yok; 1 < 2 e");
	struct doc m;
	const char *menu = "<ul><li>menu</ul><main><h1>Asil</h1>yazi</main>";
	html_read(&m, menu, strlen(menu), "");
	CHECK(!strncmp(m.text + m.start, "\n\nAsil", 6) || !strncmp(m.text + m.start, "Asil", 4));
	html_free(&m);
	page("38°38′0″ \xE2\x80\xB0 19 H₂O 10⁶ 5\xE2\x80\xAFkm", "", "38°38'0\" 0/00 19 H2O 10^6 5 km");
	page("<pre>a\n  b</pre>c", "", "a\n  b\n\nc");
	page("\xFE\xFD\xF0", "text/html; charset=ISO-8859-9", "şığ");
	page("a <b>\n  c", "text/plain", "a <b>\n  c");
	struct doc d;
	const char *in = "<TITLE>Bir &amp; iki</TITLE><a href='/x?a=1&amp;b=2'>git</a> <a href=y>ve</a> <a href=\"javascript:x\">yok</a>";
	html_read(&d, in, strlen(in), "");
	CHECK(!strcmp(d.title, "Bir & iki") && d.nlinks == 3 && !strcmp(d.links[1], "/x?a=1&b=2") && !strcmp(d.links[2], "y"));
	CHECK(d.nmarks >= 4 && d.marks[0].link == 1 && !strcmp(d.text, "git ve yok"));
	html_free(&d);
}

static void items(void)
{
	struct doc d;
	const char *in = "a<img src='/x.jpg' alt='göl' width=600 height=\"400\"><img src=dot.gif width=1 height=1><img src=i.png width=20 alt=i>"
			 "<form action='/s?x=1'><input type=HIDDEN name=h value=1><input name=q placeholder='Ara' value=su><input type=checkbox name=c checked><button>Git</button></form>"
			 "<form method=post><input name=p><input type=checkbox name=news checked><button name=go value=1>x</button></form><form method=post enctype=multipart/form-data><input name=u></form>"
			 "<form method=post><input name=u><input type=password name=v></form><form><input name=w><select name=x><option>1</select></form><p>b<img src=y.png>";
	html_items = 1;
	html_read(&d, in, strlen(in), "");
	CHECK(!strcmp(d.text, "a\ngöl\n[i]\n\nAra\n\n\xC2\xA0\n\n\xC2\xA0\n\n\xC2\xA0\n\nb\n\xC2\xA0"));
	CHECK(d.npics == 2 && !strcmp(d.pics[0].src, "/x.jpg") && d.pics[0].w == 600 && d.pics[0].h == 400 && !d.pics[1].w);
	CHECK(d.nforms == 4 && !strcmp(d.forms[0].to, "/s?x=1") && !d.forms[0].post && !d.forms[0].lacks && d.forms[1].post && !d.forms[1].lacks &&
	      d.forms[2].post && d.forms[2].lacks && !d.forms[3].post && d.forms[3].lacks && d.nctls == 8 && !strcmp(d.ctls[5].name, "go") && d.ctls[0].kind == CTL_HIDDEN && d.ctls[1].kind == CTL_TEXT && !strcmp(d.ctls[1].value, "su") &&
	      d.ctls[2].kind == CTL_HIDDEN && !strcmp(d.ctls[2].value, "on") && d.ctls[3].kind == CTL_SEND);
	int seen = 0;
	for (int i = 0; i < d.nmarks; i++)
		seen += d.marks[i].item == 1 ? !memcmp(d.text + d.marks[i].at, "göl\n", 5) : d.marks[i].item == -2 ? !memcmp(d.text + d.marks[i].at, "Ara\n", 4) : 0;
	CHECK(seen == 2);
	html_free(&d);
	html_items = 0;
	page("a<img src=x alt=y>b<form><input name=q placeholder=z></form>", "", "a[y] b");
}

static void rubbish(void)
{
	static const char *const bits[] = {"<", ">", "</", "<a href=", "'", "\"", "&", "&#", "&#x41;", ";", "<!--", "-->", "<pre>", "</pre>", "<title>", "<li>", "<h1>", "</h1>",
		"<script>", "</script>", "<td>", " ", "\n", "a", "ş", "\xFF", "=", "/", "<br>", "http://", "..", "?", "#", ":", "HTTP/1.1 200 OK\r\n", "\r\n", "\r\n\r\n",
		"Content-Length: ", "7", "Transfer-Encoding: chunked\r\n", "0\r\n\r\n", "fffffff", "3\r\nabc\r\n", "99999999999999999999", "Location: ", "Content-Type: ",
		"<img src=a.png ", "alt=x ", "width=", "<form ", "action=/s ", "method=post ", "</form>", "<input ", "name=q ", "type=hidden ", "value=1 ", "<button>", "</button>"};
	for (int i = 0; i < 60000; i++) {
		char t[2000];
		int n = 0;
		if (rnd(2))
			n = fmt(t, sizeof t, "HTTP/1.1 200 OK\r\n");
		for (u32 k = rnd(40); k--;) {
			const char *s = bits[rnd(LEN(bits))];
			u64 l = strlen(s);
			memcpy(t + n, s, l), n += (int)l;
			if (!rnd(20))
				t[n++] = (char)rnd(256);
		}
		// An exact copy, so that a look past the end is seen.
		u8 *b = malloc((u64)n + 1), *c = malloc((u64)n + 1);
		memcpy(b, t, (u64)n), b[n] = 0, memcpy(c, b, (u64)n + 1);
		struct doc d;
		html_items = (int)rnd(2);
		html_read(&d, (char *)b, (u64)n, rnd(4) ? "text/html" : rnd(2) ? "text/plain" : "charset=windows-1254");
		for (int k = 0; k < d.nmarks; k++)
			CHECK(d.marks[k].at <= d.n && d.marks[k].link < MAX(d.nlinks, 1) && d.marks[k].item <= d.npics && -d.marks[k].item <= d.nctls && (!k || d.marks[k].at >= d.marks[k - 1].at));
		CHECK(!d.text || strlen(d.text) == (u64)d.n);
		html_free(&d);
		struct http h = {0};
		if (http_read(&h, c, (u64)n, (int)rnd(2)) == 1)
			CHECK(http_body(&h, c, (u64)n) <= n);
		char o[URL_MAX];
		struct url u;
		if (strlen((char *)b) == (u64)n && !url_join("https://a.b/c/d?e", (char *)b, o))
			CHECK(!url_parse(o, &u) && !strchr(o, ' ') && !strchr(o, '\n'));
		free(c), free(b);
		u8 q[400], r[400];
		int k = dns_ask(q, 7, "iyi.test");
		memcpy(r, q, (u64)k);
		r[2] |= 0x80, r[7] = (u8)rnd(6);
		int l = k + (int)rnd(80);
		for (int j = k; j < l; j++)
			r[j] = rnd(3) ? (u8)rnd(6) : (u8)rnd(256);
		u8 *x = malloc((u64)l);
		memcpy(x, r, (u64)l);
		u32 ip;
		dns_read(x, (u64)l, 7, "iyi.test", &ip);
		free(x);
	}
}

int main(void)
{
	joins();
	pages(), items();
	for (step = 1; step < 2000; step = step * 3 + 1) {
		get("http://iyi.test", NULL, 0, "merhaba");
		get("iyi.test/parca", NULL, 0, "merhaba");
		get("http://iyi.test/sonsuz", NULL, 0, "merhaba");
		get("http://iyi.test/git", NULL, 0, "merhaba");
		get("http://iyi.test/yok", NULL, 0, "yok");
		get("http://iyi.test/yarim", NULL, E_RESET, "");
		get("http://iyi.test/yarimparca", NULL, E_RESET, "");
		get("http://iyi.test/iki", NULL, E_ANSWER, "");
		get("http://iyi.test/sikisik", NULL, E_ANSWER, "");
		get("https://iyi.test/dusur", NULL, E_TLS, "");
		give("http://iyi.test/", "http://iyi.test/", 0, 1);
		give("https://iyi.test/sonra", NULL, 0, 1);      // The answer is elsewhere, and is only fetched.
		give("https://iyi.test/yine", NULL, 0, 2);       // The same server wants it at another place.
		give("http://iyi.test/baskasina", NULL, E_PERM, 1);  // Nobody else gets it.
		give("https://iyi.test/dusur", NULL, E_TLS, 1);
	}
	get("http://kotu.test/dongu", NULL, E_ANSWER, "");
	get("http://hicyok.test/", NULL, E_NOHOST, "");
	get("http://kotu.test/dosya", NULL, E_INVAL, "");
	lost = 2;
	get("http://iyi.test", NULL, 0, "merhaba");
	lost = 9;
	get("http://iyi.test", NULL, E_TIMEOUT, "");
	lost = 0, lie = 3;
	get("http://iyi.test", NULL, 0, "merhaba");
	lie = 0;
	// A page of the internet leads nobody into the home, however it is said.
	CHECK(!inside_touched);
	get("http://kotu.test/sayi", NULL, E_PERM, "");
	get("http://kotu.test/ad", NULL, E_PERM, "");
	get("http://10.0.2.2/", "http://iyi.test/", E_PERM, "");
	get("http://icerisi.test/", "http://iyi.test/", E_PERM, "");
	give("http://10.0.2.2/", "http://iyi.test/", E_PERM, 0);
	CHECK(!inside_touched);
	// A person may go there, and pages there may lead on.
	get("http://10.0.2.2/", NULL, 0, "gizli");
	get("http://ev.test/", NULL, 0, "gizli");
	get("http://10.0.2.2/", "http://ev.test/", 0, "gizli");
	inside_touched = 0;
	get("http://ev.test/dis", NULL, E_PERM, "");
	CHECK(inside_touched == 1);
	rubbish();
	puts("web: ok");
	return 0;
}
