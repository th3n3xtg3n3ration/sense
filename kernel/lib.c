// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "kernel.h"

void *memcpy(void *d, const void *s, unsigned long n)
{
	u8 *a = d;
	const u8 *b = s;
	for (; n >= 8; n -= 8, a += 8, b += 8)
		*(u64 *)a = *(const u64 *)b;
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

unsigned long strlen(const char *s)
{
	unsigned long n = 0;
	while (s[n])
		n++;
	return n;
}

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

unsigned long strlcpy(char *d, const char *s, unsigned long n)
{
	unsigned long i = 0;
	for (; i + 1 < n && s[i]; i++)
		d[i] = s[i];
	d[i] = 0;
	return strlen(s);
}

static void putn(u64 v, unsigned base, int width, char pad)
{
	char b[24];
	int n = 0;
	do
		b[n++] = "0123456789abcdef"[v % base];
	while (v /= base);
	while (n < width)
		b[n++] = pad;
	while (n)
		uart_putc(b[--n]);
}

// Knows %s %d %u %x %c and %p, with a width. Every number is 64 bits for %l.
static void vprint(const char *f, va_list ap)
{
	for (; *f; f++) {
		if (*f != '%') {
			uart_putc(*f);
			continue;
		}
		int width = 0, lng = 0;
		char pad = ' ';
		if (*++f == '0')
			pad = '0';
		while (*f >= '0' && *f <= '9')
			width = width * 10 + *f++ - '0';
		while (*f == 'l')
			lng = 1, f++;
		if (*f == 's') {
			const char *s = __builtin_va_arg(ap, const char *);
			while (*s)
				uart_putc(*s++);
		} else if (*f == 'c') {
			uart_putc((char)__builtin_va_arg(ap, int));
		} else if (*f == 'd') {
			i64 v = lng ? __builtin_va_arg(ap, i64) : __builtin_va_arg(ap, int);
			if (v < 0)
				uart_putc('-'), v = -v;
			putn((u64)v, 10, width, pad);
		} else if (*f == 'u' || *f == 'x') {
			u64 v = lng ? __builtin_va_arg(ap, u64) : __builtin_va_arg(ap, u32);
			putn(v, *f == 'u' ? 10 : 16, width, pad);
		} else if (*f == 'p') {
			putn(__builtin_va_arg(ap, u64), 16, 16, '0');
		} else {
			uart_putc(*f);
		}
	}
}

void kprintf(const char *f, ...)
{
	va_list ap;
	__builtin_va_start(ap, f);
	vprint(f, ap);
	__builtin_va_end(ap);
}

void panic(const char *f, ...)
{
	va_list ap;
	__builtin_va_start(ap, f);
	kprintf("\nKERNEL PANIC: ");
	vprint(f, ap);
	kprintf("\n");
	__builtin_va_end(ap);
	if (next_on_trial())  // The kernel before is still there, and it starts again.
		power(POWER_REBOOT);
	for (;;)
		asm volatile("wfi");
}
