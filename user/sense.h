// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The library that every program uses.
#pragma once
#include "../include/abi.h"

#define NULL ((void *)0)
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define LEN(a) ((int)(sizeof(a) / sizeof(a)[0]))

static inline i64 sys5(i64 n, u64 a, u64 b, u64 c, u64 d, u64 e)
{
	register u64 x0 asm("x0") = a, x1 asm("x1") = b, x2 asm("x2") = c, x3 asm("x3") = d, x4 asm("x4") = e;
	register i64 x8 asm("x8") = n;
	asm volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x8) : "memory");
	return (i64)x0;
}
#define SYS(n, ...) SYS_(n, ##__VA_ARGS__, 0, 0, 0, 0, 0)
#define SYS_(n, a, b, c, d, e, ...) sys5(n, (u64)(a), (u64)(b), (u64)(c), (u64)(d), (u64)(e))

void *memcpy(void *d, const void *s, unsigned long n);
void *memmove(void *d, const void *s, unsigned long n);
void *memset(void *d, int c, unsigned long n);
int memcmp(const void *a, const void *b, unsigned long n);
unsigned long strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, unsigned long n);
char *strstr(const char *a, const char *b);
char *strchr(const char *s, int c);
unsigned long strlcpy(char *d, const char *s, unsigned long n);

void *malloc(u64 n);
void *realloc(void *p, u64 n);
void free(void *p);

// Formats %s %c %d %u %x with a width, and %ld and %lu for 64 bits.
int fmt(char *out, u64 size, const char *f, ...);
void print(const char *f, ...);
void eprint(const char *f, ...);
void exit(int code) __attribute__((noreturn));

int open(const char *path, int flags);
int close(int fd);
i64 read(int fd, void *b, u64 n);
i64 write(int fd, const void *b, u64 n);
i64 read_wait(int fd, void *b, u64 n, int ms);  // As read, but gives up after a time.
int random_bytes(void *b, u64 n);
char *read_file(const char *path, u64 *size);  // Ends with a zero. The caller frees it.
int write_file(const char *path, const void *data, u64 size);
int stat(const char *path, struct sz_stat *st);
int spawn(const char *path, const char *const *argv, const int fds[3], int flags);
int layer_print(int layer);
// What an entry of the trail says: the file or the address, which has PATH_MAX of room, and the whole of it in words.
void trail_words(const struct sz_trace *t, char *where, char *what, int max);
// The limits that the person has set. limit_line changes one from words such as "net no", "net example.com", "documents yes",
// "memory 50" or "all yes"; false if it makes no sense. limit_words says what is taken away, or gives an empty text.
int limit_of_program(const char *name, struct sz_limit *out);
int limit_line(struct sz_limit *l, const char *what, const char *how);
void limit_words(const struct sz_limit *l, char *out, int max);
// An installed program by its name, and what one wants, in words.
int installed_program(const char *name, struct sz_install *out);
void install_words(const struct sz_install *in, char *out, int max);
void because(const char *sentence);  // What this program does from now on comes from this sentence, or from none.
const char *error_text(i64 e);
void rights_text(char *out, u64 n, u32 rights);  // In words.
void sleep_ms(u64 ms);
u64 now_us(void);

struct date { int year, month, day, hour, minute, second, weekday; };
struct date date_of(u64 unix_s);
struct date today(void);
extern const char *const MONTHS[12], *const DAYS[7];
void size_text(char *out, u64 n, u64 bytes);

int utf8_next(const char **s);             // Zero at the end.
int utf8_put(char *out, u32 cp);           // The number of bytes written.
int utf8_back(const char *s, int at);      // Where the character before `at` starts.
int utf8_forward(const char *s, int at);

// Works out an expression such as "12 * (3 + 4)". False when it is not one.
int calc(const char *s, double *out);
void number_text(char *out, u64 n, double v);

// Every text on the screen goes through L, which gives it in the language that
// the person chose. The Turkish text is the key to the others (see en.h).
const char *L(const char *turkish);
#define N(turkish) turkish  // Marks a text that goes through L later.
int lang_get(void);  // 0 is Turkish, 1 is English.
void lang_set(int lang);
const char *fault_text(u32 sub);  // What kind of fault a program had, as a sentence part.

const char *opener(const char *path);  // The program that shows a file of this name.

struct settings { int lang, dark, us_keys, wall, suggest, sound; };  // The sound goes from 0 to SOUND_STEPS.
struct settings settings_load(void);
int settings_save(struct settings s);
u64 settings_version(void);  // Changes whenever the settings are saved.

int reminder_add(u64 when, const char *text);
int reminder_due(u64 now, char *text, u64 n, u64 *next);
u64 reminders_version(void);
