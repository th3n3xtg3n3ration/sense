// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "sense.h"

void *memcpy(void *d, const void *s, unsigned long n)
{
	u8 *a = d;
	const u8 *b = s;
	for (; n >= 32; n -= 32, a += 32, b += 32)
		asm volatile("ldp q0, q1, [%1]; stp q0, q1, [%0]" : : "r"(a), "r"(b) : "v0", "v1", "memory");
	while (n--)
		*a++ = *b++;
	return d;
}

void *memmove(void *d, const void *s, unsigned long n)
{
	u8 *a = d;
	const u8 *b = s;
	if (a <= b || a >= b + n)
		return memcpy(d, s, n);
	while (n--)
		a[n] = b[n];
	return d;
}

void *memset(void *d, int c, unsigned long n)
{
	u8 *a = d;
	u64 v = (u8)c * 0x0101010101010101ull;
	for (; n >= 8; n -= 8, a += 8)
		*(u64 *)a = v;
	while (n--)
		*a++ = (u8)c;
	return d;
}

int memcmp(const void *a, const void *b, unsigned long n)
{
	const u8 *x = a, *y = b;
	for (; n--; x++, y++)
		if (*x != *y)
			return *x - *y;
	return 0;
}

unsigned long strlen(const char *s) { unsigned long n = 0; while (s[n]) n++; return n; }

int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (u8)*a - (u8)*b;
}

int strncmp(const char *a, const char *b, unsigned long n)
{
	for (; n; n--, a++, b++)
		if (*a != *b || !*a)
			return (u8)*a - (u8)*b;
	return 0;
}

char *strstr(const char *a, const char *b)
{
	unsigned long n = strlen(b);
	for (; *a; a++)
		if (!strncmp(a, b, n))
			return (char *)a;
	return n ? NULL : (char *)a;
}

char *strchr(const char *s, int c)
{
	for (; *s; s++)
		if (*s == (char)c)
			return (char *)s;
	return NULL;
}

unsigned long strlcpy(char *d, const char *s, unsigned long n)
{
	unsigned long i = 0;
	for (; i + 1 < n && s[i]; i++)
		d[i] = s[i];
	d[i] = 0;
	return strlen(s);
}

// Memory is cut into pieces whose sizes are powers of two. A piece that is
// freed waits in a list for the next request of its size.
struct piece { u64 class; struct piece *next; };
static struct piece *lists[40];
static u8 *pool;
static u64 pool_left;

void *malloc(u64 n)
{
	u64 c = 5;
	while ((1ull << c) < n + sizeof(struct piece))
		c++;
	struct piece *p = lists[c];
	if (p) {
		lists[c] = p->next;
	} else if (c >= 18) {
		i64 r = SYS(SYS_MEM, 1ull << c);
		if (r < 0)
			return NULL;
		p = (struct piece *)r;
	} else {
		if (pool_left < 1ull << c) {
			i64 r = SYS(SYS_MEM, 1 << 18);
			if (r < 0)
				return NULL;
			pool = (u8 *)r, pool_left = 1 << 18;
		}
		p = (struct piece *)pool;
		pool += 1ull << c, pool_left -= 1ull << c;
	}
	p->class = c;
	memset(p + 1, 0, n);
	return p + 1;
}

void free(void *v)
{
	if (!v)
		return;
	struct piece *p = (struct piece *)v - 1;
	p->next = lists[p->class];
	lists[p->class] = p;
}

void *realloc(void *v, u64 n)
{
	if (!v)
		return malloc(n);
	struct piece *p = (struct piece *)v - 1;
	u64 have = (1ull << p->class) - sizeof *p;
	if (n <= have)
		return v;
	void *b = malloc(n);
	if (b) {
		memcpy(b, v, have);
		free(v);
	}
	return b;
}

