// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The compiler for parts of the kernel. The language is C with whole numbers only:
// int, static int, if, else, while, for, return, and the usual operators. There are three
// functions that the kernel calls, order(), slice() and pace(), and there is no pointer, no
// array and no other call than is("name").
#include "cpart.h"
#define N(t) t
#define LEN(a) (int)(sizeof(a) / sizeof *(a))
#define WORD 32

struct var { char name[WORD]; int kind; u32 at; };
enum { V_LOCAL, V_KEEP, V_IN };
struct build {
	const char *s, *wrong;
	int line, tline, depth;
	int tok;  // The character of a sign, or one of T_*.
	char word[WORD];
	i64 num;
	struct sz_part *o;
	struct var v[PART_LOCALS + PART_KEEP + PI_COUNT];
	int nv, locals, keeps;
};
enum { T_END = 256, T_WORD, T_NUM, T_STR, T_EQ, T_NE, T_LE, T_GE, T_AND, T_OR, T_ADDSET, T_SUBSET, T_MULSET, T_DIVSET, T_INC, T_DEC };

static const char *const INPUTS[PI_COUNT] = {"front", "woke", "waited", "memory", "ran", "threads", "now", "moved", "busy"};

static int same(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

static void copy(char *d, const char *s)
{
	int i = 0;
	for (; s[i] && i < WORD - 1; i++)
		d[i] = s[i];
	d[i] = 0;
}

static void fail(struct build *b, const char *why)
{
	if (!b->wrong)
		b->wrong = why, b->line = b->tline;
	b->tok = T_END;
}

static int letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static int digit(char c) { return c >= '0' && c <= '9'; }

static void next(struct build *b)
{
	static const struct { char a, b; int t; } TWO[] = {{'=', '=', T_EQ}, {'!', '=', T_NE}, {'<', '=', T_LE}, {'>', '=', T_GE}, {'&', '&', T_AND}, {'|', '|', T_OR},
		{'+', '=', T_ADDSET}, {'-', '=', T_SUBSET}, {'*', '=', T_MULSET}, {'/', '=', T_DIVSET}, {'+', '+', T_INC}, {'-', '-', T_DEC}};
	const char *s = b->s;
	if (b->wrong)
		return;
	for (;; s++) {
		if (*s == '\n')
			b->tline++;
		else if (*s == '/' && s[1] == '/') {
			while (s[1] && s[1] != '\n')
				s++;
		} else if (*s == '/' && s[1] == '*') {
			for (s += 2; *s && !(*s == '*' && s[1] == '/'); s++)
				b->tline += *s == '\n';
			if (!*s)
				break;
			s++;
		} else if (*s != ' ' && *s != '\t' && *s != '\r')
			break;
	}
	b->tok = *s ? (u8)*s : T_END;
	if (letter(*s)) {
		int n = 0;
		for (; letter(*s) || digit(*s); s++)
			if (n < WORD - 1)
				b->word[n++] = *s;
		b->word[n] = 0, b->tok = T_WORD;
	} else if (digit(*s)) {
		for (b->num = 0; digit(*s); s++)
			if (b->num < 1 << 24)
				b->num = b->num * 10 + *s - '0';
		b->tok = T_NUM;
		if (b->num >= 1 << 23)
			fail(b, N("sayı çok büyük"));
	} else if (*s == '"') {
		int n = 0;
		for (s++; *s && *s != '"' && *s != '\n'; s++)
			if (n < WORD - 1)
				b->word[n++] = *s;
		b->word[n] = 0;
		if (*s == '"')
			s++, b->tok = T_STR;
		else
			fail(b, N("tırnak kapanmamış"));
	} else if (*s) {
		int two = 0;
		for (int i = 0; i < LEN(TWO); i++)
			if (*s == TWO[i].a && s[1] == TWO[i].b)
				b->tok = TWO[i].t, two = 1;
		s += 1 + two;
	}
	b->s = s;
}

static int is_word(struct build *b, const char *w) { return b->tok == T_WORD && same(b->word, w); }
static int take(struct build *b, int t) { return b->tok == t ? next(b), 1 : 0; }
static int take_word(struct build *b, const char *w) { return is_word(b, w) ? next(b), 1 : 0; }
static void need(struct build *b, int t, const char *why)
{
	if (!take(b, t))
		fail(b, why);
}

static u32 emit(struct build *b, u32 op, i64 x)
{
	if (b->o->n == PART_CODE) {
		fail(b, N("çok uzun"));
		return 0;
	}
	b->o->code[b->o->n] = op | (u32)x << 8;
	return b->o->n++;
}
static void land(struct build *b, u32 at) { b->o->code[at] = (b->o->code[at] & 0xFF) | b->o->n << 8; }

static struct var *find(struct build *b, const char *name)
{
	for (int i = b->nv; i-- > 0;)
		if (same(b->v[i].name, name))
			return &b->v[i];
	return (struct var *)0;
}

static int deeper(struct build *b)
{
	if (++b->depth > 40)
		fail(b, N("çok iç içe"));
	return !b->wrong;
}

static void expr(struct build *b);

static void value(struct build *b)
{
	if (!deeper(b)) {
		b->depth--;
		return;
	}
	if (b->tok == T_NUM) {
		emit(b, P_NUM, b->num), next(b);
	} else if (take(b, '(')) {
		if (take_word(b, "int"))  // "(int)x" is x.
			need(b, ')', N("burada ) olmalı")), value(b);
		else
			expr(b), need(b, ')', N("burada ) olmalı"));
	} else if (take(b, '-')) {
		emit(b, P_NUM, 0), value(b), emit(b, P_SUB, 0);
	} else if (take(b, '!')) {
		value(b), emit(b, P_NOT, 0);
	} else if (take_word(b, "is")) {
		need(b, '(', N("burada ( olmalı"));
		if (b->tok != T_STR)
			fail(b, N("is içine tırnaklı bir program adı yazılır"));
		else if (b->o->names == PART_NAMES)
			fail(b, N("çok fazla ad"));
		else
			copy(b->o->name[b->o->names], b->word), emit(b, P_IS, b->o->names++), next(b);
		need(b, ')', N("burada ) olmalı"));
	} else if (b->tok == T_WORD) {
		struct var *v = find(b, b->word);
		if (!v)
			fail(b, N("bu ad bilinmiyor"));
		else
			emit(b, v->kind == V_IN ? P_IN : v->kind == V_KEEP ? P_KGET : P_GET, v->at), next(b);
		if (b->tok == '(')
			fail(b, N("bu bir sayı, işlev değil"));
		else if (b->tok == '[')
			fail(b, N("dizi yok, yalnız tek sayılar var"));
	} else {
		fail(b, N("burada bir değer olmalı"));
	}
	b->depth--;
}

// The operators in rows, from the ones that bind tightest.
static void row(struct build *b, int k)
{
	static const struct { int t; u8 row, op, not; } OPS[] = {
		{'*', 0, P_MUL, 0}, {'/', 0, P_DIV, 0}, {'%', 0, P_REM, 0}, {'+', 1, P_ADD, 0}, {'-', 1, P_SUB, 0},
		{'<', 2, P_LT, 0}, {T_LE, 2, P_LE, 0}, {'>', 2, P_LE, 1}, {T_GE, 2, P_LT, 1}, {T_EQ, 3, P_EQ, 0}, {T_NE, 3, P_EQ, 1},
	};
	if (k < 0) {
		value(b);
		return;
	}
	row(b, k - 1);
	for (int again = 1; again && !b->wrong;) {
		again = 0;
		for (int i = 0; i < LEN(OPS) && !again; i++)
			if (b->tok == OPS[i].t && OPS[i].row == k) {
				int op = OPS[i].op, not = OPS[i].not;
				next(b), row(b, k - 1), emit(b, (u32)op, 0), again = 1;
				if (not)
					emit(b, P_NOT, 0);
			}
	}
}

// The right side runs only when the left side has not decided yet.
static void both(struct build *b, int or)
{
	if (or)
		both(b, 0);
	else
		row(b, 3);
	while (b->tok == (or ? T_OR : T_AND) && !b->wrong) {
		next(b);
		if (or)
			emit(b, P_NOT, 0);
		u32 skip = emit(b, P_ZERO, 0);
		if (or)
			both(b, 0);
		else
			row(b, 3);
		emit(b, P_NOT, 0), emit(b, P_NOT, 0);
		u32 end = emit(b, P_GO, 0);
		land(b, skip), emit(b, P_NUM, or), land(b, end);
	}
}

static void expr(struct build *b)
{
	if (deeper(b)) {
		both(b, 1);
		if (take(b, '?')) {
			u32 no = emit(b, P_ZERO, 0);
			expr(b), need(b, ':', N("burada : olmalı"));
			u32 end = emit(b, P_GO, 0);
			land(b, no), expr(b), land(b, end);
		}
	}
	b->depth--;
}

static void put(struct build *b, const struct var *v) { emit(b, v->kind == V_KEEP ? P_KSET : P_SET, v->at); }

static struct var *new_var(struct build *b, int keep)
{
	int *n = keep ? &b->keeps : &b->locals, most = keep ? PART_KEEP : PART_LOCALS;
	if (b->tok != T_WORD)
		fail(b, N("burada bir ad olmalı"));
	else if (*n == most)
		fail(b, N("çok fazla değişken"));
	for (int i = 0; i < PI_COUNT && !b->wrong; i++)
		if (same(b->word, INPUTS[i]))
			fail(b, N("bu adı çekirdek veriyor, yeniden tanımlanamaz"));
	if (b->wrong)
		return (struct var *)0;
	struct var *v = &b->v[b->nv++];
	copy(v->name, b->word), v->kind = keep ? V_KEEP : V_LOCAL, v->at = (u32)(*n)++;
	next(b);
	if (b->tok == '[')
		fail(b, N("dizi yok, yalnız tek sayılar var"));
	return v;
}

static i64 constant(struct build *b)
{
	int minus = take(b, '-');
	i64 n = b->num;
	need(b, T_NUM, N("burada bir sayı olmalı"));
	return minus ? -n : n;
}

static void keep_var(struct build *b)
{
	do {
		struct var *v = new_var(b, 1);
		if (v && take(b, '='))
			b->o->keep[v->at] = constant(b);
	} while (take(b, ','));
	need(b, ';', N("burada ; olmalı"));
}

// "x = 1", "x += 1", "x++" and "++x", without the end.
static void change(struct build *b)
{
	int before = b->tok == T_INC || b->tok == T_DEC ? b->tok : 0;
	if (before)
		next(b);
	struct var *v = b->tok == T_WORD ? find(b, b->word) : (struct var *)0;
	if (!v)
		fail(b, b->tok == T_WORD ? N("bu ad bilinmiyor") : N("bu satır anlaşılmadı"));
	else if (v->kind == V_IN)
		fail(b, N("çekirdeğin verdiği değer değiştirilemez"));
	if (b->wrong)
		return;
	next(b);
	int t = before ? before : b->tok;
	u32 get = v->kind == V_KEEP ? P_KGET : P_GET;
	if (!before)
		next(b);
	if (t == '=') {
		expr(b);
	} else if (t == T_INC || t == T_DEC) {
		emit(b, get, v->at), emit(b, P_NUM, 1), emit(b, t == T_INC ? P_ADD : P_SUB, 0);
	} else if (t >= T_ADDSET && t <= T_DIVSET) {
		emit(b, get, v->at), expr(b), emit(b, P_ADD + (u32)(t - T_ADDSET), 0);
	} else {
		fail(b, N("burada = olmalı"));
	}
	put(b, v);
}

static void statement(struct build *b);

static void block(struct build *b)
{
	int nv = b->nv;
	while (!b->wrong && b->tok != '}' && b->tok != T_END)
		statement(b);
	need(b, '}', N("burada } olmalı"));
	b->nv = nv;
}

static void local_vars(struct build *b)
{
	do {
		struct var *v = new_var(b, 0);
		if (!v)
			return;
		if (take(b, '='))
			expr(b);
		else
			emit(b, P_NUM, 0);
		put(b, v);
	} while (take(b, ','));
}

static void statement(struct build *b)
{
	if (!deeper(b)) {
		b->depth--;
		return;
	}
	if (take(b, ';')) {
		;
	} else if (take(b, '{')) {
		block(b);
	} else if (take_word(b, "static")) {
		if (!take_word(b, "int"))
			fail(b, N("burada int olmalı"));
		keep_var(b);
	} else if (take_word(b, "int")) {
		local_vars(b), need(b, ';', N("burada ; olmalı"));
	} else if (take_word(b, "return")) {
		expr(b), emit(b, P_RET, 0), need(b, ';', N("burada ; olmalı"));
	} else if (take_word(b, "if")) {
		need(b, '(', N("burada ( olmalı")), expr(b), need(b, ')', N("burada ) olmalı"));
		u32 no = emit(b, P_ZERO, 0);
		statement(b);
		if (take_word(b, "else")) {
			u32 end = emit(b, P_GO, 0);
			land(b, no), statement(b), land(b, end);
		} else {
			land(b, no);
		}
	} else if (take_word(b, "while")) {
		u32 top = b->o->n;
		need(b, '(', N("burada ( olmalı")), expr(b), need(b, ')', N("burada ) olmalı"));
		u32 out = emit(b, P_ZERO, 0);
		statement(b), emit(b, P_GO, top), land(b, out);
	} else if (take_word(b, "for")) {  // The step stands before the body, so the body jumps back to it.
		int nv = b->nv;
		need(b, '(', N("burada ( olmalı"));
		if (take_word(b, "int"))
			local_vars(b);
		else if (b->tok != ';')
			change(b);
		need(b, ';', N("burada ; olmalı"));
		u32 top = b->o->n;
		if (b->tok == ';')
			emit(b, P_NUM, 1);
		else
			expr(b);
		need(b, ';', N("burada ; olmalı"));
		u32 out = emit(b, P_ZERO, 0), body = emit(b, P_GO, 0), step = b->o->n;
		if (b->tok != ')')
			change(b);
		emit(b, P_GO, top), need(b, ')', N("burada ) olmalı")), land(b, body);
		statement(b), emit(b, P_GO, step), land(b, out);
		b->nv = nv;
	} else {
		change(b), need(b, ';', N("burada ; olmalı"));
	}
	b->depth--;
}

const char *part_build(const char *src, struct sz_part *out, int *line)
{
	struct build b = {.s = src, .tline = 1, .o = out};
	*out = (struct sz_part){.order = PART_NONE, .slice = PART_NONE, .pace = PART_NONE};
	for (u32 i = 0; i < PI_COUNT; i++)
		copy(b.v[b.nv].name, INPUTS[i]), b.v[b.nv].kind = V_IN, b.v[b.nv++].at = i;
	next(&b);
	while (!b.wrong && b.tok != T_END) {
		take_word(&b, "static");
		if (!take_word(&b, "int")) {
			fail(&b, N("burada int olmalı"));
			break;
		}
		const char *after = b.s;
		while (*after == ' ' || *after == '\n')
			after++;
		if (*after != '(') {  // Outside of the functions each number is kept.
			keep_var(&b);
			continue;
		}
		u32 *at = is_word(&b, "order") ? &out->order : is_word(&b, "slice") ? &out->slice : is_word(&b, "pace") ? &out->pace : 0;
		if (!at || *at != PART_NONE) {
			fail(&b, at ? N("bu işlev iki kez yazılmış") : N("yalnız order, slice ve pace işlevleri yazılabilir"));
			break;
		}
		int nv = b.nv;
		*at = out->n, b.locals = 0;
		next(&b), next(&b), take_word(&b, "void");
		need(&b, ')', N("burada ) olmalı")), need(&b, '{', N("burada { olmalı"));
		block(&b);
		b.nv = nv;
		emit(&b, P_NUM, 0), emit(&b, P_RET, 0);  // An end without "return".
	}
	if (!b.wrong && out->order == PART_NONE && out->slice == PART_NONE && out->pace == PART_NONE)
		fail(&b, N("order, slice ya da pace işlevi yok"));
	*line = b.wrong ? b.line : 0;
	return b.wrong;
}
