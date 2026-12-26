// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// A small JavaScript, enough for the little programs that the workshop writes.
// It knows nothing of files or the system: a program can only call the functions
// that its host gives it. Time and memory for each call are limited.
#pragma once

struct js;
struct jstr;
struct jobj;
enum { V_UNDEF, V_NULL, V_BOOL, V_NUM, V_STR, V_OBJ };
struct val { int t; union { double n; struct jstr *s; struct jobj *o; }; };
typedef struct val js_fn(struct js *j, struct val self, struct val *a, int n);

struct js *js_new(unsigned long memory, unsigned long steps);  // The most for one call.
void js_free(struct js *j);
int js_run(struct js *j, const char *src);          // False when there was an error.
int js_call(struct js *j, const char *name, const struct val *a, int n);  // As above. Nothing when there is no such function.
int js_has(struct js *j, const char *name);
const char *js_error(const struct js *j);           // What and in which line, or NULL.
void js_seed(struct js *j, unsigned long seed);       // For Math.random.
void js_gc(struct js *j);                           // Between calls only.
void js_give(struct js *j, const char *name, js_fn *f);
void js_set(struct js *j, const char *name, struct val v);
void js_put(struct js *j, struct val object, const char *name, struct val v);
struct val js_object(struct js *j);
struct val js_num(double n);
struct val js_str(struct js *j, const char *s);
double js_to_num(struct js *j, struct val v);
int js_true(struct val v);
const char *js_to_str(struct js *j, struct val v);  // Good until the next js_gc.
void js_throw(struct js *j, const char *what);
double js_sin(double x), js_cos(double x);
