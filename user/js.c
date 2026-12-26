// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "js.h"

typedef __SIZE_TYPE__ size;
typedef unsigned char u8;
typedef unsigned int u32;
#ifndef NULL
#define NULL ((void *)0)
#endif
void *malloc(size n);
void free(void *p);
void *memcpy(void *d, const void *s, size n);
void *memmove(void *d, const void *s, size n);
void *memset(void *d, int c, size n);
int memcmp(const void *a, const void *b, size n);
size strlen(const char *s);
#define VAL static struct val
#define UNDEF ((struct val){.t = V_UNDEF})

// What the collector looks after. Everything hangs on one list.
struct cell { struct cell *next; int kind, marked; size bytes; };
enum { C_STR, C_OBJ, C_ENV };
struct jstr { struct cell c; u32 len, hash; int atom, ascii; struct jstr *chain; char s[]; };
struct prop { struct jstr *k; struct val v; };
enum { O_PLAIN, O_ARRAY, O_FN, O_NATIVE };
struct jobj {
	struct cell c;
	int kind, n, cap;       // Properties, or the items of an array.
	struct prop *p;
	struct val *items;
	struct jobj *proto;
	struct node *code;      // Of a function.
	struct env *env;
	struct val self;
	struct jobj *home;      // Where a method was found, for super.
	js_fn *native;
};
struct slot { struct jstr *k; struct val v; int fixed; };
struct env { struct cell c; struct env *up; int n, cap, fn, body; struct slot *s, few[4]; struct val self; struct jobj *home; };

enum {  // Tokens above the characters.
	T_END = 256, T_NUM, T_STR, T_NAME, T_KEY, T_PUN
};
enum {
	N_NUM = 1, N_STR, N_NAME, N_ARRAY, N_OBJECT, N_FN, N_CALL, N_NEW, N_DOT, N_INDEX, N_UNARY, N_UPDATE, N_BIN, N_AND, N_OR, N_NULLISH,
	N_ASSIGN, N_COND, N_SPREAD, N_TEMPLATE, N_THIS, N_SUPER, N_COMMA, N_CONST, N_LET, N_EXPR, N_IF, N_FOR, N_FOR_OF, N_FOR_IN, N_WHILE,
	N_DO, N_RETURN, N_BREAK, N_CONTINUE, N_BLOCK, N_SWITCH, N_CASE, N_THROW, N_TRY, N_CLASS, N_PAIR, N_EMPTY, N_TYPEOF, N_DELETE
};
struct node { int type, op, line, flag; double num; struct jstr *s; struct node *a, *b, *c, *d, *next; };
enum { OP_ADD = '+', OP_SUB = '-', OP_MUL = '*', OP_DIV = '/', OP_MOD = '%', OP_LT = '<', OP_GT = '>', OP_NOT = '!', OP_BAND = '&', OP_BOR = '|',
	OP_XOR = '^', OP_BNOT = '~', OP_LE = 300, OP_GE, OP_EQ, OP_NE, OP_SEQ, OP_SNE, OP_POW, OP_SHL, OP_SHR, OP_USHR, OP_IN, OP_INSTANCE, OP_VOID,
	OP_AND, OP_OR, OP_NUL };
enum { GO, STOP_BREAK, STOP_CONTINUE, STOP_RETURN, STOP_THROW, STOP_DEAD };  // Dead: too long or too large, and no program may catch it.

#define ATOMS 1024
struct chunk { struct chunk *next; size used; char mem[16368]; };
struct js {
	struct cell *cells;
	size used, limit;
	unsigned long steps, most;
	struct jstr *atoms[ATOMS];
	struct env *root, *global;  // What the host gives is around the program, which may use the names itself.
	unsigned long seed;
	struct jobj *array_proto;
	struct chunk *chunks;       // The syntax trees. They stay.
	int stop, line, failed;
	struct val out;             // What is returned or thrown.
	struct jstr *label;
	char error[256];
	const char *stack;
	// Reading the source.
	const char *p, *end;
	int tok, nl, at, broken;
	double num;
	struct jstr *str;
	struct jstr *a_length, *a_proto, *a_constructor, *a_message, *a_empty;
};

// Memory.

void js_throw(struct js *j, const char *what);

static void die(struct js *j, const char *why)
{
	if (j->stop == STOP_DEAD)
		return;
	js_throw(j, why);
	j->stop = STOP_DEAD;
}

static struct cell *new_cell(struct js *j, int kind, size n)
{
	struct cell *c = malloc(n);
	if (!c)
		return NULL;
	memset(c, 0, n);
	c->kind = kind, c->bytes = n, c->next = j->cells;
	j->cells = c, j->used += n;
	return c;
}

// The limit is looked at where loops and calls go round, so nothing here can fail
// halfway: only the machine having no memory at all gives NULL.
static void *grow(struct js *j, void *old, size was, size now)
{
	char *p = malloc(now);
	if (!p) {
		die(j, "out of memory");
		return NULL;
	}
	if (was)
		memcpy(p, old, was);
	memset(p + was, 0, now - was);
	j->used += now - was;
	return p;
}

static u32 hash_of(const char *s, size n)
{
	u32 h = 2166136261u;
	while (n--)
		h = (h ^ (u8)*s++) * 16777619u;
	return h;
}

static union { struct jstr s; char room[sizeof(struct jstr) + 8]; } gone;  // Stands in when the memory is all gone.
#define nothing gone.s

static struct jstr *str_room(struct js *j, size n)
{
	struct jstr *s = n < 1u << 26 ? (struct jstr *)new_cell(j, C_STR, sizeof *s + n + 1) : NULL;
	if (!s) {
		die(j, "out of memory");
		return &nothing;
	}
	s->len = (u32)n;
	return s;
}

static struct jstr *str_done(struct jstr *s)
{
	s->ascii = 1;
	for (u32 i = 0; i < s->len; i++)
		if ((u8)s->s[i] >= 128)
			s->ascii = 0;
	return s;
}

static struct jstr *str_new(struct js *j, const char *t, size n)
{
	struct jstr *s = str_room(j, n);
	if (s == &nothing)
		return s;
	memcpy(s->s, t, n);
	return str_done(s);
}

static struct jstr *atom(struct js *j, const char *t, size n)
{
	u32 h = hash_of(t, n);
	for (struct jstr *s = j->atoms[h % ATOMS]; s; s = s->chain)
		if (s->hash == h && s->len == n && !memcmp(s->s, t, n))
			return s;
	struct jstr *s = str_new(j, t, n);
	if (s == &nothing)
		return s;
	s->hash = h, s->atom = 1, s->chain = j->atoms[h % ATOMS];
	return j->atoms[h % ATOMS] = s;
}

static struct jstr *lit(struct js *j, const char *t) { return atom(j, t, strlen(t)); }
static struct jstr *atom_of(struct js *j, struct jstr *s) { return s->atom ? s : atom(j, s->s, s->len); }

static struct jobj *obj_new(struct js *j, int kind)
{
	static struct jobj none;
	struct jobj *o = (struct jobj *)new_cell(j, C_OBJ, sizeof *o);
	if (!o) {
		die(j, "out of memory");
		none = (struct jobj){.kind = O_PLAIN};
		return &none;
	}
	o->kind = kind;
	return o;
}

static struct val V(struct jobj *o) { return (struct val){.t = V_OBJ, .o = o}; }
static struct val VS(struct jstr *s) { return (struct val){.t = V_STR, .s = s}; }
static struct val VB(int b) { return (struct val){.t = V_BOOL, .n = b}; }
struct val js_num(double n) { return (struct val){.t = V_NUM, .n = n}; }
struct val js_str(struct js *j, const char *s) { return VS(str_new(j, s, strlen(s))); }
struct val js_object(struct js *j) { return V(obj_new(j, O_PLAIN)); }

static void push(struct js *j, struct jobj *o, struct val v)
{
	if (o->n == o->cap) {
		int cap = o->cap ? o->cap * 2 : 8;
		struct val *p = grow(j, o->items, (size)o->cap * sizeof v, (size)cap * sizeof v);
		if (!p)
			return;
		free(o->items);
		o->items = p, o->cap = cap;
	}
	o->items[o->n++] = v;
}

static struct prop *own(struct jobj *o, const struct jstr *k)
{
	if (o->kind != O_ARRAY)
		for (int i = 0; i < o->n; i++)
			if (o->p[i].k == k)
				return &o->p[i];
	return NULL;
}

static void put(struct js *j, struct jobj *o, struct jstr *k, struct val v)
{
	struct prop *p = own(o, k);
	if (o->kind == O_ARRAY)
		return;
	if (!p) {
		if (o->n == o->cap) {
			int cap = o->cap ? o->cap * 2 : 4;
			p = grow(j, o->p, (size)o->cap * sizeof *p, (size)cap * sizeof *p);
			if (!p)
				return;
			free(o->p);
			o->p = p, o->cap = cap;
		}
		p = &o->p[o->n++];
		p->k = k;
	}
	p->v = v;
}

static struct env *env_new(struct js *j, struct env *up)
{
	struct env *e = (struct env *)new_cell(j, C_ENV, sizeof *e);
	if (!e) {
		die(j, "out of memory");
		return up;
	}
	e->up = up, e->s = e->few, e->cap = 4;
	return e;
}

static void declare(struct js *j, struct env *e, struct jstr *k, struct val v, int fixed)
{
	for (int i = 0; i < e->n; i++)
		if (e->s[i].k == k) {
			e->s[i].v = v, e->s[i].fixed = fixed;
			return;
		}
	if (e->n == e->cap) {
		struct slot *s = grow(j, e->s, (size)e->cap * sizeof *s, (size)e->cap * 2 * sizeof *s);
		if (!s)
			return;
		if (e->s != e->few)
			free(e->s);
		e->s = s, e->cap *= 2;
	}
	e->s[e->n++] = (struct slot){k, v, fixed};
}

static struct slot *lookup(struct env *e, const struct jstr *k)
{
	for (; e; e = e->up)
		for (int i = 0; i < e->n; i++)
			if (e->s[i].k == k)
				return &e->s[i];
	return NULL;
}

// Marking goes over a list and not into itself, so no long chain fills the stack.
static void visit(struct cell *c, struct cell ***to)
{
	if (!c || c->marked)
		return;
	c->marked = 1;
	*(*to)++ = c;
}
static void visit_val(struct val v, struct cell ***to)
{
	if (v.t == V_STR)
		v.s->c.marked = 1;
	else if (v.t == V_OBJ)
		visit(&v.o->c, to);
}

static void free_cell(struct js *j, struct cell *c)
{
	size n = c->bytes;
	if (c->kind == C_OBJ) {
		struct jobj *o = (struct jobj *)c;
		n += (size)o->cap * (o->kind == O_ARRAY ? sizeof *o->items : sizeof *o->p);
		free(o->items), free(o->p);
	} else if (c->kind == C_ENV) {
		struct env *e = (struct env *)c;
		if (e->s != e->few)
			n += (size)(e->cap - 4) * sizeof *e->s, free(e->s);
	}
	j->used -= n;
	free(c);
}

void js_gc(struct js *j)
{
	size count = 0;
	for (struct cell *c = j->cells; c; c = c->next)
		count++;
	struct cell **list = malloc((count + 1) * sizeof *list), **to = list;
	if (!list)
		return;
	visit(&j->global->c, &to), visit(&j->array_proto->c, &to);
	for (struct cell **at = list; at < to; at++) {
		if ((*at)->kind == C_OBJ) {
			struct jobj *o = (struct jobj *)*at;
			for (int i = 0; i < o->n; i++)
				visit_val(o->kind == O_ARRAY ? o->items[i] : o->p[i].v, &to);
			visit(o->proto ? &o->proto->c : NULL, &to), visit(o->env ? &o->env->c : NULL, &to), visit(o->home ? &o->home->c : NULL, &to);
			visit_val(o->self, &to);
		} else {
			struct env *e = (struct env *)*at;
			for (int i = 0; i < e->n; i++)
				visit_val(e->s[i].v, &to);
			visit(e->up ? &e->up->c : NULL, &to), visit(e->home ? &e->home->c : NULL, &to);
			visit_val(e->self, &to);
		}
	}
	free(list);
	for (struct cell **c = &j->cells; *c;) {
		struct cell *x = *c;
		if (x->marked || (x->kind == C_STR && ((struct jstr *)x)->atom)) {
			x->marked = 0, c = &x->next;
		} else {
			*c = x->next;
			free_cell(j, x);
		}
	}
}

// Numbers.

static double floor_(double x)
{
	if (!(x > -9e15 && x < 9e15))
		return x;
	double t = (double)(long)x;
	return t > x ? t - 1 : t;
}
static double fmod_(double a, double b)
{
	double x = a < 0 ? -a : a, y = b < 0 ? -b : b;
	if (!(y > 0) || !(x < __builtin_inf()))
		return __builtin_nan("");
	if (!(y < __builtin_inf()))
		return a;
	for (int i = 0; x >= y && i < 2200; i++) {
		double k = y;
		while (k * 2 <= x)
			k *= 2;
		x -= k;
	}
	return a < 0 ? -x : x;
}
#define PI 3.14159265358979323846
double js_sin(double x)
{
	if (!(x > -1e15 && x < 1e15))
		return __builtin_nan("");
	double k = floor_(x / PI + .5), r = (x - k * 3.141592653589793116) - k * 1.2246467991473532e-16, z = r * r, t = r, s = r;
	for (int i = 1; i < 11; i++)
		t *= -z / (2 * i * (2 * i + 1)), s += t;
	return fmod_(k, 2) != 0 ? -s : s;
}
double js_cos(double x) { return js_sin(x + PI / 2); }
static double exp2_(int n) { union { unsigned long u; double d; } v = {(unsigned long)(n + 1023) << 52}; return v.d; }
static double exp_d(double x)
{
	if (x != x || x > 709.7)
		return x != x ? x : __builtin_inf();
	if (x < -700)
		return 0;
	double k = floor_(x / 0.69314718055994530942 + .5), r = x - k * 0.693147180369123816490 - k * 1.90821492927058770002e-10, t = 1, s = 1;
	for (int i = 1; i < 18; i++)
		t *= r / i, s += t;
	return s * exp2_((int)k);
}
static double log_d(double x)
{
	if (!(x > 0))
		return x == 0 ? -__builtin_inf() : __builtin_nan("");
	if (x == __builtin_inf())
		return x;
	union { double d; unsigned long u; } v = {x};
	int k = (int)(v.u >> 52) - 1023;
	if (k < -1022)
		return log_d(x * 18014398509481984.0) - 54 * 0.69314718055994530942;
	v.u = (v.u & 0xFFFFFFFFFFFFFul) | 1023ul << 52;
	if (v.d > 1.41421356)
		v.d /= 2, k++;
	double y = (v.d - 1) / (v.d + 1), z = y * y, t = y, s = y;
	for (int i = 3; i < 40; i += 2)
		t *= z, s += t / i;
	return 2 * s + k * 0.69314718055994530942;
}
static double pow_d(double a, double b)
{
	if (b == 0)
		return 1;
	if (b == floor_(b) && b > -1100 && b < 1100) {
		double r = 1, p = a;
		for (int n = (int)(b < 0 ? -b : b); n; n >>= 1, p *= p)
			if (n & 1)
				r *= p;
		return b < 0 ? 1 / r : r;
	}
	if (a == 0)
		return b > 0 ? 0 : __builtin_inf();
	return a < 0 ? __builtin_nan("") : b == .5 ? __builtin_sqrt(a) : exp_d(b * log_d(a));
}
static double atan_d(double x)
{
	if (x != x)
		return x;
	if (x < 0)
		return -atan_d(-x);
	if (x > 1)
		return PI / 2 - atan_d(1 / x);
	double add = 0;
	if (x > .4142)
		x = (x - 1) / (x + 1), add = PI / 4;
	double z = x * x, t = x, s = x;
	for (int i = 3; i < 50; i += 2)
		t *= -z, s += t / i;
	return add + s;
}
static double atan2_d(double y, double x)
{
	if (x > 0)
		return atan_d(y / x);
	if (x < 0)
		return atan_d(y / x) + (y < 0 ? -PI : PI);
	return y > 0 ? PI / 2 : y < 0 ? -PI / 2 : 0;
}

