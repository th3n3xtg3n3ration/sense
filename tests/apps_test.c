// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Plays with every app that comes with Sense, without a window: it clicks, types
// and lets time go by, and nothing may go wrong.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../user/js.h"

static int now, bad, drawn;
static const char *name;
static char *kept;
#define FN(x) static struct val x(struct js *j, struct val self, struct val *a, int n)
#define UNUSED (void)self, (void)a, (void)n, (void)j
static double num(struct js *j, struct val *a, int n, int i)
{
	double d = i < n ? js_to_num(j, a[i]) : 0;
	if (i < n && d != d)
		bad++, printf("%s: a place or size is not a number (argument %d)\n", name, i);
	return d;
}
FN(shape) { (void)self; for (int i = 0; i < 3; i++) num(j, a, n, i); drawn++; return js_num(0); }
FN(text) { (void)self; num(j, a, n, 1), num(j, a, n, 2); drawn++; return js_num(8.0 * (double)strlen(js_to_str(j, a[0]))); }
FN(button) { (void)self; drawn++; num(j, a, n, 1); return (struct val){.t = V_BOOL, .n = rand() % 40 == 0}; }
FN(input) { UNUSED; return js_str(j, now % 3 ? "12,5" : ""); }
FN(down) { UNUSED; return (struct val){.t = V_BOOL, .n = rand() % 3 == 0}; }
FN(random_) { (void)self; double x = rand() / (RAND_MAX + 1.0), lo = n > 1 ? js_to_num(j, a[0]) : 0, hi = n > 1 ? js_to_num(j, a[1]) : 0;
	if (n > 1 && lo < hi && lo == (long)lo && hi == (long)hi) return js_num(lo + (long)((hi - lo + 1) * x));
	return js_num(n > 1 ? js_to_num(j, a[0]) + x * (js_to_num(j, a[1]) - js_to_num(j, a[0])) : n ? x * js_to_num(j, a[0]) : x); }
FN(store) { (void)self, (void)n; free(kept), kept = strdup(js_to_str(j, a[0])); return js_num(0); }
FN(stored) { UNUSED; return kept ? js_str(j, kept) : (struct val){.t = V_NULL}; }

static void play(const char *path)
{
	static char src[100000];
	FILE *f = fopen(path, "rb");
	if (!f)
		exit(1);
	src[fread(src, 1, sizeof src - 1, f)] = 0, fclose(f);
	name = path;
	for (int run = 0; run < 2; run++) {  // The second one finds what the first one has saved.
		struct js *j = js_new(48 << 20, 6000000);
		static const struct { const char *n; js_fn *f; } G[] = {{"app", text}, {"clear", input}, {"rect", shape}, {"circle", shape}, {"line", shape},
			{"text", text}, {"box", text}, {"textWidth", text}, {"button", button}, {"input", input}, {"setInput", input}, {"down", down}, {"random", random_},
			{"store", store}, {"stored", stored}};
		for (size_t i = 0; i < sizeof G / sizeof *G; i++)
			js_give(j, G[i].n, G[i].f);
		js_set(j, "width", js_num(400)), js_set(j, "height", js_num(400));
		js_set(j, "dt", js_num(0));
		int ok = js_run(j, "function save(v) { store(JSON.stringify(v)) } function load(other) { const s = stored(); return s === null ? other === undefined ? null : other : JSON.parse(s) } "
			"function title(s) { text(s, 9, 9) } function buttons(l, y) { let hit = null; l.forEach((s, i) => { if (button(s, i, y)) hit = s }); return hit } "
			"function clock(s) { return String(s) } function shuffle(l) { return l }");
		ok = ok && js_run(j, src);
		static const char *const KEYS[] = {"ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown", " ", "Enter", "a"};
		for (now = 0; ok && now < 260; now++) {
			js_set(j, "mouseX", js_num(rand() % 400)), js_set(j, "mouseY", js_num(rand() % 400));
			js_set(j, "mouseDown", down(j, js_num(0), NULL, 0)), js_set(j, "time", js_num(now / 3.0)), js_set(j, "dt", js_num(.03));
			struct val k = js_str(j, KEYS[rand() % 7]), at[2] = {js_num(rand() % 400), js_num(rand() % 400)};
			ok = js_call(j, "key", &k, 1) && (now % 5 || js_call(j, "tap", at, 2)) && js_call(j, "draw", NULL, 0);
			if (now % 8 == 0)
				js_gc(j);
		}
		if (!ok)
			bad++, printf("%s: %s\n", path, js_error(j));
		js_free(j);
	}
	free(kept), kept = NULL;
}

int main(int c, char **v)
{
	srand(7);
	for (int i = 1; i < c; i++)
		play(v[i]);
	printf("apps: %s, %d apps, %d things drawn\n", bad ? "FAILED" : "ok", c - 1, drawn);
	return bad != 0;
}