static int vfmt(char *out, u64 size, const char *f, __builtin_va_list ap)
{
	u64 n = 0;
#define PUT(c) do { char c_ = (c); if (n + 1 < size) out[n] = c_; n++; } while (0)
	for (; *f; f++) {
		if (*f != '%') {
			PUT(*f);
			continue;
		}
		int width = 0, lng = 0, left = 0;
		char pad = ' ';
		if (*++f == '-')
			left = 1, f++;
		if (*f == '0')
			pad = '0';
		while (*f >= '0' && *f <= '9')
			width = width * 10 + *f++ - '0';
		if (*f == 'l')
			lng = 1, f++;
		if (*f == 's') {
			const char *s = __builtin_va_arg(ap, const char *), *c = s;
			int chars = 0;
			while (utf8_next(&c))
				chars++;
			for (int i = chars; !left && i < width; i++)
				PUT(' ');
			while (*s)
				PUT(*s++);
			for (int i = chars; left && i < width; i++)
				PUT(' ');
		} else if (*f == 'c') {
			PUT((char)__builtin_va_arg(ap, int));
		} else if (*f == 'd' || *f == 'u' || *f == 'x') {
			u64 v = lng ? __builtin_va_arg(ap, u64) : *f == 'd' ? (u64)(i64)__builtin_va_arg(ap, int)
									    : __builtin_va_arg(ap, u32);
			int neg = *f == 'd' && (i64)v < 0, k = 0;
			char b[24];
			if (neg)
				v = -v;
			do
				b[k++] = "0123456789abcdef"[v % (*f == 'x' ? 16 : 10)];
			while (v /= *f == 'x' ? 16 : 10);
			if (neg && pad == '0')
				PUT('-');
			else if (neg)
				b[k++] = '-';
			int len = k;
			for (; !left && len < width; len++)
				PUT(pad);
			while (k)
				PUT(b[--k]);
			for (; left && len < width; len++)
				PUT(' ');
		} else {
			PUT(*f);
		}
	}
	if (size)
		out[MIN(n, size - 1)] = 0;
	return (int)n;
}

int fmt(char *out, u64 size, const char *f, ...)
{
	__builtin_va_list ap;
	__builtin_va_start(ap, f);
	int n = vfmt(out, size, f, ap);
	__builtin_va_end(ap);
	return n;
}

static void vprint(int fd, const char *f, __builtin_va_list ap)
{
	char b[1024];
	int n = vfmt(b, sizeof b, f, ap);
	write(fd, b, (u64)MIN(n, (int)sizeof b - 1));
}

void print(const char *f, ...) { __builtin_va_list ap; __builtin_va_start(ap, f); vprint(1, f, ap); __builtin_va_end(ap); }
void eprint(const char *f, ...) { __builtin_va_list ap; __builtin_va_start(ap, f); vprint(2, f, ap); __builtin_va_end(ap); }

void exit(int code) { SYS(SYS_EXIT, code); __builtin_unreachable(); }
int open(const char *path, int flags) { return (int)SYS(SYS_OPEN, path, flags); }
int close(int fd) { return (int)SYS(SYS_CLOSE, fd); }
i64 read(int fd, void *b, u64 n) { return SYS(SYS_READ, fd, b, n); }
i64 write(int fd, const void *b, u64 n) { return SYS(SYS_WRITE, fd, b, n); }
int stat(const char *path, struct sz_stat *st) { return (int)SYS(SYS_STAT, path, st); }
void sleep_ms(u64 ms) { SYS(SYS_SLEEP, ms); }
u64 now_us(void) { struct sz_time t; SYS(SYS_TIME, &t); return t.mono_us; }

i64 read_wait(int fd, void *b, u64 n, int ms)
{
	i64 k = SYS(SYS_POLL, fd, ms);
	return k > 0 ? read(fd, b, n) : k == E_PIPE ? 0 : k ? k : E_TIMEOUT;
}

int random_bytes(void *b, u64 n) { return (int)SYS(SYS_RANDOM, b, n); }

char *read_file(const char *path, u64 *size)
{
	int fd = open(path, O_READ);
	if (fd < 0)
		return NULL;
	u64 n = (u64)SYS(SYS_POLL, fd);
	char *b = malloc(n + 1);
	if (b && read(fd, b, n) == (i64)n)
		b[n] = 0;
	if (size)
		*size = n;
	close(fd);
	return b;
}