static int put_int(char *o, double v)  // Below 2^63 and not negative.
{
	char t[24];
	int n = 0, k = 0;
	unsigned long u = (unsigned long)v;
	do
		t[n++] = (char)('0' + u % 10);
	while (u /= 10);
	while (n)
		o[k++] = t[--n];
	return k;
}

static int put_num(char *o, double v, int places)  // Fifteen digits, or as many places as asked.
{
	int n = 0;
	if (v != v)
		return memcpy(o, "NaN", 4), 3;
	if (v < 0)
		o[n++] = '-', v = -v;
	if (v > 1e300 * 1e8)
		return memcpy(o + n, "Infinity", 9), n + 8;
	int power = 0;
	if (places < 0 && v && (v >= 1e21 || v < 1e-6)) {
		while (v >= 10)
			v /= 10, power++;
		while (v < 1)
			v *= 10, power--;
	}
	if (v >= 9e15) {
		int zeros = 0;
		while (v >= 9e15)
			v /= 10, zeros++;
		n += put_int(o + n, v + .5);
		while (zeros--)
			o[n++] = '0';
	} else {
		int d = places;
		if (d < 0)
			for (d = 15; d > 0 && v * pow_d(10, d) >= 1e15; d--)
				;
		double ten = pow_d(10, d), whole = floor_(v), part = floor_((v - whole) * ten + .5 + (places >= 0 ? 1e-9 : 0));
		if (part >= ten)
			whole++, part = 0;
		n += put_int(o + n, whole);
		if (d) {
			o[n] = '.';
			for (int i = d; i; i--, part = floor_(part / 10))
				o[n + i] = (char)('0' + (int)fmod_(part, 10));
			n += d + 1;
			while (places < 0 && (o[n - 1] == '0' || o[n - 1] == '.'))
				if (o[--n] == '.')
					break;
		}
		if (n == 2 && o[0] == '-' && o[1] == '0')
			o[0] = '0', n = 1;
	}
	if (power) {
		o[n++] = 'e', o[n++] = power < 0 ? '-' : '+';
		n += put_int(o + n, power < 0 ? -power : power);
	}
	o[n] = 0;
	return n;
}

static double read_num(const char *s, const char *end, const char **after)
{
	double v = 0, scale = 1;
	const char *p = s;
	if (end - p > 2 && *p == '0' && (p[1] | 32) != 'e' && (p[1] | 32) >= 'a' && (p[1] | 32) <= 'z') {
		int base = (p[1] | 32) == 'x' ? 16 : (p[1] | 32) == 'b' ? 2 : (p[1] | 32) == 'o' ? 8 : 0;
		for (p += 2; base && p < end; p++) {
			int d = *p >= '0' && *p <= '9' ? *p - '0' : (*p | 32) >= 'a' && (*p | 32) <= 'f' ? (*p | 32) - 'a' + 10 : 99;
			if (d >= base)
				break;
			v = v * base + d;
		}
		*after = p;
		return v;
	}
	for (; p < end && ((*p >= '0' && *p <= '9') || (*p == '_' && p > s)); p++)
		if (*p != '_')
			v = v * 10 + (*p - '0');
	if (p < end && *p == '.')
		for (p++; p < end && *p >= '0' && *p <= '9'; p++)
			v = v * 10 + (*p - '0'), scale *= 10;
	v /= scale;
	if (p < end && (*p | 32) == 'e') {
		const char *q = p + 1;
		int neg = q < end && *q == '-', e = 0;
		q += q < end && (*q == '-' || *q == '+');
		if (q < end && *q >= '0' && *q <= '9') {
			for (; q < end && *q >= '0' && *q <= '9'; q++)
				e = e < 1000 ? e * 10 + *q - '0' : e;
			v = neg ? v / pow_d(10, e) : v * pow_d(10, e), p = q;
		}
	}
	*after = p;
	return v;
}

// Turning values into others.

int js_true(struct val v)
{
	return v.t == V_OBJ || (v.t == V_STR ? v.s->len > 0 : v.t >= V_BOOL && v.n != 0 && v.n == v.n);
}

static struct jstr *str_of(struct js *j, struct val v, int depth);
double js_to_num(struct js *j, struct val v)
{
	if (v.t == V_NUM || v.t == V_BOOL)
		return v.n;
	if (v.t == V_NULL)
		return 0;
	if (v.t == V_UNDEF)
		return __builtin_nan("");
	struct jstr *s = v.t == V_STR ? v.s : str_of(j, v, 0);
	const char *p = s->s, *e = p + s->len;
	while (p < e && (*p == ' ' || *p == '\n' || *p == '\t'))
		p++;
	while (e > p && (e[-1] == ' ' || e[-1] == '\n' || e[-1] == '\t'))
		e--;
	if (p == e)
		return 0;
	int neg = *p == '-';
	p += *p == '-' || *p == '+';
	if (e - p == 8 && !memcmp(p, "Infinity", 8))
		return neg ? -__builtin_inf() : __builtin_inf();
	const char *q = p;
	double n = p < e && ((*p >= '0' && *p <= '9') || (*p == '.' && e - p > 1)) ? read_num(p, e, &q) : 0;
	return q == p || q != e ? __builtin_nan("") : neg ? -n : n;
}

struct buf { struct js *j; char *s; size n, cap; };
static void add(struct buf *b, const char *s, size n)
{
	if (b->n + n > b->cap) {
		size cap = (b->n + n) * 2 + 32;
		char *p = cap < 1u << 26 ? malloc(cap) : NULL;
		if (!p) {
			die(b->j, "out of memory");
			return;
		}
		if (b->n)
			memcpy(p, b->s, b->n);
		free(b->s);
		b->s = p, b->cap = cap;
	}
	memcpy(b->s + b->n, s, n);
	b->n += n;
}
static struct jstr *buf_str(struct buf *b)
{
	struct jstr *s = str_new(b->j, b->n ? b->s : "", b->n);
	free(b->s);
	return s;
}

static struct jstr *str_of(struct js *j, struct val v, int depth)
{
	char t[400];
	switch (v.t) {
	case V_STR: return v.s;
	case V_NULL: return lit(j, "null");
	case V_UNDEF: return lit(j, "undefined");
	case V_BOOL: return lit(j, v.n != 0 ? "true" : "false");
	case V_NUM: return str_new(j, t, (size)put_num(t, v.n, -1));
	}
	if (v.o->kind == O_ARRAY && depth < 8) {
		struct buf b = {.j = j};
		for (int i = 0; i < v.o->n && !j->stop; i++) {
			struct val x = v.o->items[i];
			if (i)
				add(&b, ",", 1);
			if (x.t > V_NULL) {
				struct jstr *s = str_of(j, x, depth + 1);
				add(&b, s->s, s->len);
			}
		}
		return buf_str(&b);
	}
	struct prop *m = v.o->kind == O_PLAIN ? own(v.o, j->a_message) : NULL;
	if (m && m->v.t == V_STR)
		return m->v.s;
	return lit(j, v.o->kind == O_PLAIN ? "[object Object]" : v.o->kind == O_ARRAY ? "" : "function");
}

const char *js_to_str(struct js *j, struct val v) { return str_of(j, v, 0)->s; }

// Letters, and not bytes, are counted.
static u32 letters(const struct jstr *s)
{
	if (s->ascii)
		return s->len;
	u32 n = 0;
	for (u32 i = 0; i < s->len; i++)
		n += (s->s[i] & 0xC0) != 0x80;
	return n;
}
static u32 byte_at(const struct jstr *s, u32 letter)  // Where it starts.
{
	if (s->ascii)
		return letter < s->len ? letter : s->len;
	u32 i = 0;
	for (; i < s->len; i++)
		if ((s->s[i] & 0xC0) != 0x80 && !letter--)
			break;
	return i;
}
static struct val cut(struct js *j, const struct jstr *s, u32 from, u32 to)
{
	u32 a = byte_at(s, from), b = to > from ? byte_at(s, to) : a;
	return VS(str_new(j, s->s + a, b - a));
}

static int same(struct val a, struct val b)  // ===
{
	if (a.t != b.t)
		return 0;
	switch (a.t) {
	case V_NUM: case V_BOOL: return a.n == b.n;
	case V_STR: return a.s == b.s || (a.s->len == b.s->len && !memcmp(a.s->s, b.s->s, a.s->len));
	case V_OBJ: return a.o == b.o;
	}
	return 1;
}

void js_throw(struct js *j, const char *what)
{
	if (j->stop >= STOP_THROW)
		return;
	j->stop = STOP_THROW, j->failed = j->line;
	struct jobj *o = (struct jobj *)new_cell(j, C_OBJ, sizeof *o);
	if (o)
		put(j, o, j->a_message, js_str(j, what)), j->out = V(o);
	else
		j->out = UNDEF;
	j->stop = STOP_THROW;
}

static void throw2(struct js *j, const char *a, const char *b)
{
	char t[160];
	size n = strlen(a), k = strlen(b);
	n = n < 90 ? n : 90, k = k < 60 ? k : 60;
	memcpy(t, a, n), memcpy(t + n, b, k), t[n + k] = 0;
	js_throw(j, t);
}

// Reading the source.

static void *tree(struct js *j, size n)
{
	n = (n + 15) & ~(size)15;
	if (!j->chunks || j->chunks->used + n > sizeof j->chunks->mem) {
		struct chunk *c = malloc(sizeof *c);
		if (!c)
			return NULL;
		memset(c, 0, sizeof *c);
		c->next = j->chunks, j->chunks = c;
	}
	j->chunks->used += n;
	return j->chunks->mem + j->chunks->used - n;
}

static int letter(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$' || c >= 128; }

static void bad(struct js *j, const char *what)
{
	if (j->broken)
		return;
	j->line = j->at;
	throw2(j, what, "");
	j->broken = 1, j->tok = T_END;
}

static u32 utf8(char *o, u32 c)
{
	if (c < 128)
		return o[0] = (char)c, 1;
	if (c < 0x800)
		return o[0] = (char)(0xC0 | c >> 6), o[1] = (char)(0x80 | (c & 63)), 2;
	if (c < 0x10000)
		return o[0] = (char)(0xE0 | c >> 12), o[1] = (char)(0x80 | (c >> 6 & 63)), o[2] = (char)(0x80 | (c & 63)), 3;
	c = c > 0x10FFFF ? 0xFFFD : c;
	return o[0] = (char)(0xF0 | c >> 18), o[1] = (char)(0x80 | (c >> 12 & 63)), o[2] = (char)(0x80 | (c >> 6 & 63)), o[3] = (char)(0x80 | (c & 63)), 4;
}

static u32 hex(struct js *j, int most)
{
	u32 v = 0;
	for (; most && j->p < j->end; most--, j->p++) {
		int c = *j->p | 32;
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
			break;
		v = v << 4 | (u32)(c <= '9' ? c - '0' : c - 'a' + 10);
	}
	return v;
}

// The rest of a text, up to `quote` or, in a template, up to "${".
static struct jstr *read_text(struct js *j, char quote, int *more)
{
	struct buf b = {.j = j};
	*more = 0;
	while (!j->broken) {
		if (j->p >= j->end || (quote != '`' && *j->p == '\n')) {
			bad(j, "a text has no end");
			break;
		}
		char c = *j->p++;
		if (c == quote)
			break;
		if (quote == '`' && c == '$' && j->p < j->end && *j->p == '{') {
			j->p++, *more = 1;
			break;
		}
		if (c == '\n')
			j->at++;
		if (c != '\\' || j->p >= j->end) {
			add(&b, &c, 1);
			continue;
		}
		c = *j->p++;
		if (c == '\n') {
			j->at++;
			continue;
		}
		if (c == 'u' || c == 'x') {
			char t[4];
			int brace = c == 'u' && j->p < j->end && *j->p == '{';
			j->p += brace;
			u32 v = hex(j, brace ? 6 : c == 'u' ? 4 : 2);
			if (v >= 0xD800 && v < 0xDC00 && j->end - j->p > 5 && j->p[0] == '\\' && j->p[1] == 'u')
				j->p += 2, v = 0x10000 + ((v - 0xD800) << 10) + (hex(j, 4) - 0xDC00);
			if (brace && j->p < j->end && *j->p == '}')
				j->p++;
			add(&b, t, utf8(t, v));
			continue;
		}
		c = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == '0' ? ' ' : c;
		add(&b, &c, 1);
	}
	struct jstr *s = buf_str(&b);
	return s == &nothing ? s : atom_of(j, s);
}

static const struct { const char *s; int op; } PUN[] = {
	{">>>=", 0}, {"...", 1}, {"===", OP_SEQ}, {"!==", OP_SNE}, {"**=", 0}, {"<<=", 0}, {">>=", 0}, {">>>", OP_USHR}, {"&&=", 0}, {"||=", 0}, {"\?\?=", 0},
	{"=>", 2}, {"==", OP_EQ}, {"!=", OP_NE}, {"<=", OP_LE}, {">=", OP_GE}, {"&&", OP_AND}, {"||", OP_OR}, {"??", OP_NUL}, {"?.", 3}, {"++", 4}, {"--", 5},
	{"+=", 0}, {"-=", 0}, {"*=", 0}, {"/=", 0}, {"%=", 0}, {"&=", 0}, {"|=", 0}, {"^=", 0}, {"**", OP_POW}, {"<<", OP_SHL}, {">>", OP_SHR}};

static void next(struct js *j)
{
	j->nl = 0;
	if (j->broken)
		return;
	for (; j->p < j->end; j->p++) {
		if (*j->p == '\n') {
			j->nl = 1, j->at++;
		} else if (*j->p == '/' && j->p + 1 < j->end && j->p[1] == '/') {
			while (j->p + 1 < j->end && j->p[1] != '\n')
				j->p++;
		} else if (*j->p == '/' && j->p + 1 < j->end && j->p[1] == '*') {
			for (j->p += 2; j->p + 1 < j->end && !(*j->p == '*' && j->p[1] == '/'); j->p++)
				if (*j->p == '\n')
					j->nl = 1, j->at++;
			j->p++;
		} else if (*j->p != ' ' && *j->p != '\t' && *j->p != '\r') {
			break;
		}
	}
	if (j->p >= j->end) {
		j->tok = T_END;
		return;
	}
	int c = (u8)*j->p;
	if ((c >= '0' && c <= '9') || (c == '.' && j->p + 1 < j->end && j->p[1] >= '0' && j->p[1] <= '9')) {
		j->tok = T_NUM;
		j->num = read_num(j->p, j->end, &j->p);
		return;
	}
	if (letter(c)) {
		const char *s = j->p;
		while (j->p < j->end && (letter((u8)*j->p) || (*j->p >= '0' && *j->p <= '9')))
			j->p++;
		j->tok = T_NAME, j->str = atom(j, s, (size)(j->p - s));
		return;
	}
	if (c == '"' || c == '\'') {
		int more;
		j->p++;
		j->str = read_text(j, (char)c, &more), j->tok = j->broken ? T_END : T_STR;
		return;
	}
	for (size i = 0; i < sizeof PUN / sizeof *PUN; i++) {
		size n = strlen(PUN[i].s);
		if (n <= (size)(j->end - j->p) && !memcmp(j->p, PUN[i].s, n)) {
			if (PUN[i].op == 3 && n < (size)(j->end - j->p) && j->p[2] >= '0' && j->p[2] <= '9')
				continue;
			j->tok = T_PUN + 1 + (int)i, j->p += n;
			return;
		}
	}
	j->p++, j->tok = c;
}

static int pun(const char *s)
{
	for (size i = 0; i < sizeof PUN / sizeof *PUN; i++)
		if (strlen(PUN[i].s) == strlen(s) && !memcmp(PUN[i].s, s, strlen(s)))
			return T_PUN + 1 + (int)i;
	return (u8)*s;
}
static int is(struct js *j, const char *s)
{
	if (letter((u8)*s))
		return j->tok == T_NAME && j->str->len == strlen(s) && !memcmp(j->str->s, s, j->str->len);
	return j->tok == (s[1] ? pun(s) : (u8)*s);
}
static int take(struct js *j, const char *s) { return is(j, s) ? next(j), 1 : 0; }
static void want(struct js *j, const char *s)
{
	if (take(j, s) || j->broken)
		return;
	char t[96] = "expected ";
	size n = strlen(t);
	memcpy(t + n, s, strlen(s)), n += strlen(s);
	memcpy(t + n, " before ", 8), n += 8;
	if (j->tok == T_NAME || j->tok == T_STR) {
		size k = j->str->len < 24 ? j->str->len : 24;
		memcpy(t + n, j->str->s, k), n += k;
	} else if (j->tok == T_END) {
		memcpy(t + n, "the end", 7), n += 7;
	} else if (j->tok < 256) {
		t[n++] = (char)j->tok;
	} else {
		memcpy(t + n, j->tok == T_NUM ? "a number" : "an operator", j->tok == T_NUM ? 8 : 11), n += j->tok == T_NUM ? 8 : 11;
	}
	t[n] = 0;
	bad(j, t);
}

static int deep(struct js *j)
{
	char here;
	long d = j->stack - &here;
	return (d < 0 ? -d : d) > 170000;
}

static struct node *mk(struct js *j, int type, struct node *a, struct node *b)
{
	static struct node none = {.type = N_EMPTY};
	struct node *n = tree(j, sizeof *n);
	if (!n)
		return bad(j, "out of memory"), &none;
	n->type = type, n->a = a, n->b = b, n->line = j->at;
	return n;
}

static struct node *expr(struct js *j), *assign(struct js *j), *stmt(struct js *j), *block(struct js *j), *unary(struct js *j);
static struct node *function(struct js *j, int arrow);

static struct jstr *name(struct js *j)
{
	struct jstr *s = j->str;
	if (j->tok != T_NAME)
		return want(j, "a name"), j->a_empty;
	next(j);
	return s;
}

// What stands left of "=": a name, or a pattern that takes an array or object apart.
static struct node *target(struct js *j)
{
	struct node *n, **to;
	if (!is(j, "[") && !is(j, "{")) {
		n = mk(j, N_NAME, NULL, NULL);
		n->s = name(j);
		return n;
	}
	int array = is(j, "[");
	n = mk(j, array ? N_ARRAY : N_OBJECT, NULL, NULL), to = &n->a;
	next(j);
	while (!j->broken && !is(j, array ? "]" : "}")) {
		struct node *item;
		if (deep(j)) {
			bad(j, "too deep");
		} else if (array && is(j, ",")) {
			item = mk(j, N_EMPTY, NULL, NULL);
		} else if (take(j, "...")) {
			item = mk(j, N_SPREAD, target(j), NULL);
		} else if (array) {
			item = target(j);
		} else {
			struct node *key = mk(j, N_STR, NULL, NULL);
			key->s = name(j);
			item = mk(j, N_PAIR, key, NULL);
			if (take(j, ":"))
				item->b = target(j);
			else
				item->b = mk(j, N_NAME, NULL, NULL), item->b->s = key->s;
		}
		if (j->broken)
			break;
		if (take(j, "="))
			item->d = assign(j);
		*to = item, to = &item->next;
		if (!take(j, ","))
			break;
	}
	want(j, array ? "]" : "}");
	return n;
}

static struct node *params(struct js *j)
{
	struct node *first = NULL, **to = &first;
	want(j, "(");
	while (!j->broken && !is(j, ")")) {
		int rest = take(j, "...");
		struct node *n = target(j);
		if (rest)
			n = mk(j, N_SPREAD, n, NULL);
		if (take(j, "="))
			n->d = assign(j);
		*to = n, to = &n->next;
		if (!take(j, ","))
			break;
	}
	want(j, ")");
	return first;
}

static struct node *function(struct js *j, int arrow)
{
	struct node *f = mk(j, N_FN, NULL, NULL);
	f->op = arrow;
	if (arrow && j->tok == T_NAME)
		f->a = target(j);
	else
		f->a = params(j);
	if (arrow)
		want(j, "=>");
	if (arrow && !is(j, "{"))
		f->b = assign(j), f->flag = 1;  // The value of this is the result.
	else
		f->b = block(j);
	return f;
}

static struct node *args(struct js *j, const char *end)
{
	struct node *first = NULL, **to = &first;
	while (!j->broken && !is(j, end)) {
		struct node *n = take(j, "...") ? mk(j, N_SPREAD, assign(j), NULL) : is(j, ",") ? mk(j, N_EMPTY, NULL, NULL) : assign(j);
		if (n->next || n == *to)  // A node is in one list only.
			n = mk(j, N_COMMA, n, NULL);
		*to = n, to = &n->next;
		if (!take(j, ","))
			break;
	}
	want(j, end);
	return first;
}

static struct node *class(struct js *j)
{
	struct node *c = mk(j, N_CLASS, NULL, NULL), **to = &c->b;
	if (j->tok == T_NAME && !is(j, "extends"))
		c->s = name(j);
	if (take(j, "extends"))
		c->a = unary(j);
	want(j, "{");
	while (!j->broken && !take(j, "}")) {
		if (take(j, ";"))
			continue;
		struct node *m = mk(j, N_PAIR, NULL, NULL);
		struct jstr *k = name(j);
		if (k->len == 6 && !memcmp(k->s, "static", 6) && j->tok == T_NAME)
			m->flag = 1, k = name(j);
		if ((k->len == 3 && (!memcmp(k->s, "get", 3) || !memcmp(k->s, "set", 3))) && j->tok == T_NAME)
			bad(j, "get and set are not supported");
		m->s = k;
		if (is(j, "("))
			m->a = function(j, 0);
		else
			m->b = take(j, "=") ? assign(j) : mk(j, N_EMPTY, NULL, NULL), take(j, ";");
		*to = m, to = &m->next;
	}
	return c;
}

static int arrow_ahead(struct js *j)  // At "(" or a name: is it the start of an arrow function?
{
	const char *p = j->p;
	int tok = j->tok, nl = j->nl, at = j->at, depth = 0, r = 0;
	struct jstr *s = j->str;
	do {
		if (is(j, "(") || is(j, "[") || is(j, "{"))
			depth++;
		else if (is(j, ")") || is(j, "]") || is(j, "}"))
			depth--;
		else if (is(j, "`"))
			for (; j->p < j->end && *j->p != '`'; j->p++)
				;
		if (j->tok == '`')
			j->p += j->p < j->end;
		next(j);
	} while (depth > 0 && j->tok != T_END);
	r = is(j, "=>");
	if (!j->broken)
		j->p = p, j->tok = tok, j->nl = nl, j->at = at, j->str = s;
	return r && !j->broken;
}

static struct node *primary(struct js *j)
{
	struct node *n;
	if (deep(j))
		bad(j, "too deep");
	switch (j->tok) {
	case T_NUM:
		n = mk(j, N_NUM, NULL, NULL), n->num = j->num;
		next(j);
		return n;
	case T_STR:
		n = mk(j, N_STR, NULL, NULL), n->s = j->str;
		next(j);
		return n;
	case '`': {
		n = mk(j, N_TEMPLATE, NULL, NULL);
		struct node **to = &n->a;
		for (int more = 1; more && !j->broken;) {
			struct node *t = mk(j, N_STR, NULL, NULL);
			t->s = read_text(j, '`', &more);
			*to = t, to = &t->next;
			if (more) {
				next(j);
				*to = mk(j, N_COMMA, expr(j), NULL), to = &(*to)->next;
				if (!is(j, "}"))
					want(j, "}");
			}
		}
		next(j);
		return n;
	}
	case '(':
		if (arrow_ahead(j))
			return function(j, 1);
		next(j);
		n = expr(j);
		want(j, ")");
		return mk(j, N_COMMA, n, NULL);
	case '[':
		next(j);
		n = mk(j, N_ARRAY, args(j, "]"), NULL);
		return n;
	case '{': {
		n = mk(j, N_OBJECT, NULL, NULL);
		struct node **to = &n->a;
		next(j);
		while (!j->broken && !is(j, "}")) {
			struct node *p = mk(j, N_PAIR, NULL, NULL), *key;
			if (take(j, "...")) {
				p = mk(j, N_SPREAD, assign(j), NULL);
			} else {
				int plain = j->tok == T_NAME;
				if (take(j, "[")) {
					key = assign(j);
					want(j, "]");
				} else if (j->tok == T_NUM) {
					char t[400];
					key = mk(j, N_STR, NULL, NULL), key->s = atom(j, t, (size)put_num(t, j->num, -1));
					next(j);
				} else {
					key = mk(j, N_STR, NULL, NULL), key->s = j->str;
					if (j->tok != T_NAME && j->tok != T_STR)
						want(j, "a name");
					next(j);
				}
				p->a = key;
				if (is(j, "("))
					p->b = function(j, 0);
				else if (take(j, ":"))
					p->b = assign(j);
				else if (plain && (is(j, ",") || is(j, "}")))
					p->b = mk(j, N_NAME, NULL, NULL), p->b->s = key->s;
				else
					want(j, ":");
			}
			*to = p, to = &p->next;
			if (!take(j, ","))
				break;
		}
		want(j, "}");
		return n;
	}
	case '/':
		bad(j, "regular expressions are not supported");
		return mk(j, N_EMPTY, NULL, NULL);
	case T_NAME:
		break;
	default:
		want(j, "a value");
		return mk(j, N_EMPTY, NULL, NULL);
	}
	if (is(j, "async") || is(j, "await") || is(j, "yield") || is(j, "import")) {
		throw2(j, j->str->s, " is not supported");
		j->line = j->failed = j->at, j->broken = 1, j->tok = T_END;
		return mk(j, N_EMPTY, NULL, NULL);
	}
	if (take(j, "function")) {
		struct jstr *s = j->tok == T_NAME ? name(j) : NULL;
		n = function(j, 0), n->s = s;
		return n;
	}
	if (take(j, "class"))
		return class(j);
	if (take(j, "new")) {
		n = primary(j);
		while (is(j, ".") || is(j, "[")) {
			if (take(j, "."))
				n = mk(j, N_DOT, n, NULL), n->s = name(j);
			else
				next(j), n = mk(j, N_INDEX, n, expr(j)), want(j, "]");
		}
		return mk(j, N_NEW, n, take(j, "(") ? args(j, ")") : NULL);
	}
	static const struct { const char *s; int type, t; double v; } W[] = {
		{"true", N_CONST, V_BOOL, 1}, {"false", N_CONST, V_BOOL, 0}, {"null", N_CONST, V_NULL, 0}, {"undefined", N_CONST, V_UNDEF, 0},
		{"this", N_THIS, 0, 0}, {"super", N_SUPER, 0, 0}};
	for (int i = 0; i < 6; i++)
		if (take(j, W[i].s)) {
			n = mk(j, W[i].type, NULL, NULL), n->op = W[i].t, n->num = W[i].v;
			return n;
		}
	if (arrow_ahead(j))
		return function(j, 1);
	n = mk(j, N_NAME, NULL, NULL), n->s = name(j);
	return n;
}

static struct node *postfix(struct js *j)
{
	struct node *n = primary(j);
	while (!j->broken) {
		int maybe = is(j, "?.");
		if (maybe)
			next(j);
		if (take(j, "(")) {
			n = mk(j, N_CALL, n, NULL);
			n->b = args(j, ")");
		} else if (take(j, "[")) {
			n = mk(j, N_INDEX, n, NULL);
			n->b = expr(j);
			want(j, "]");
		} else if (maybe || take(j, ".")) {
			n = mk(j, N_DOT, n, NULL);
			n->s = name(j);
		} else {
			break;
		}
		n->flag = maybe;
	}
	if (!j->nl && (is(j, "++") || is(j, "--"))) {
		n = mk(j, N_UPDATE, n, NULL);
		n->op = is(j, "++") ? 1 : -1, n->flag = 1;
		next(j);
	}
	return n;
}

static struct node *unary(struct js *j)
{
	int op = is(j, "!") || is(j, "-") || is(j, "+") || is(j, "~") ? j->tok : 0;
	struct node *n;
	if (deep(j))
		bad(j, "too deep");
	if (op) {
		next(j);
		n = mk(j, N_UNARY, unary(j), NULL), n->op = op;
		return n;
	}
	if (is(j, "++") || is(j, "--")) {
		op = is(j, "++") ? 1 : -1;
		next(j);
		n = mk(j, N_UPDATE, unary(j), NULL), n->op = op;
		return n;
	}
	if (take(j, "typeof"))
		return mk(j, N_TYPEOF, unary(j), NULL);
	if (take(j, "delete"))
		return mk(j, N_DELETE, unary(j), NULL);
	if (take(j, "void"))
		return n = mk(j, N_UNARY, unary(j), NULL), n->op = OP_VOID, n;
	n = postfix(j);
	if (take(j, "**"))
		n = mk(j, N_BIN, n, unary(j)), n->op = OP_POW;
	return n;
}

static int rank_of(struct js *j, int *op)
{
	if (j->tok > T_PUN)
		*op = PUN[j->tok - T_PUN - 1].op;
	else
		*op = is(j, "in") ? OP_IN : is(j, "instanceof") ? OP_INSTANCE : j->tok < 256 ? j->tok : 0;
	switch (*op) {
	case OP_NUL: return 1;
	case OP_OR: return 2;
	case OP_AND: return 3;
	case OP_BOR: return 4;
	case OP_XOR: return 5;
	case OP_BAND: return 6;
	case OP_EQ: case OP_NE: case OP_SEQ: case OP_SNE: return 7;
	case OP_LT: case OP_GT: case OP_LE: case OP_GE: case OP_IN: case OP_INSTANCE: return 8;
	case OP_SHL: case OP_SHR: case OP_USHR: return 9;
	case OP_ADD: case OP_SUB: return 10;
	case OP_MUL: case OP_DIV: case OP_MOD: return 11;
	}
	return 0;
}

static struct node *binary(struct js *j, int least)
{
	struct node *n = unary(j);
	for (int op, r; !j->broken && (r = rank_of(j, &op)) >= least && r;) {
		next(j);
		struct node *b = binary(j, r + 1);
		n = mk(j, op == OP_AND ? N_AND : op == OP_OR ? N_OR : op == OP_NUL ? N_NULLISH : N_BIN, n, b);
		n->op = op;
	}
	return n;
}

static int can_assign(const struct node *n)
{
	return n->type == N_NAME || n->type == N_DOT || n->type == N_INDEX || n->type == N_ARRAY || n->type == N_OBJECT;
}

static struct node *assign(struct js *j)
{
	static const struct { const char *s; int op; } A[] = {{"=", 0}, {"+=", '+'}, {"-=", '-'}, {"*=", '*'}, {"/=", '/'}, {"%=", '%'}, {"**=", OP_POW},
		{"&=", '&'}, {"|=", '|'}, {"^=", '^'}, {"<<=", OP_SHL}, {">>=", OP_SHR}, {">>>=", OP_USHR}, {"&&=", OP_AND}, {"||=", OP_OR}, {"\?\?=", OP_NUL}};
	if (deep(j))
		bad(j, "too deep");
	struct node *n = binary(j, 1);
	if (take(j, "?")) {
		struct node *c = mk(j, N_COND, n, NULL);
		c->b = assign(j);
		want(j, ":");
		c->c = assign(j);
		return c;
	}
	for (size i = 0; i < sizeof A / sizeof *A; i++)
		if (is(j, A[i].s)) {
			if (!can_assign(n)) {
				bad(j, "nothing can be stored there");
				return n;
			}
			next(j);
			n = mk(j, N_ASSIGN, n, NULL);
			n->op = A[i].op;
			n->b = assign(j);
			return n;
		}
	return n;
}

static struct node *expr(struct js *j)
{
	struct node *n = assign(j);
	while (take(j, ","))
		n = mk(j, N_COMMA, n, assign(j));
	return n;
}

static void end_of(struct js *j)
{
	if (!take(j, ";") && !is(j, "}") && j->tok != T_END && !j->nl)
		want(j, ";");
}

static struct node *lets(struct js *j)  // At let, const or var.
{
	struct node *l = mk(j, N_LET, NULL, NULL), **to = &l->a;
	l->flag = is(j, "const"), l->op = is(j, "var");
	next(j);
	do {
		struct node *t = target(j), *p = mk(j, N_PAIR, t, NULL);
		if (take(j, "="))
			p->b = assign(j);
		*to = p, to = &p->next;
	} while (take(j, ","));
	return l;
}

static struct node *block(struct js *j)
{
	struct node *b = mk(j, N_BLOCK, NULL, NULL), **to = &b->a;
	want(j, "{");
	while (!j->broken && !is(j, "}")) {
		struct node *s = stmt(j);
		b->flag |= s->type == N_LET;  // Only then it needs a place for names.
		*to = s, to = &s->next;
	}
	want(j, "}");
	return b;
}

static struct node *stmt(struct js *j)
{
	struct node *n;
	if (deep(j)) {
		bad(j, "too deep");
		return mk(j, N_EMPTY, NULL, NULL);
	}
	if (is(j, "{"))
		return block(j);
	if (take(j, ";"))
		return mk(j, N_EMPTY, NULL, NULL);
	if (is(j, "const") || is(j, "var") || is(j, "let")) {
		n = lets(j);
		end_of(j);
		return n;
	}
	if (is(j, "function") || is(j, "class")) {
		int fn = is(j, "function");
		n = primary(j);
		struct node *t = mk(j, N_NAME, NULL, NULL), *p = mk(j, N_PAIR, t, n), *l = mk(j, N_LET, p, NULL);
		t->s = n->s ? n->s : j->a_empty;
		l->flag = 2 * fn;  // Functions are there from the start of their block.
		return l;
	}
	if (take(j, "if")) {
		n = mk(j, N_IF, NULL, NULL);
		want(j, "("), n->a = expr(j), want(j, ")");
		n->b = stmt(j);
		if (take(j, "else"))
			n->c = stmt(j);
		return n;
	}
	if (take(j, "while")) {
		n = mk(j, N_WHILE, NULL, NULL);
		want(j, "("), n->a = expr(j), want(j, ")");
		n->b = stmt(j);
		return n;
	}
	if (take(j, "do")) {
		n = mk(j, N_DO, NULL, NULL);
		n->b = stmt(j);
		want(j, "while"), want(j, "("), n->a = expr(j), want(j, ")");
		take(j, ";");
		return n;
	}
	if (take(j, "for")) {
		n = mk(j, N_FOR, NULL, NULL);
		want(j, "(");
		if (is(j, "const") || is(j, "var") || is(j, "let")) {
			const char *p = j->p;
			int tok = j->tok, at = j->at, fixed = is(j, "const");
			struct jstr *s = j->str;
			next(j);
			struct node *t = target(j);
			if (is(j, "of") || is(j, "in")) {
				n->type = is(j, "of") ? N_FOR_OF : N_FOR_IN, n->a = t, n->flag = fixed;
				next(j);
				n->c = expr(j), want(j, ")");
				n->b = stmt(j);
				return n;
			}
			if (j->broken)
				return n;
			j->p = p, j->tok = tok, j->at = at, j->str = s;
			n->a = lets(j);
		} else if (!is(j, ";")) {
			n->a = mk(j, N_EXPR, expr(j), NULL);
		}
		want(j, ";");
		if (!is(j, ";"))
			n->c = expr(j);
		want(j, ";");
		if (!is(j, ")"))
			n->d = expr(j);
		want(j, ")");
		n->b = stmt(j);
		return n;
	}
	if (take(j, "return")) {
		n = mk(j, N_RETURN, NULL, NULL);
		if (!is(j, ";") && !is(j, "}") && j->tok != T_END && !j->nl)
			n->a = expr(j);
		end_of(j);
		return n;
	}
	if (is(j, "break") || is(j, "continue")) {
		n = mk(j, is(j, "break") ? N_BREAK : N_CONTINUE, NULL, NULL);
		next(j);
		if (j->tok == T_NAME && !j->nl)
			n->s = name(j);
		end_of(j);
		return n;
	}
	if (take(j, "throw")) {
		n = mk(j, N_THROW, expr(j), NULL);
		end_of(j);
		return n;
	}
	if (take(j, "try")) {
		n = mk(j, N_TRY, block(j), NULL);
		if (take(j, "catch")) {
			if (take(j, "("))
				n->d = target(j), want(j, ")");
			n->b = block(j);
		}
		if (take(j, "finally"))
			n->c = block(j);
		return n;
	}
	if (take(j, "switch")) {
		n = mk(j, N_SWITCH, NULL, NULL);
		struct node **to = &n->b;
		want(j, "("), n->a = expr(j), want(j, ")"), want(j, "{");
		while (!j->broken && !take(j, "}")) {
			struct node *c = mk(j, N_CASE, NULL, NULL), **in = &c->b;
			if (take(j, "default"))
				c->flag = 1;
			else
				want(j, "case"), c->a = expr(j);
			want(j, ":");
			while (!j->broken && !is(j, "case") && !is(j, "default") && !is(j, "}")) {
				struct node *s = stmt(j);
				*in = s, in = &s->next;
			}
			*to = c, to = &c->next;
		}
		return n;
	}
	n = mk(j, N_EXPR, NULL, NULL);
	n->a = expr(j);
	if (n->a->type == N_NAME && is(j, ":")) {  // A label.
		struct jstr *s = n->a->s;
		next(j);
		n = stmt(j);
		n->s = s;
		return n;
	}
	end_of(j);
	return n;
}

// Running.

VAL eval(struct js *j, struct env *e, struct node *n);
static void exec(struct js *j, struct env *e, struct node *n);
VAL call(struct js *j, struct val f, struct val self, struct val *a, int n);
VAL method(struct js *j, struct val o, struct jstr *k);

static int step(struct js *j)
{
	if (++j->steps > j->most)
		die(j, "it ran for too long, perhaps a loop has no end");
	else if (j->used > j->limit)
		die(j, "it needs too much memory, perhaps a loop has no end");
	return !j->stop;
}

VAL get(struct js *j, struct val o, struct jstr *k)
{
	if (o.t == V_OBJ) {
		if (o.o->kind == O_ARRAY && k == j->a_length)
			return js_num(o.o->n);
		int hops = 0;
		for (struct jobj *x = o.o; x && hops < 100; x = x->proto, hops++) {
			struct prop *p = own(x, k);
			if (p)
				return p->v;
		}
	} else if (o.t == V_STR && k == j->a_length) {
		return js_num(letters(o.s));
	} else if (o.t <= V_NULL) {
		char t[90];
		size n = k->len < 40 ? k->len : 40;
		const char *of = o.t ? " of null" : " of undefined";
		memcpy(t, k->s, n), memcpy(t + n, of, strlen(of) + 1);
		throw2(j, "cannot read ", t);
		return UNDEF;
	}
	return method(j, o, k);
}

static int index_of(struct val k, int *at)
{
	if (k.t != V_NUM || k.n < 0 || k.n > 1e8 || k.n != (double)(int)k.n)
		return 0;
	*at = (int)k.n;
	return 1;
}

VAL get_at(struct js *j, struct val o, struct val k)
{
	int i;
	if (k.t == V_STR && (o.t == V_STR || (o.t == V_OBJ && o.o->kind == O_ARRAY)) && k.s->len && k.s->s[0] >= '0' && k.s->s[0] <= '9')
		k = js_num(js_to_num(j, k));
	if (index_of(k, &i)) {
		if (o.t == V_OBJ && o.o->kind == O_ARRAY)
			return i < o.o->n ? o.o->items[i] : UNDEF;
		if (o.t == V_STR)
			return (u32)i < letters(o.s) ? cut(j, o.s, (u32)i, (u32)i + 1) : UNDEF;
	}
	if (o.t == V_OBJ && o.o->kind == O_ARRAY && k.t == V_NUM)
		return UNDEF;
	return get(j, o, atom_of(j, str_of(j, k, 0)));
}

static void set_at(struct js *j, struct val o, struct val k, struct val v)
{
	int i;
	if (o.t <= V_NULL) {
		throw2(j, "cannot store in ", o.t ? "null" : "undefined");
		return;
	}
	if (o.t != V_OBJ)
		return;
	if (o.o->kind == O_ARRAY) {
		if (k.t == V_STR && k.s->len && k.s->s[0] >= '0' && k.s->s[0] <= '9')
			k = js_num(js_to_num(j, k));
		if (k.t == V_STR && atom_of(j, k.s) == j->a_length && v.t == V_NUM && v.n >= 0 && v.n <= 1e7) {
			while (o.o->n > (int)v.n)
				o.o->n--;
			while (o.o->n < (int)v.n && step(j))
				push(j, o.o, UNDEF);
		} else if (index_of(k, &i) && i < 10000000) {
			while (o.o->n <= i && step(j))
				push(j, o.o, UNDEF);
			if (i < o.o->n)
				o.o->items[i] = v;
		}
		return;
	}
	put(j, o.o, atom_of(j, str_of(j, k, 0)), v);
}

// Gives each name in a pattern its part of the value.
static void bind(struct js *j, struct env *e, struct node *t, struct val v, int fixed)  // Fixed: 0 let, 1 const, 2 stores in what is there.
{
	if (j->stop || !step(j))
		return;
	if (t->d && v.t == V_UNDEF)
		v = eval(j, e, t->d);
	if (t->type == N_SPREAD)
		t = t->a;
	if (t->type == N_NAME) {
		if (fixed < 2) {
			declare(j, e, t->s, v, fixed);
			return;
		}
		struct slot *s = lookup(e, t->s);
		if (s && s->fixed)
			throw2(j, "a const cannot change: ", t->s->s);
		else if (s)
			s->v = v;
		else
			declare(j, j->global, t->s, v, 0);
	} else if (t->type == N_DOT) {
		struct val o = eval(j, e, t->a);
		if (!j->stop)
			set_at(j, o, VS(t->s), v);
	} else if (t->type == N_INDEX) {
		struct val o = eval(j, e, t->a), k = j->stop ? UNDEF : eval(j, e, t->b);
		if (!j->stop)
			set_at(j, o, k, v);
	} else if (t->type == N_ARRAY || t->type == N_OBJECT) {
		int i = 0;
		if (v.t <= V_NULL) {
			js_throw(j, "nothing to take apart");
			return;
		}
		for (struct node *p = t->a; p && !j->stop; p = p->next, i++) {
			if (p->type == N_EMPTY)
				continue;
			if (p->type == N_SPREAD) {
				struct jobj *r = obj_new(j, t->type == N_ARRAY ? O_ARRAY : O_PLAIN);
				if (t->type == N_ARRAY && v.t == V_OBJ && v.o->kind == O_ARRAY)
					for (int k = i; k < v.o->n && !j->stop; k++)
						push(j, r, v.o->items[k]);
				else if (v.t == V_OBJ && v.o->kind == O_PLAIN)
					for (int k = 0; k < v.o->n && !j->stop; k++) {
						int named = 0;
						for (struct node *q = t->a; q != p; q = q->next)
							named |= q->a && q->a->s == v.o->p[k].k;
						if (!named)
							put(j, r, v.o->p[k].k, v.o->p[k].v);
					}
				bind(j, e, p, V(r), fixed);
			} else if (t->type == N_ARRAY) {
				bind(j, e, p, get_at(j, v, js_num(i)), fixed);
			} else {
				struct val k = eval(j, e, p->a), x = j->stop ? UNDEF : get_at(j, v, k);
				if (p->d && x.t == V_UNDEF)
					x = eval(j, e, p->d);
				bind(j, e, p->b, x, fixed);
			}
		}
	} else {
		js_throw(j, "nothing can be stored there");
	}
}

VAL make_fn(struct js *j, struct env *e, struct node *n)
{
	struct jobj *f = obj_new(j, O_FN);
	f->code = n, f->env = e;
	return V(f);
}

VAL call(struct js *j, struct val f, struct val self, struct val *a, int n)
{
	if (j->stop || !step(j))
		return UNDEF;
	if (f.t != V_OBJ || (f.o->kind != O_FN && f.o->kind != O_NATIVE)) {
		js_throw(j, "this is not a function");
		return UNDEF;
	}
	if (f.o->kind == O_NATIVE)
		return f.o->native(j, self.t ? self : f.o->self, a, n);
	struct node *c = f.o->code;
	if (c->type == N_CLASS) {
		js_throw(j, "a class needs new");
		return UNDEF;
	}
	if (deep(j)) {
		die(j, "a function calls itself too many times");
		return UNDEF;
	}
	struct env *e = env_new(j, f.o->env);
	e->body = 1, e->fn = !c->op, e->self = self, e->home = f.o->home;
	int i = 0;
	for (struct node *p = c->a; p && !j->stop; p = p->next, i++) {
		if (p->type == N_SPREAD) {
			struct jobj *r = obj_new(j, O_ARRAY);
			for (; i < n; i++)
				push(j, r, a[i]);
			bind(j, e, p, V(r), 0);
		} else {
			bind(j, e, p, i < n ? a[i] : UNDEF, 0);
		}
	}
	if (j->stop)
		return UNDEF;
	if (c->flag)
		return eval(j, e, c->b);
	int line = j->line;
	exec(j, e, c->b);
	if (j->stop >= STOP_THROW)
		return UNDEF;
	struct val r = j->stop == STOP_RETURN ? j->out : UNDEF;
	j->stop = GO, j->out = UNDEF, j->line = line;
	return r;
}

VAL construct(struct js *j, struct val f, struct val *a, int n);

static void init_fields(struct js *j, struct jobj *cls, struct val self)
{
	struct env *e = env_new(j, cls->env);
	e->fn = 1, e->self = self;
	for (struct node *m = cls->code->b; m && !j->stop; m = m->next)
		if (m->b && !m->flag && self.t == V_OBJ)
			put(j, self.o, m->s, m->b->type == N_EMPTY ? UNDEF : eval(j, e, m->b));
}

// Runs what a class does to make a new object: its parent's part and then its own.
static void build(struct js *j, struct jobj *cls, struct val self, struct val *a, int n)
{
	if (j->stop || !step(j))
		return;
	if (deep(j)) {
		die(j, "a function calls itself too many times");
		return;
	}
	if (cls->kind == O_FN && cls->code->type != N_CLASS) {
		call(j, V(cls), self, a, n);
		return;
	}
	if (cls->kind != O_FN)
		return;
	struct prop *own_c = NULL, *pr = own(cls, j->a_proto);
	if (pr && pr->v.t == V_OBJ)
		own_c = own(pr->v.o, j->a_constructor);
	if (!cls->code->a)
		init_fields(j, cls, self);
	if (own_c && own_c->v.t == V_OBJ)
		call(j, own_c->v, self, a, n);
	else if (cls->proto)
		build(j, cls->proto, self, a, n), init_fields(j, cls, self);
}

VAL construct(struct js *j, struct val f, struct val *a, int n)
{
	if (f.t == V_OBJ && f.o->kind == O_NATIVE)
		return call(j, f, UNDEF, a, n);
	if (f.t != V_OBJ || f.o->kind != O_FN) {
		js_throw(j, "new needs a class");
		return UNDEF;
	}
	struct prop *p = own(f.o, j->a_proto);
	struct jobj *o = obj_new(j, O_PLAIN);
	if (p && p->v.t == V_OBJ)
		o->proto = p->v.o;
	build(j, f.o, V(o), a, n);
	return V(o);
}

VAL make_class(struct js *j, struct env *e, struct node *n)
{
	struct jobj *c = obj_new(j, O_FN), *proto = obj_new(j, O_PLAIN);
	c->code = n, c->env = e;
	if (n->a) {
		struct val up = eval(j, e, n->a);
		if (j->stop)
			return UNDEF;
		if (up.t != V_OBJ || up.o->kind != O_FN) {
			js_throw(j, "extends needs a class");
			return UNDEF;
		}
		c->proto = up.o;
		struct prop *p = own(up.o, j->a_proto);
		if (p && p->v.t == V_OBJ)
			proto->proto = p->v.o;
	}
	put(j, c, j->a_proto, V(proto));
	for (struct node *m = n->b; m && !j->stop; m = m->next) {
		if (m->a) {
			struct val f = make_fn(j, e, m->a);
			f.o->home = c;
			put(j, m->flag ? c : proto, m->s, f);
		} else if (m->flag) {
			put(j, c, m->s, m->b->type == N_EMPTY ? UNDEF : eval(j, e, m->b));
		}
	}
	return V(c);
}

static struct env *fn_env(struct env *e)
{
	while (e && !e->fn)
		e = e->up;
	return e;
}

static int list_args(struct js *j, struct env *e, struct node *a, struct val **out, struct val *few, int nfew)
{
	int n = 0, cap = nfew;
	struct jobj *many = NULL;
	for (; a && !j->stop; a = a->next) {
		struct val v = a->type == N_EMPTY ? UNDEF : eval(j, e, a->type == N_SPREAD ? a->a : a);
		if (j->stop)
			break;
		int spread = a->type == N_SPREAD;
		if (!many && (n == cap || spread)) {
			many = obj_new(j, O_ARRAY);
			for (int i = 0; i < n; i++)
				push(j, many, few[i]);
		}
		if (spread && v.t == V_OBJ && v.o->kind == O_ARRAY)
			for (int i = 0; i < v.o->n && step(j); i++)
				push(j, many, v.o->items[i]);
		else if (spread && v.t == V_STR)
			for (u32 i = 0, k = letters(v.s); i < k && step(j); i++)
				push(j, many, cut(j, v.s, i, i + 1));
		else if (spread)
			js_throw(j, "only an array or a text can be spread");
		else if (many)
			push(j, many, v);
		else
			few[n] = v;
		n = many ? many->n : n + 1;
	}
	*out = many ? many->items : few;
	return n;
}

static int equal(struct js *j, struct val a, struct val b)  // ==
{
	if (a.t == b.t)
		return same(a, b);
	if (a.t <= V_NULL || b.t <= V_NULL)
		return a.t <= V_NULL && b.t <= V_NULL;
	return js_to_num(j, a) == js_to_num(j, b);
}

static int before(const struct jstr *a, const struct jstr *b)
{
	int c = memcmp(a->s, b->s, a->len < b->len ? a->len : b->len);
	return c ? c < 0 : a->len < b->len;
}

static int int32(double x)
{
	if (!(x > -9e15 && x < 9e15))
		return 0;
	return (int)(u32)(unsigned long)(long)x;
}

VAL binary_op(struct js *j, int op, struct val a, struct val b)
{
	if (op == OP_ADD && (a.t == V_STR || b.t == V_STR || a.t == V_OBJ || b.t == V_OBJ)) {
		struct jstr *p = str_of(j, a, 0), *q = str_of(j, b, 0), *s = str_room(j, (size)p->len + q->len);
		if (s == &nothing)
			return UNDEF;
		memcpy(s->s, p->s, p->len), memcpy(s->s + p->len, q->s, q->len);
		s->ascii = p->ascii && q->ascii;
		return VS(str_done(s));
	}
	if ((op == OP_LT || op == OP_GT || op == OP_LE || op == OP_GE) && a.t == V_STR && b.t == V_STR) {
		int l = before(a.s, b.s), g = before(b.s, a.s);
		return VB(op == OP_LT ? l : op == OP_GT ? g : op == OP_LE ? !g : !l);
	}
	switch (op) {
	case OP_SEQ: return VB(same(a, b));
	case OP_SNE: return VB(!same(a, b));
	case OP_EQ: return VB(equal(j, a, b));
	case OP_NE: return VB(!equal(j, a, b));
	case OP_IN: {
		int i;
		if (b.t != V_OBJ)
			return js_throw(j, "in needs an object"), UNDEF;
		if (b.o->kind == O_ARRAY)
			return VB(index_of(js_num(js_to_num(j, a)), &i) && i < b.o->n);
		return VB(own(b.o, atom_of(j, str_of(j, a, 0))) != NULL);
	}
	case OP_INSTANCE:
		if (a.t == V_OBJ && b.t == V_OBJ && b.o->kind == O_FN) {
			struct prop *p = own(b.o, j->a_proto);
			for (struct jobj *o = a.o->proto; o; o = o->proto)
				if (p && p->v.t == V_OBJ && p->v.o == o)
					return VB(1);
		}
		return VB(0);
	}
	double x = js_to_num(j, a), y = js_to_num(j, b);
	switch (op) {
	case OP_ADD: return js_num(x + y);
	case OP_SUB: return js_num(x - y);
	case OP_MUL: return js_num(x * y);
	case OP_DIV: return js_num(x / y);
	case OP_MOD: return js_num(fmod_(x, y));
	case OP_POW: return js_num(pow_d(x, y));
	case OP_LT: return VB(x < y);
	case OP_GT: return VB(x > y);
	case OP_LE: return VB(x <= y);
	case OP_GE: return VB(x >= y);
	case OP_BAND: return js_num(int32(x) & int32(y));
	case OP_BOR: return js_num(int32(x) | int32(y));
	case OP_XOR: return js_num(int32(x) ^ int32(y));
	case OP_SHL: return js_num((int)((u32)int32(x) << (int32(y) & 31)));
	case OP_SHR: return js_num(int32(x) >> (int32(y) & 31));
	case OP_USHR: return js_num((u32)int32(x) >> (int32(y) & 31));
	}
	return UNDEF;
}

VAL eval_call(struct js *j, struct env *e, struct node *n)
{
	struct val f, self = UNDEF, few[8], *a;
	struct node *t = n->a;
	if (t->type == N_SUPER) {
		struct env *fe = fn_env(e);
		int k = list_args(j, e, n->b, &a, few, 8);
		if (j->stop)
			return UNDEF;
		if (!fe || !fe->home || !fe->home->proto)
			return js_throw(j, "super has no class above"), UNDEF;
		build(j, fe->home->proto, fe->self, a, k);
		if (!j->stop)
			init_fields(j, fe->home, fe->self);
		return UNDEF;
	}
	if (t->type == N_DOT || t->type == N_INDEX) {
		if (t->a->type == N_SUPER) {
			struct env *fe = fn_env(e);
			struct prop *p = fe && fe->home && fe->home->proto ? own(fe->home->proto, j->a_proto) : NULL;
			if (!p)
				return js_throw(j, "super has no class above"), UNDEF;
			self = fe->self, f = get(j, p->v, t->s);
		} else {
			self = eval(j, e, t->a);
			if (j->stop || (self.t <= V_NULL && t->flag))
				return UNDEF;
			j->line = t->line;
			f = t->type == N_DOT ? get(j, self, t->s) : get_at(j, self, eval(j, e, t->b));
		}
	} else {
		f = eval(j, e, t);
	}
	if (j->stop || (f.t <= V_NULL && n->flag))
		return UNDEF;
	int k = list_args(j, e, n->b, &a, few, 8);
	if (j->stop)
		return UNDEF;
	j->line = n->line;
	if (f.t != V_OBJ || f.o->kind < O_FN) {
		throw2(j, t->type == N_NAME || t->type == N_DOT ? t->s->s : "this", " is not a function");
		return UNDEF;
	}
	return call(j, f, self, a, k);
}

VAL eval(struct js *j, struct env *e, struct node *n)
{
	struct val a, b;
	if (j->stop || !step(j))
		return UNDEF;
	if (deep(j)) {
		die(j, "a function calls itself too many times");
		return UNDEF;
	}
	j->line = n->line;
	switch (n->type) {
	case N_NUM: return js_num(n->num);
	case N_STR: return VS(n->s);
	case N_CONST: return (struct val){.t = n->op, .n = n->num};
	case N_NAME: {
		struct slot *s = lookup(e, n->s);
		if (!s)
			throw2(j, n->s->s, " is not defined");
		return s ? s->v : UNDEF;
	}
	case N_THIS: {
		struct env *fe = fn_env(e);
		return fe ? fe->self : UNDEF;
	}
	case N_COMMA:
		a = eval(j, e, n->a);
		return n->b ? eval(j, e, n->b) : a;
	case N_TEMPLATE: {
		struct buf t = {.j = j};
		for (struct node *p = n->a; p && !j->stop; p = p->next) {
			struct jstr *s = str_of(j, eval(j, e, p), 0);
			add(&t, s->s, s->len);
		}
		return VS(buf_str(&t));
	}
	case N_ARRAY: {
		struct val few[8], *items;
		int k = list_args(j, e, n->a, &items, few, 8);
		struct jobj *o = obj_new(j, O_ARRAY);
		for (int i = 0; i < k && !j->stop; i++)
			push(j, o, items[i]);
		return V(o);
	}
	case N_OBJECT: {
		struct jobj *o = obj_new(j, O_PLAIN);
		for (struct node *p = n->a; p && !j->stop; p = p->next) {
			if (p->type == N_SPREAD) {
				a = eval(j, e, p->a);
				for (int i = 0; a.t == V_OBJ && a.o->kind == O_PLAIN && i < a.o->n; i++)
					put(j, o, a.o->p[i].k, a.o->p[i].v);
				continue;
			}
			a = eval(j, e, p->a);
			b = eval(j, e, p->b);
			if (!j->stop)
				put(j, o, atom_of(j, str_of(j, a, 0)), b);
		}
		return V(o);
	}
	case N_FN:
		return make_fn(j, e, n);
	case N_CLASS:
		return make_class(j, e, n);
	case N_CALL:
		return eval_call(j, e, n);
	case N_NEW: {
		struct val few[8], *args_;
		a = eval(j, e, n->a);
		int k = list_args(j, e, n->b, &args_, few, 8);
		return j->stop ? UNDEF : construct(j, a, args_, k);
	}
	case N_DOT:
		a = eval(j, e, n->a);
		if (j->stop || (n->flag && a.t <= V_NULL))
			return UNDEF;
		j->line = n->line;
		return get(j, a, n->s);
	case N_INDEX:
		a = eval(j, e, n->a);
		if (j->stop || (n->flag && a.t <= V_NULL))
			return UNDEF;
		b = eval(j, e, n->b);
		return j->stop ? UNDEF : get_at(j, a, b);
	case N_UNARY:
		a = eval(j, e, n->a);
		if (j->stop)
			return UNDEF;
		return n->op == '!' ? VB(!js_true(a)) : n->op == '-' ? js_num(-js_to_num(j, a)) : n->op == '+' ? js_num(js_to_num(j, a)) :
		       n->op == '~' ? js_num(~int32(js_to_num(j, a))) : UNDEF;
	case N_TYPEOF:
		if (n->a->type == N_NAME && !lookup(e, n->a->s))
			return VS(lit(j, "undefined"));
		a = eval(j, e, n->a);
		return VS(lit(j, a.t == V_UNDEF ? "undefined" : a.t == V_BOOL ? "boolean" : a.t == V_NUM ? "number" : a.t == V_STR ? "string" :
			      a.t == V_OBJ && a.o->kind >= O_FN ? "function" : "object"));
	case N_DELETE:
		if (n->a->type == N_DOT || n->a->type == N_INDEX) {
			a = eval(j, e, n->a->a);
			b = n->a->type == N_DOT ? VS(n->a->s) : eval(j, e, n->a->b);
			struct prop *p = !j->stop && a.t == V_OBJ ? own(a.o, atom_of(j, str_of(j, b, 0))) : NULL;
			if (p) {
				memmove(p, p + 1, (size)(a.o->p + a.o->n - p - 1) * sizeof *p);
				a.o->n--;
			}
		}
		return VB(1);
	case N_AND: case N_OR: case N_NULLISH:
		a = eval(j, e, n->a);
		if (j->stop || (n->type == N_AND ? !js_true(a) : n->type == N_OR ? js_true(a) : a.t > V_NULL))
			return a;
		return eval(j, e, n->b);
	case N_COND:
		a = eval(j, e, n->a);
		return j->stop ? UNDEF : eval(j, e, js_true(a) ? n->b : n->c);
	case N_BIN:
		a = eval(j, e, n->a), b = eval(j, e, n->b);
		return j->stop ? UNDEF : binary_op(j, n->op, a, b);
	case N_UPDATE:
	case N_ASSIGN: {
		struct node *t = n->a;
		int up = n->type == N_UPDATE;
		if (!up && !n->op) {
			b = eval(j, e, n->b);
			if (!j->stop)
				bind(j, e, t, b, 2);
			return b;
		}
		if (t->type != N_NAME && t->type != N_DOT && t->type != N_INDEX)
			return js_throw(j, "nothing can be stored there"), UNDEF;
		// The place is worked out once, and then read and written.
		struct val o = UNDEF, k = UNDEF, old;
		if (t->type == N_NAME)
			old = eval(j, e, t);
		else
			o = eval(j, e, t->a), k = t->type == N_DOT ? VS(t->s) : j->stop ? UNDEF : eval(j, e, t->b), old = j->stop ? UNDEF : get_at(j, o, k);
		if (j->stop)
			return UNDEF;
		if (up) {
			old = js_num(js_to_num(j, old));
			b = js_num(old.n + n->op);
		} else if (n->op == OP_AND || n->op == OP_OR || n->op == OP_NUL) {
			if (n->op == OP_AND ? !js_true(old) : n->op == OP_OR ? js_true(old) : old.t > V_NULL)
				return old;
			b = eval(j, e, n->b);
		} else {
			a = eval(j, e, n->b);
			b = j->stop ? UNDEF : binary_op(j, n->op, old, a);
		}
		if (j->stop)
			return UNDEF;
		if (t->type == N_NAME)
			bind(j, e, t, b, 2);
		else
			set_at(j, o, k, b);
		return up && n->flag ? old : b;
	}
	case N_SPREAD: case N_SUPER: case N_PAIR:
		js_throw(j, "this cannot stand here");
	}
	return UNDEF;
}

static void hoist(struct js *j, struct env *e, struct node *n)
{
	for (; n && !j->stop; n = n->next)
		if (n->type == N_LET && n->flag == 2)
			declare(j, e, n->a->a->s, make_fn(j, e, n->a->b), 0);
}

static void run_list(struct js *j, struct env *e, struct node *n)
{
	hoist(j, e, n);
	for (; n && !j->stop; n = n->next)
		exec(j, e, n);
}

// After the inside of a loop: false when the loop is over.
static int again(struct js *j, const struct node *loop)
{
	if (j->stop == GO)
		return step(j);
	if (j->stop > STOP_CONTINUE || (j->label && j->label != loop->s))
		return 0;
	int go = j->stop == STOP_CONTINUE;
	j->stop = GO, j->label = NULL;
	return go;
}

static void exec(struct js *j, struct env *e, struct node *n)
{
	struct val v;
	if (j->stop || !step(j))
		return;
	if (deep(j)) {
		die(j, "a function calls itself too many times");
		return;
	}
	j->line = n->line;
	switch (n->type) {
	case N_EXPR:
		eval(j, e, n->a);
		break;
	case N_LET:
		if (n->flag == 2)
			break;
		for (struct node *p = n->a; p && !j->stop; p = p->next) {
			struct env *to = e;
			while (n->op && to->up && !to->body)  // A var belongs to the function around it.
				to = to->up;
			if (n->op && !p->b) {
				if (p->a->type == N_NAME && !lookup(to, p->a->s))
					declare(j, to, p->a->s, UNDEF, 0);
				continue;
			}
			v = p->b ? eval(j, e, p->b) : UNDEF;
			if (!j->stop)
				bind(j, to, p->a, v, n->flag);
		}
		break;
	case N_BLOCK:
		run_list(j, n->flag ? env_new(j, e) : e, n->a);
		break;
	case N_IF:
		v = eval(j, e, n->a);
		if (!j->stop && js_true(v))
			exec(j, e, n->b);
		else if (!j->stop && n->c)
			exec(j, e, n->c);
		break;
	case N_WHILE:
		while (v = eval(j, e, n->a), !j->stop && js_true(v)) {
			exec(j, e, n->b);
			if (!again(j, n))
				break;
		}
		break;
	case N_DO:
		do {
			exec(j, e, n->b);
			if (!again(j, n))
				break;
			v = eval(j, e, n->a);
		} while (!j->stop && js_true(v));
		break;
	case N_FOR: {
		struct env *o = env_new(j, e);
		if (n->a)
			exec(j, o, n->a);
		while (!j->stop) {
			if (n->c && (v = eval(j, o, n->c), j->stop || !js_true(v)))
				break;
			// Each turn has its own variables, so a function made in it keeps them.
			struct env *turn = env_new(j, e);
			for (int i = 0; i < o->n && !j->stop; i++)
				declare(j, turn, o->s[i].k, o->s[i].v, o->s[i].fixed);
			exec(j, turn, n->b);
			if (!again(j, n))
				break;
			o = env_new(j, e);
			for (int i = 0; i < turn->n && !j->stop; i++)
				declare(j, o, turn->s[i].k, turn->s[i].v, turn->s[i].fixed);
			if (n->d)
				eval(j, o, n->d);
		}
		break;
	}
	case N_FOR_OF: case N_FOR_IN:
		v = eval(j, e, n->c);
		if (j->stop)
			break;
		if (v.t <= V_NULL || (n->type == N_FOR_OF && v.t != V_STR && (v.t != V_OBJ || v.o->kind != O_ARRAY))) {
			if (n->type == N_FOR_OF)
				js_throw(j, "for needs an array or a text");
			break;
		}
		for (int i = 0;; i++) {
			struct val item;
			if (v.t == V_STR ? (u32)i >= letters(v.s) : v.t != V_OBJ || i >= v.o->n)
				break;
			if (n->type == N_FOR_OF)
				item = get_at(j, v, js_num(i));
			else
				item = v.t == V_OBJ && v.o->kind != O_ARRAY ? VS(v.o->p[i].k) : VS(str_of(j, js_num(i), 0));
			struct env *turn = env_new(j, e);
			bind(j, turn, n->a, item, n->flag);
			exec(j, turn, n->b);
			if (!again(j, n))
				break;
		}
		break;
	case N_RETURN:
		v = n->a ? eval(j, e, n->a) : UNDEF;
		if (!j->stop)
			j->out = v, j->stop = STOP_RETURN;
		break;
	case N_BREAK: case N_CONTINUE:
		j->label = n->s, j->stop = n->type == N_BREAK ? STOP_BREAK : STOP_CONTINUE;
		break;
	case N_THROW:
		v = eval(j, e, n->a);
		if (!j->stop)
			j->failed = n->line, j->out = v, j->stop = STOP_THROW;
		break;
	case N_TRY:
		exec(j, e, n->a);
		if (j->stop == STOP_THROW && n->b) {
			struct env *c = env_new(j, e);
			v = j->out, j->stop = GO, j->out = UNDEF;
			if (n->d)
				bind(j, c, n->d, v, 0);
			exec(j, c, n->b);
		}
		if (n->c && j->stop != STOP_DEAD) {
			int stop = j->stop;
			struct jstr *label = j->label;
			v = j->out, j->stop = GO;
			exec(j, e, n->c);
			if (!j->stop)
				j->stop = stop, j->out = v, j->label = label;
		}
		break;
	case N_SWITCH: {
		struct env *in = env_new(j, e);
		struct node *hit = NULL;
		v = eval(j, e, n->a);
		for (struct node *c = n->b; c && !j->stop && !hit; c = c->next)
			if (c->a && same(v, eval(j, in, c->a)))
				hit = c;
		for (struct node *c = n->b; c && !hit; c = c->next)
			if (c->flag)
				hit = c;
		for (; hit && !j->stop; hit = hit->next)
			run_list(j, in, hit->b);
		if (j->stop == STOP_BREAK && (!j->label || j->label == n->s))
			j->stop = GO, j->label = NULL;
		break;
	}
	}
	if (n->s && n->type == N_BLOCK && j->stop == STOP_BREAK && j->label == n->s)
		j->stop = GO, j->label = NULL;
}

// What values can do.

#define A(i) ((i) < n ? a[i] : UNDEF)
#define NUM(i) js_to_num(j, A(i))
static int place(struct js *j, struct val v, int len, int other)  // An index that may count from the end.
{
	if (v.t == V_UNDEF)
		return other;
	double d = js_to_num(j, v);
	d = d != d ? 0 : d < 0 ? d + len : d;
	return d < 0 ? 0 : d > len ? len : (int)d;
}

static int less(struct js *j, struct val f, struct val a, struct val b)
{
	if (f.t == V_OBJ) {
		struct val two[2] = {a, b};
		return js_to_num(j, call(j, f, UNDEF, two, 2)) <= 0;
	}
	return !before(str_of(j, b, 0), str_of(j, a, 0));
}

static void sort(struct js *j, struct jobj *o, struct val f)  // Merging, so equal ones stay in order.
{
	int n = o->n;
	struct jobj *t = obj_new(j, O_ARRAY), *from = obj_new(j, O_ARRAY);
	for (int i = 0; i < n && !j->stop; i++)
		push(j, t, UNDEF), push(j, from, o->items[i]);
	for (int w = 1; w < n && !j->stop; w *= 2) {
		for (int i = 0; i < n && !j->stop; i += 2 * w) {
			int a = i, m = i + w < n ? i + w : n, b = m, e = i + 2 * w < n ? i + 2 * w : n;
			for (int k = i; k < e && !j->stop; k++)
				t->items[k] = a < m && (b >= e || less(j, f, from->items[a], from->items[b])) ? from->items[a++] : from->items[b++];
		}
		struct jobj *x = t;
		t = from, from = x;
	}
	for (int i = 0; i < n && i < o->n && !j->stop; i++)
		o->items[i] = from->items[i];
}

enum { M_push, M_pop, M_shift, M_unshift, M_slice, M_splice, M_concat, M_join, M_indexOf, M_includes, M_find, M_findIndex, M_filter, M_map, M_forEach,
	M_reduce, M_some, M_every, M_sort, M_reverse, M_fill, M_flat, M_at, M_lastIndexOf, M_ARRAYS, M_charAt = M_ARRAYS, M_charCodeAt, M_codePointAt, M_split, M_substring,
	M_substr, M_toUpperCase, M_toLowerCase, M_trim, M_padStart, M_padEnd, M_repeat, M_replace, M_replaceAll, M_startsWith, M_endsWith, M_STRINGS,
	M_toFixed = M_STRINGS, M_toString, M_toLocaleString, M_hasOwnProperty, M_call, M_COUNT };
static const char *const NAMES[M_COUNT] = {"push", "pop", "shift", "unshift", "slice", "splice", "concat", "join", "indexOf", "includes", "find", "findIndex",
	"filter", "map", "forEach", "reduce", "some", "every", "sort", "reverse", "fill", "flat", "at", "lastIndexOf", "charAt", "charCodeAt", "codePointAt", "split", "substring",
	"substr", "toUpperCase", "toLowerCase", "trim", "padStart", "padEnd", "repeat", "replace", "replaceAll", "startsWith", "endsWith",
	"toFixed", "toString", "toLocaleString", "hasOwnProperty", "call"};

VAL on_array(struct js *j, int m, struct jobj *o, struct val *a, int n)
{
	struct jobj *r;
	struct val v = UNDEF;
	int len = o->n;
	switch (m) {
	case M_push:
		for (int i = 0; i < n; i++)
			push(j, o, a[i]);
		return js_num(o->n);
	case M_pop:
		return o->n ? o->items[--o->n] : UNDEF;
	case M_shift:
		if (!o->n)
			return UNDEF;
		v = o->items[0];
		memmove(o->items, o->items + 1, (size)--o->n * sizeof v);
		return v;
	case M_unshift:
		for (int i = 0; i < n; i++)
			push(j, o, UNDEF);
		if (o->n != len + n)
			return UNDEF;
		if (len)
			memmove(o->items + n, o->items, (size)len * sizeof v);
		for (int i = 0; i < n; i++)
			o->items[i] = a[i];
		return js_num(o->n);
	case M_slice: {
		int from = place(j, A(0), len, 0), to = place(j, A(1), len, len);
		r = obj_new(j, O_ARRAY);
		for (int i = from; i < to && !j->stop; i++)
			push(j, r, o->items[i]);
		return V(r);
	}
	case M_splice: {
		int from = place(j, A(0), len, 0), del = n < 2 ? len - from : (int)NUM(1), more = n > 2 ? n - 2 : 0;
		del = del < 0 ? 0 : del > len - from ? len - from : del;
		r = obj_new(j, O_ARRAY);
		for (int i = 0; i < del && !j->stop; i++)
			push(j, r, o->items[from + i]);
		for (int i = del; i < more && !j->stop; i++)
			push(j, o, UNDEF);
		if (j->stop || !o->items)
			return V(r);
		memmove(o->items + from + more, o->items + from + del, (size)(len - from - del) * sizeof v);
		for (int i = 0; i < more; i++)
			o->items[from + i] = a[i + 2];
		o->n = len - del + more;
		return V(r);
	}
	case M_concat:
		r = obj_new(j, O_ARRAY);
		for (int i = 0; i < len && !j->stop; i++)
			push(j, r, o->items[i]);
		for (int k = 0; k < n; k++)
			if (a[k].t == V_OBJ && a[k].o->kind == O_ARRAY)
				for (int i = 0; i < a[k].o->n && !j->stop; i++)
					push(j, r, a[k].o->items[i]);
			else
				push(j, r, a[k]);
		return V(r);
	case M_join: {
		struct buf b = {.j = j};
		struct jstr *sep = n && a[0].t ? str_of(j, a[0], 0) : lit(j, ",");
		for (int i = 0; i < o->n && !j->stop; i++) {
			struct jstr *s = o->items[i].t > V_NULL ? str_of(j, o->items[i], 0) : j->a_empty;
			if (i)
				add(&b, sep->s, sep->len);
			add(&b, s->s, s->len);
		}
		return VS(buf_str(&b));
	}
	case M_indexOf: case M_includes:
		for (int i = 0; i < o->n; i++)
			if (same(o->items[i], A(0)))
				return m == M_includes ? VB(1) : js_num(i);
		return m == M_includes ? VB(0) : js_num(-1);
	case M_lastIndexOf:
		for (int i = o->n; i--;)
			if (same(o->items[i], A(0)))
				return js_num(i);
		return js_num(-1);
	case M_find: case M_findIndex: case M_filter: case M_map: case M_forEach: case M_some: case M_every:
		r = m == M_filter || m == M_map ? obj_new(j, O_ARRAY) : NULL;
		for (int i = 0; i < o->n && i < len && !j->stop; i++) {
			struct val item = o->items[i], three[3] = {item, js_num(i), V(o)};
			v = call(j, A(0), UNDEF, three, 3);
			if (j->stop)
				return UNDEF;
			if (m == M_map)
				push(j, r, v);
			else if (m == M_filter && js_true(v))
				push(j, r, item);
			else if (m == M_find && js_true(v))
				return item;
			else if (m == M_findIndex && js_true(v))
				return js_num(i);
			else if ((m == M_some && js_true(v)) || (m == M_every && !js_true(v)))
				return VB(m == M_some);
		}
		return r ? V(r) : m == M_findIndex ? js_num(-1) : m == M_some ? VB(0) : m == M_every ? VB(1) : UNDEF;
	case M_reduce: {
		int i = 0;
		if (n < 2 && !o->n)
			return js_throw(j, "reduce of an empty array needs a start"), UNDEF;
		v = n > 1 ? a[1] : o->items[i++];
		for (; i < o->n && !j->stop; i++) {
			struct val four[4] = {v, o->items[i], js_num(i), V(o)};
			v = call(j, A(0), UNDEF, four, 4);
		}
		return v;
	}
	case M_sort:
		sort(j, o, A(0));
		return V(o);
	case M_reverse:
		for (int i = 0, k = o->n - 1; i < k; i++, k--)
			v = o->items[i], o->items[i] = o->items[k], o->items[k] = v;
		return V(o);
	case M_fill:
		for (int i = place(j, A(1), len, 0), to = place(j, A(2), len, len); i < to; i++)
			o->items[i] = A(0);
		return V(o);
	case M_flat:
		r = obj_new(j, O_ARRAY);
		for (int i = 0; i < o->n && !j->stop; i++)
			if (o->items[i].t == V_OBJ && o->items[i].o->kind == O_ARRAY)
				for (int k = 0; k < o->items[i].o->n && step(j); k++)
					push(j, r, o->items[i].o->items[k]);
			else
				push(j, r, o->items[i]);
		return V(r);
	case M_at: {
		int i = (int)NUM(0);
		i += i < 0 ? o->n : 0;
		return i >= 0 && i < o->n ? o->items[i] : UNDEF;
	}
	}
	return UNDEF;
}

static int find_in(const struct jstr *s, const struct jstr *t, u32 from)  // In bytes.
{
	for (u32 i = from; i + t->len <= s->len; i++)
		if (!memcmp(s->s + i, t->s, t->len))
			return (int)i;
	return -1;
}

static u32 code_at(const struct jstr *s, u32 i)
{
	const u8 *p = (const u8 *)s->s + i;
	u32 c = p[0];
	if (c >= 0xF0 && i + 3 < s->len)
		return (c & 7) << 18 | (u32)(p[1] & 63) << 12 | (u32)(p[2] & 63) << 6 | (p[3] & 63);
	if (c >= 0xE0 && i + 2 < s->len)
		return (c & 15) << 12 | (u32)(p[1] & 63) << 6 | (p[2] & 63);
	return c >= 0xC0 && i + 1 < s->len ? (c & 31) << 6 | (p[1] & 63) : c;
}

static struct jstr *cased(struct js *j, const struct jstr *s, int up)  // Latin and Turkish letters.
{
	struct buf b = {.j = j};
	for (u32 i = 0; i < s->len;) {
		char t[4];
		u32 c = code_at(s, i), w = utf8(t, c);
		if (up)
			c = (c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) ? c - 32 : c == 0x131 ? 'I' : (c == 0x11F || c == 0x15F) ? c - 1 : c;
		else
			c = (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c == 0x130 ? 'i' : (c == 0x11E || c == 0x15E) ? c + 1 : c;
		add(&b, t, utf8(t, c));
		i += w;
	}
	return buf_str(&b);
}

VAL on_string(struct js *j, int m, struct jstr *s, struct val *a, int n)
{
	int len = (int)letters(s);
	struct jstr *t = n ? str_of(j, a[0], 0) : j->a_empty;
	struct buf b = {.j = j};
	switch (m) {
	case M_charAt: case M_at: {
		int i = n ? (int)NUM(0) : 0;
		i += m == M_at && i < 0 ? len : 0;
		return i >= 0 && i < len ? cut(j, s, (u32)i, (u32)i + 1) : m == M_at ? UNDEF : VS(j->a_empty);
	}
	case M_charCodeAt: case M_codePointAt: {
		int i = n ? (int)NUM(0) : 0;
		return i >= 0 && i < len ? js_num(code_at(s, byte_at(s, (u32)i))) : js_num(__builtin_nan(""));
	}
	case M_slice: case M_substring: case M_substr: {
		int from = place(j, A(0), len, 0), to = place(j, A(1), len, len);
		if (m == M_substring) {
			from = NUM(0) > 0 ? from : 0, to = n > 1 && !(NUM(1) > 0) ? 0 : to;
			if (from > to)
				m = from, from = to, to = m;
		} else if (m == M_substr && n > 1) {
			to = NUM(1) > len - from ? len : from + (NUM(1) > 0 ? (int)NUM(1) : 0);
		}
		return cut(j, s, (u32)from, (u32)(to > from ? to : from));
	}
	case M_concat:
		return binary_op(j, OP_ADD, VS(s), VS(t));
	case M_indexOf: case M_includes: case M_lastIndexOf: {
		int i = -1;
		if (m == M_lastIndexOf)
			for (int k = -1; (k = find_in(s, t, (u32)(k + 1))) >= 0 && step(j);)
				i = k;
		else
			i = find_in(s, t, n > 1 ? byte_at(s, (u32)place(j, a[1], len, 0)) : 0);
		if (m == M_includes)
			return VB(i >= 0);
		int k = 0;
		for (int q = 0; q < i; q++)
			k += (s->s[q] & 0xC0) != 0x80;
		return js_num(i < 0 ? -1 : k);
	}
	case M_startsWith: return VB(t->len <= s->len && !memcmp(s->s, t->s, t->len));
	case M_endsWith: return VB(t->len <= s->len && !memcmp(s->s + s->len - t->len, t->s, t->len));
	case M_split: {
		struct jobj *r = obj_new(j, O_ARRAY);
		if (!n || !t->len) {
			for (int i = 0; n && i < len && step(j); i++)
				push(j, r, cut(j, s, (u32)i, (u32)i + 1));
			if (!n)
				push(j, r, VS(s));
			return V(r);
		}
		u32 from = 0;
		for (int k; (k = find_in(s, t, from)) >= 0 && step(j); from = (u32)k + t->len)
			push(j, r, VS(str_new(j, s->s + from, (u32)k - from)));
		push(j, r, VS(str_new(j, s->s + from, s->len - from)));
		return V(r);
	}
	case M_toUpperCase: return VS(cased(j, s, 1));
	case M_toLowerCase: return VS(cased(j, s, 0));
	case M_trim: {
		u32 x = 0, y = s->len;
		while (x < y && (u8)s->s[x] <= ' ')
			x++;
		while (y > x && (u8)s->s[y - 1] <= ' ')
			y--;
		return VS(str_new(j, s->s + x, y - x));
	}
	case M_padStart: case M_padEnd: case M_repeat: {
		struct jstr *with = m == M_repeat ? s : n > 1 ? str_of(j, a[1], 0) : lit(j, " ");
		double want_ = NUM(0);
		int k = want_ > 1e6 ? 1000000 : want_ > 0 ? (int)want_ : 0, w = (int)letters(with);
		if (m == M_padEnd)
			add(&b, s->s, s->len);
		if (m == M_repeat)
			for (; k-- && step(j);)
				add(&b, s->s, s->len);
		else if (w)
			for (int i = 0; i < k - len && step(j); i++) {
				u32 x = byte_at(with, (u32)(i % w)), y = byte_at(with, (u32)(i % w) + 1);
				add(&b, with->s + x, y - x);
			}
		if (m == M_padStart)
			add(&b, s->s, s->len);
		return VS(buf_str(&b));
	}
	case M_replace: case M_replaceAll: {
		u32 from = 0;
		for (int k; t->len && (k = find_in(s, t, from)) >= 0 && step(j);) {
			struct val one = VS(t), with = A(1);
			struct jstr *x = str_of(j, with.t == V_OBJ && with.o->kind >= O_FN ? call(j, with, UNDEF, &one, 1) : with, 0);
			add(&b, s->s + from, (u32)k - from), add(&b, x->s, x->len);
			from = (u32)k + t->len;
			if (m == M_replace)
				break;
		}
		add(&b, s->s + from, s->len - from);
		return VS(buf_str(&b));
	}
	}
	return UNDEF;
}

// All methods are one native function for each name, which looks at what it is called on.
VAL run_method(struct js *j, int m, struct val self, struct val *a, int n)
{
	if (!step(j))
		return UNDEF;
	if (self.t == V_OBJ && self.o->kind == O_ARRAY && m < M_ARRAYS)
		return on_array(j, m, self.o, a, n);
	if (self.t == V_STR && m < M_STRINGS)
		return on_string(j, m, self.s, a, n);
	if (m == M_toFixed && self.t == V_NUM) {
		char t[400];
		int d = n ? (int)NUM(0) : 0;
		return VS(str_new(j, t, (size)put_num(t, self.n, d < 0 ? 0 : d > 15 ? 15 : d)));
	}
	if (m == M_toString && self.t == V_NUM && n && NUM(0) >= 2 && NUM(0) <= 36 && NUM(0) != 10) {
		char t[80];
		int at = 79, base = (int)NUM(0);
		double v = floor_(self.n < 0 ? -self.n : self.n);
		do
			t[at--] = "0123456789abcdefghijklmnopqrstuvwxyz"[(int)fmod_(v, base)], v = floor_(v / base);
		while (v > 0 && at > 0);
		if (self.n < 0)
			t[at--] = '-';
		return VS(str_new(j, t + at + 1, (size)(79 - at)));
	}
	if (m == M_toString || m == M_toLocaleString)
		return VS(str_of(j, self, 0));
	if (m == M_hasOwnProperty && self.t == V_OBJ)
		return VB(n && own(self.o, atom_of(j, str_of(j, a[0], 0))) != NULL);
	if (m == M_call && self.t == V_OBJ)
		return call(j, self, A(0), a + (n > 0), n > 0 ? n - 1 : 0);
	throw2(j, NAMES[m], " cannot be used on this");
	return UNDEF;
}
#define M(i) VAL m##i(struct js *j, struct val s, struct val *a, int n) { return run_method(j, i, s, a, n); }
#define TEN(x) M(x##0) M(x##1) M(x##2) M(x##3) M(x##4) M(x##5) M(x##6) M(x##7) M(x##8) M(x##9)
M(0) M(1) M(2) M(3) M(4) M(5) M(6) M(7) M(8) M(9) TEN(1) TEN(2) TEN(3) M(40) M(41) M(42) M(43) M(44)
#define TENS(x) m##x##0, m##x##1, m##x##2, m##x##3, m##x##4, m##x##5, m##x##6, m##x##7, m##x##8, m##x##9
static js_fn *const METHODS[] = {m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, TENS(1), TENS(2), TENS(3), m40, m41, m42, m43, m44};
_Static_assert(sizeof METHODS / sizeof *METHODS == M_COUNT, "one function for each method");

VAL method(struct js *j, struct val o, struct jstr *k)
{
	struct prop *p = own(j->array_proto, k);  // Holds the methods of all kinds.
	if (!p || o.t <= V_NULL)
		return UNDEF;
	int m = 0;
	while (METHODS[m] != p->v.o->native)
		m++;
	int ok = o.t == V_STR ? m < M_STRINGS && !(m < M_ARRAYS && m != M_slice && m != M_indexOf && m != M_includes && m != M_concat && m != M_at && m != M_lastIndexOf) :
		 o.t == V_OBJ && o.o->kind == O_ARRAY ? m < M_ARRAYS : 0;
	if (ok || m == M_toString || m == M_toLocaleString || (m == M_toFixed && o.t == V_NUM) || (o.t == V_OBJ && (m == M_hasOwnProperty || (m == M_call && o.o->kind >= O_FN))))
		return p->v;
	return UNDEF;
}

// What every program finds: Math, Object, Array and the like.

#define FN(name) VAL f_##name(struct js *j, struct val self, struct val *a, int n)
#define UNUSED (void)j, (void)self, (void)a, (void)n
#define MATH(name, e) FN(name) { UNUSED; double x = NUM(0); return js_num(e); }
MATH(floor, floor_(x)) MATH(ceil, -floor_(-x)) MATH(round, floor_(x + .5)) MATH(trunc, x < 0 ? -floor_(-x) : floor_(x)) MATH(abs, x < 0 ? -x : x)
MATH(sin, js_sin(x)) MATH(cos, js_cos(x)) MATH(tan, js_sin(x) / js_cos(x)) MATH(atan, atan_d(x)) MATH(sqrt, __builtin_sqrt(x))
MATH(exp, exp_d(x)) MATH(log, log_d(x)) MATH(log10, log_d(x) / 2.30258509299404568402) MATH(log2, log_d(x) / 0.69314718055994530942)
MATH(sign, x > 0 ? 1 : x < 0 ? -1 : x) MATH(cbrt, x < 0 ? -pow_d(-x, 1.0 / 3) : pow_d(x, 1.0 / 3))
MATH(asin, atan2_d(x, __builtin_sqrt(1 - x * x))) MATH(acos, atan2_d(__builtin_sqrt(1 - x * x), x))
FN(atan2) { UNUSED; return js_num(atan2_d(NUM(0), NUM(1))); }
FN(pow) { UNUSED; return js_num(pow_d(NUM(0), NUM(1))); }
FN(max) { UNUSED; double m = -__builtin_inf(); for (int i = 0; i < n; i++) { double x = NUM(i); m = x > m || x != x ? x : m; } return js_num(m); }
FN(min) { UNUSED; double m = __builtin_inf(); for (int i = 0; i < n; i++) { double x = NUM(i); m = x < m || x != x ? x : m; } return js_num(m); }
FN(hypot) { UNUSED; double s = 0; for (int i = 0; i < n; i++) { double x = NUM(i); s += x * x; } return js_num(__builtin_sqrt(s)); }
FN(String) { UNUSED; return VS(n ? str_of(j, a[0], 0) : j->a_empty); }
FN(Number) { UNUSED; return js_num(n ? NUM(0) : 0); }
FN(Boolean) { UNUSED; return VB(n && js_true(a[0])); }
FN(isNaN) { UNUSED; double x = NUM(0); return VB(x != x); }
FN(isFinite) { UNUSED; double x = NUM(0); return VB(x - x == 0); }
FN(isInteger) { UNUSED; return VB(n && a[0].t == V_NUM && a[0].n - a[0].n == 0 && floor_(a[0].n) == a[0].n); }
FN(isArray) { UNUSED; return VB(n && a[0].t == V_OBJ && a[0].o->kind == O_ARRAY); }
FN(parseFloat)
{
	UNUSED;
	struct jstr *s = str_of(j, A(0), 0);
	const char *p = s->s, *e = p + s->len, *q;
	while (p < e && (u8)*p <= ' ')
		p++;
	int neg = p < e && *p == '-';
	p += p < e && (*p == '-' || *p == '+');
	q = p;
	while (q < e && ((*q >= '0' && *q <= '9') || *q == '.'))
		q++;
	if (q == p || (*p == '.' && q == p + 1))
		return js_num(__builtin_nan(""));
	double v = read_num(p, e - p > 1 && *p == '0' && letter((u8)p[1]) ? p + 1 : e, &q);
	return js_num(neg ? -v : v);
}
FN(parseInt)
{
	double base = n > 1 ? NUM(1) : 10;
	if (base != 10 && base >= 2 && base <= 36) {
		struct jstr *s = str_of(j, A(0), 0);
		double v = 0;
		u32 i = 0;
		for (; i < s->len; i++) {
			int c = s->s[i] | 32, d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : 99;
			if (d >= base)
				break;
			v = v * base + d;
		}
		return js_num(i ? v : __builtin_nan(""));
	}
	double v = f_parseFloat(j, self, a, n).n;
	return js_num(v < 0 ? -floor_(-v) : floor_(v));
}
FN(Array)
{
	UNUSED;
	struct jobj *o = obj_new(j, O_ARRAY);
	if (n == 1 && a[0].t == V_NUM)
		for (int i = 0; i < a[0].n && step(j); i++)
			push(j, o, UNDEF);
	else
		for (int i = 0; i < n; i++)
			push(j, o, a[i]);
	return V(o);
}
FN(from)
{
	UNUSED;
	struct jobj *o = obj_new(j, O_ARRAY);
	struct val s = A(0), l = s.t == V_NULL || s.t == V_UNDEF ? js_num(0) : get(j, s, j->a_length);
	int len = l.t == V_NUM && l.n > 0 ? (l.n > 1e7 ? 10000000 : (int)l.n) : 0;
	for (int i = 0; i < len && step(j); i++) {
		struct val two[2] = {s.t == V_STR || s.o->kind == O_ARRAY ? get_at(j, s, js_num(i)) : UNDEF, js_num(i)};
		push(j, o, n > 1 ? call(j, a[1], UNDEF, two, 2) : two[0]);
	}
	return V(o);
}
VAL listed(struct js *j, struct val *a, int n, int what)
{
	struct jobj *r = obj_new(j, O_ARRAY);
	if (n && a[0].t == V_OBJ)
		for (int i = 0; i < a[0].o->n && step(j); i++) {
			int array = a[0].o->kind == O_ARRAY;
			struct val k = array ? VS(str_of(j, js_num(i), 0)) : VS(a[0].o->p[i].k), v = array ? a[0].o->items[i] : a[0].o->p[i].v;
			if (what == 2) {
				struct jobj *two = obj_new(j, O_ARRAY);
				push(j, two, k), push(j, two, v);
				v = V(two);
			}
			push(j, r, what ? v : k);
		}
	return V(r);
}
FN(keys) { UNUSED; return listed(j, a, n, 0); }
FN(values) { UNUSED; return listed(j, a, n, 1); }
FN(entries) { UNUSED; return listed(j, a, n, 2); }
FN(assign)
{
	UNUSED;
	for (int k = 1; k < n && a[0].t == V_OBJ; k++)
		for (int i = 0; a[k].t == V_OBJ && a[k].o->kind == O_PLAIN && i < a[k].o->n && step(j); i++)
			put(j, a[0].o, a[k].o->p[i].k, a[k].o->p[i].v);
	return A(0);
}
FN(freeze) { UNUSED; return A(0); }
FN(Error) { UNUSED; struct val o = js_object(j); put(j, o.o, j->a_message, VS(n ? str_of(j, a[0], 0) : j->a_empty)); return o; }
FN(fromCharCode)
{
	UNUSED;
	struct buf b = {.j = j};
	for (int i = 0; i < n; i++) {
		char t[4];
		add(&b, t, utf8(t, (u32)int32(NUM(i))));
	}
	return VS(buf_str(&b));
}
FN(stringify);
static void to_json(struct js *j, struct buf *b, struct val v, int depth)
{
	if (v.t == V_STR) {
		add(b, "\"", 1);
		for (u32 i = 0; i < v.s->len; i++) {
			char c = v.s->s[i];
			if (c == '"' || c == '\\')
				add(b, "\\", 1);
			add(b, c == '\n' ? "\\n" : &c, c == '\n' ? 2 : 1);
		}
		add(b, "\"", 1);
	} else if (v.t == V_OBJ && depth > 30) {
		js_throw(j, "too deep");
	} else if (v.t == V_OBJ && v.o->kind <= O_ARRAY) {
		int array = v.o->kind == O_ARRAY;
		add(b, array ? "[" : "{", 1);
		for (int i = 0; i < v.o->n && step(j); i++) {
			if (i)
				add(b, ",", 1);
			if (!array)
				to_json(j, b, VS(v.o->p[i].k), depth + 1), add(b, ":", 1);
			to_json(j, b, array ? v.o->items[i] : v.o->p[i].v, depth + 1);
		}
		add(b, array ? "]" : "}", 1);
	} else {
		struct jstr *s = v.t == V_OBJ || v.t == V_UNDEF ? lit(j, "null") : str_of(j, v, 0);
		add(b, s->s, s->len);
	}
}
FN(stringify)
{
	UNUSED;
	struct buf b = {.j = j};
	to_json(j, &b, A(0), 0);
	return VS(buf_str(&b));
}

// Reads JSON. Names and texts go through the reader that programs use too.
struct reader { const char *p, *end; int depth; };
static void blank(struct reader *r)
{
	while (r->p < r->end && (*r->p == ' ' || *r->p == '\n' || *r->p == '\t' || *r->p == '\r'))
		r->p++;
}
static struct val from_json(struct js *j, struct reader *r)
{
	static const struct { const char *w; struct val v; } W[] = {{"true", {.t = V_BOOL, .n = 1}}, {"false", {.t = V_BOOL}}, {"null", {.t = V_NULL}}};
	blank(r);
	if (!step(j))
		return UNDEF;
	char c = r->p < r->end ? *r->p : 0;
	if ((c == '[' || c == '{') && r->depth < 30) {
		struct jobj *o = obj_new(j, c == '[' ? O_ARRAY : O_PLAIN);
		r->p++, r->depth++;
		for (int first = 1;; first = 0) {
			blank(r);
			if (r->p < r->end && *r->p == (c == '[' ? ']' : '}')) {
				r->p++, r->depth--;
				return V(o);
			}
			if (!first && (r->p >= r->end || *r->p++ != ','))
				break;
			struct val k = c == '{' ? from_json(j, r) : UNDEF;
			blank(r);
			if (j->stop || (c == '{' && (k.t != V_STR || r->p >= r->end || *r->p++ != ':')))
				break;
			struct val v = from_json(j, r);
			if (j->stop)
				break;
			if (c == '[')
				push(j, o, v);
			else
				put(j, o, atom_of(j, k.s), v);
		}
	} else if (c == '"') {
		struct buf b = {.j = j};
		for (r->p++; r->p < r->end && *r->p != '"'; r->p++) {
			char t[4] = {*r->p};
			size n = 1;
			if (*r->p == '\\' && ++r->p < r->end) {
				t[0] = *r->p == 'n' ? '\n' : *r->p == 't' ? '\t' : *r->p;
				if (*r->p == 'u') {
					u32 v = 0;
					for (int i = 0; i < 4 && r->p + 1 < r->end; i++) {
						int h = *++r->p, d = h | 32;
						v = v * 16 + (u32)(h >= '0' && h <= '9' ? h - '0' : d >= 'a' && d <= 'f' ? d - 'a' + 10 : 0);
					}
					n = utf8(t, v);
				}
			}
			add(&b, t, n);
		}
		if (r->p < r->end) {
			r->p++;
			return VS(buf_str(&b));
		}
	} else if (c == '-' || (c >= '0' && c <= '9')) {
		const char *end;
		int minus = c == '-';
		double v = read_num(r->p + minus, r->end, &end);
		if (end > r->p + minus) {
			r->p = end;
			return js_num(minus ? -v : v);
		}
	}
	for (int i = 0; i < 3; i++) {
		size n = strlen(W[i].w);
		if ((size)(r->end - r->p) >= n && !memcmp(r->p, W[i].w, n)) {
			r->p += n;
			return W[i].v;
		}
	}
	js_throw(j, "JSON.parse: this is not JSON");
	return UNDEF;
}
FN(parse)
{
	UNUSED;
	struct jstr *s = str_of(j, A(0), 0);
	struct reader r = {s->s, s->s + s->len, 0};
	struct val v = from_json(j, &r);
	blank(&r);
	if (!j->stop && r.p < r.end)
		js_throw(j, "JSON.parse: this is not JSON");
	return v;
}
FN(random)
{
	(void)self, (void)a, (void)n;
	j->seed ^= j->seed << 13, j->seed ^= j->seed >> 7, j->seed ^= j->seed << 17;
	return js_num((double)(j->seed >> 11) / 9007199254740992.0);
}

static void give(struct js *j, struct jobj *o, const char *name_, js_fn *f)
{
	struct jobj *x = obj_new(j, O_NATIVE);
	x->native = f;
	put(j, o, lit(j, name_), V(x));
}

void js_seed(struct js *j, unsigned long seed) { j->seed = seed | 1; }
void js_set(struct js *j, const char *name_, struct val v) { declare(j, j->root, lit(j, name_), v, 0); }
void js_put(struct js *j, struct val o, const char *name_, struct val v) { put(j, o.o, lit(j, name_), v); }
void js_give(struct js *j, const char *name_, js_fn *f)
{
	struct jobj *x = obj_new(j, O_NATIVE);
	x->native = f;
	js_set(j, name_, V(x));
}

struct js *js_new(size memory, unsigned long steps)
{
	struct js *j = malloc(sizeof *j);
	if (!j)
		return NULL;
	memset(j, 0, sizeof *j);
	char here = 0;
	j->stack = &here, j->limit = ~(size)0, j->most = steps;
	j->a_empty = lit(j, ""), j->a_length = lit(j, "length"), j->a_proto = lit(j, "prototype"), j->a_message = lit(j, "message");
	j->a_constructor = lit(j, "constructor");
	j->root = env_new(j, NULL), j->seed = 88172645463325252ul;
	j->global = env_new(j, j->root);
	j->array_proto = obj_new(j, O_PLAIN);
	if (j->stop || !j->global)
		return NULL;
	for (int i = 0; i < M_COUNT; i++)
		give(j, j->array_proto, NAMES[i], METHODS[i]);
#define G(n) {#n, f_##n}
	static const struct { const char *name; js_fn *f; } M_[] = {G(floor), G(ceil), G(round), G(trunc), G(abs), G(sin), G(cos), G(tan), G(atan), G(sqrt), G(exp),
		G(log), G(log10), G(log2), G(sign), G(cbrt), G(asin), G(acos), G(atan2), G(pow), G(max), G(min), G(hypot)},
		TOP[] = {G(isNaN), G(isFinite), G(parseFloat), G(parseInt), G(Error), G(Boolean)}, O_[] = {G(keys), G(values), G(entries), G(assign), G(freeze)},
		N_[] = {G(isInteger), G(isFinite), G(isNaN), G(parseFloat), G(parseInt)};
	struct val math = js_object(j), object = js_object(j), json = js_object(j);
	for (size i = 0; i < sizeof M_ / sizeof *M_; i++)
		give(j, math.o, M_[i].name, M_[i].f);
	js_put(j, math, "PI", js_num(PI)), js_put(j, math, "E", js_num(2.718281828459045));
	for (size i = 0; i < sizeof O_ / sizeof *O_; i++)
		give(j, object.o, O_[i].name, O_[i].f);
	give(j, json.o, "stringify", f_stringify), give(j, json.o, "parse", f_parse);
	give(j, math.o, "random", f_random);
	js_set(j, "Math", math), js_set(j, "Object", object), js_set(j, "JSON", json);
	for (size i = 0; i < sizeof TOP / sizeof *TOP; i++)
		js_give(j, TOP[i].name, TOP[i].f);
	js_give(j, "Array", f_Array), js_give(j, "String", f_String), js_give(j, "Number", f_Number);
	struct jobj *array = lookup(j->global, lit(j, "Array"))->v.o, *number = lookup(j->global, lit(j, "Number"))->v.o;
	give(j, array, "from", f_from), give(j, array, "isArray", f_isArray);
	give(j, lookup(j->global, lit(j, "String"))->v.o, "fromCharCode", f_fromCharCode);
	for (size i = 0; i < sizeof N_ / sizeof *N_; i++)
		give(j, number, N_[i].name, N_[i].f);
	js_set(j, "Infinity", js_num(__builtin_inf())), js_set(j, "NaN", js_num(__builtin_nan("")));
	if (j->stop) {
		js_free(j);
		return NULL;
	}
	j->limit = j->used + memory;
	return j;
}

void js_free(struct js *j)
{
	for (struct cell *c = j->cells, *n; c; c = n)
		n = c->next, free_cell(j, c);
	for (struct chunk *c = j->chunks, *n; c; c = n)
		n = c->next, free(c);
	free(j);
}

const char *js_error(const struct js *j) { return j->error[0] ? j->error : NULL; }

static int finish(struct js *j)
{
	int ok = j->stop < STOP_THROW;
	if (!ok) {
		j->limit += 1 << 20;
		j->stop = GO, j->steps = 0;
		struct jstr *s = str_of(j, j->out, 0);
		j->limit -= 1 << 20;
		size n = s->len < 180 ? s->len : 180;
		memcpy(j->error, s->s, n);
		memcpy(j->error + n, " (line ", 7), n += 7;
		n += (size)put_int(j->error + n, j->failed);
		memcpy(j->error + n, ")", 2);
	}
	j->stop = GO, j->out = UNDEF, j->label = NULL;
	return ok;
}

static void begin(struct js *j, const char *here) { j->stack = here, j->steps = 0, j->stop = GO, j->error[0] = 0, j->line = 0; }

int js_run(struct js *j, const char *src)
{
	char here = 0;
	begin(j, &here);
	j->p = src, j->end = src + strlen(src), j->at = 1, j->broken = 0;
	struct node *first = NULL, **to = &first;
	next(j);
	while (!j->broken && j->tok != T_END) {
		struct node *s = stmt(j);
		*to = s, to = &s->next;
	}
	if (!j->broken)
		run_list(j, j->global, first);
	return finish(j);
}

int js_has(struct js *j, const char *name_)
{
	struct slot *s = lookup(j->global, lit(j, name_));
	return s && s->v.t == V_OBJ && s->v.o->kind == O_FN;
}

int js_call(struct js *j, const char *name_, const struct val *a, int n)
{
	char here = 0;
	struct val args_[4] = {UNDEF, UNDEF, UNDEF, UNDEF};
	begin(j, &here);
	if (!js_has(j, name_))
		return 1;
	for (int i = 0; i < n && i < 4; i++)
		args_[i] = a[i];
	call(j, lookup(j->global, lit(j, name_))->v, UNDEF, args_, n < 4 ? n : 4);
	return finish(j);
}