int write_file(const char *path, const void *data, u64 size)
{
	int fd = open(path, O_WRITE);
	if (fd < 0)
		return fd;
	i64 r = write(fd, data, size);
	int c = close(fd);
	return r < 0 ? (int)r : c;
}

int spawn(const char *path, const char *const *argv, const int fds[3], int flags)
{
	char b[1024];
	u64 n = 0;
	for (; *argv; argv++) {
		u64 l = strlen(*argv) + 1;
		if (n + l > sizeof b)
			return E_INVAL;
		memcpy(b + n, *argv, l);
		n += l;
	}
	return (int)SYS(SYS_SPAWN, path, b, n, fds, flags);
}

const char *error_text(i64 e)
{
	static const char *const t[] = {"", N("geçersiz istek"), N("böyle bir şey yok"), N("bellek yetmedi"), N("diskte yer kalmadı"),
		N("geçersiz adres"), N("açık dosya değil"), N("zaten var"), N("izin yok"), N("disk hatası"), N("sistem dolu"),
		N("bu bir klasör"), N("bu bir klasör değil"), N("klasör boş değil"), N("bu bir program değil"), N("durduruldu"),
		N("karşı taraf kapandı"), N("bilinmeyen çağrı"), N("ağ bağlantısı yok"), N("karşı taraf bağlantıyı kabul etmedi"),
		N("cevap gelmedi"), N("bağlantı koptu"), N("güvenli bağlantı kurulamadı"), N("sitenin kimliği doğrulanamadı"),
		N("böyle bir adres yok"), N("gelen cevap anlaşılmadı")};
	return e < 0 && -e < LEN(t) ? L(t[-e]) : L("bilinmeyen hata");
}

const char *const MONTHS[12] = {N("Ocak"), N("Şubat"), N("Mart"), N("Nisan"), N("Mayıs"), N("Haziran"), N("Temmuz"), N("Ağustos"), N("Eylül"),
				N("Ekim"), N("Kasım"), N("Aralık")};
const char *const DAYS[7] = {N("Pazar"), N("Pazartesi"), N("Salı"), N("Çarşamba"), N("Perşembe"), N("Cuma"), N("Cumartesi")};

// Turkey keeps UTC+3 all year.
struct date date_of(u64 t)
{
	t += 3 * 3600;
	i64 days = (i64)(t / 86400), s = (i64)(t % 86400);
	i64 z = days + 719468, era = z / 146097, doe = z - era * 146097;
	i64 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	i64 mp = (5 * doy + 2) / 153, m = mp < 10 ? mp + 3 : mp - 9;
	return (struct date){(int)(yoe + era * 400 + (m <= 2)), (int)m, (int)(doy - (153 * mp + 2) / 5 + 1),
			     (int)(s / 3600), (int)(s / 60 % 60), (int)(s % 60), (int)((days + 4) % 7)};
}

struct date today(void) { struct sz_time t; SYS(SYS_TIME, &t); return date_of(t.unix_s); }

void size_text(char *out, u64 n, u64 b)
{
	if (b < 1024)
		fmt(out, n, L("%lu bayt"), b);
	else if (b < 1 << 20)
		fmt(out, n, "%lu KB", (b + 512) >> 10);
	else
		fmt(out, n, "%lu%c%lu MB", b >> 20, lang_get() ? '.' : ',', (b & 0xFFFFF) * 10 >> 20);
}

int utf8_next(const char **s)
{
	const u8 *p = (const u8 *)*s;
	if (!*p)
		return 0;
	int n = *p < 0x80 ? 0 : *p >= 0xF0 ? 3 : *p >= 0xE0 ? 2 : *p >= 0xC0 ? 1 : -1;
	int c = n < 0 ? 0xFFFD : n == 0 ? *p : *p & (0x3F >> n);
	p++;
	for (; n > 0; n--, p++) {
		if ((*p & 0xC0) != 0x80) {
			c = 0xFFFD;
			break;
		}
		c = c << 6 | (*p & 0x3F);
	}
	*s = (const char *)p;
	return c ? c : 0xFFFD;
}

int utf8_put(char *o, u32 c)
{
	if (c < 0x80)
		return o[0] = (char)c, 1;
	if (c < 0x800)
		return o[0] = (char)(0xC0 | c >> 6), o[1] = (char)(0x80 | (c & 63)), 2;
	o[0] = (char)(0xE0 | c >> 12), o[1] = (char)(0x80 | (c >> 6 & 63)), o[2] = (char)(0x80 | (c & 63));
	return 3;
}

int utf8_back(const char *s, int at)
{
	if (at > 0)
		at--;
	while (at > 0 && (s[at] & 0xC0) == 0x80)
		at--;
	return at;
}

int utf8_forward(const char *s, int at)
{
	if (s[at])
		at++;
	while ((s[at] & 0xC0) == 0x80)
		at++;
	return at;
}

struct parser { const char *s; int bad, depth; };

static void skip(struct parser *p) { while (*p->s == ' ') p->s++; }
static double sum(struct parser *p);

static double atom(struct parser *p)
{
	double v = 0;
	skip(p);
	if (++p->depth > 64)
		p->bad = 1;
	if (p->bad) {
	} else if (*p->s == '-') {
		p->s++;
		v = -atom(p);
	} else if (*p->s == '(') {
		p->s++;
		v = sum(p);
		skip(p);
		if (*p->s++ != ')')
			p->bad = 1;
	} else if ((*p->s >= '0' && *p->s <= '9') || *p->s == ',' || *p->s == '.') {
		double scale = 0;
		int digits = 0;
		for (;; p->s++) {
			if (*p->s >= '0' && *p->s <= '9') {
				digits++;
				if (scale == 0)
					v = v * 10 + (*p->s - '0');
				else
					v += (*p->s - '0') * scale, scale /= 10;
			} else if ((*p->s == ',' || *p->s == '.') && scale == 0) {
				scale = 0.1;
			} else {
				break;
			}
		}
		if (!digits)
			p->bad = 1;
	} else {
		p->bad = 1;
	}
	skip(p);
	if (!p->bad && *p->s == '%')
		p->s++, v /= 100;
	p->depth--;
	return v;
}

static int eat(struct parser *p, const char *t)
{
	skip(p);
	u64 n = strlen(t);
	if (strncmp(p->s, t, n))
		return 0;
	p->s += n;
	return 1;
}

static double product(struct parser *p)
{
	double v = atom(p);
	while (!p->bad) {
		if (eat(p, "*") || eat(p, "×")) {
			v *= atom(p);
		} else if (eat(p, "/") || eat(p, "÷")) {
			double d = atom(p);
			if (d == 0)
				p->bad = 1;
			else
				v /= d;
		} else {
			break;
		}
	}
	return v;
}

static double sum(struct parser *p)
{
	double v = product(p);
	while (!p->bad) {
		if (eat(p, "+"))
			v += product(p);
		else if (eat(p, "-"))
			v -= product(p);
		else
			break;
	}
	return v;
}

int calc(const char *s, double *out)
{
	struct parser p = {s, 0, 0};
	*out = sum(&p);
	skip(&p);
	return !p.bad && !*p.s;
}

void number_text(char *out, u64 n, double v)
{
	const char *sign = v < 0 ? "-" : "";
	if (v < 0)
		v = -v;
	if (!(v < 1e15)) {
		fmt(out, n, L("çok büyük"));
		return;
	}
	u64 whole = (u64)v, part = (u64)((v - (double)whole) * 1e8 + 0.5);
	if (part >= 100000000)
		whole++, part -= 100000000;
	int digits = 8;
	while (digits && part % 10 == 0)
		part /= 10, digits--;
	if (!whole && !part)
		sign = "";
	int k = fmt(out, n, "%s%lu", sign, whole);
	if (part && (u64)k + 12 < n) {
		char f[8];
		fmt(f, sizeof f, "%c%%0%dlu", lang_get() ? '.' : ',', digits);
		fmt(out + k, n - (u64)k, f, part);
	}
}
