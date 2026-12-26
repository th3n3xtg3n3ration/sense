// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// A window with a shell in it.
#include "gfx.h"

#define ROWS 600
#define COLS 200
#define PADY 12  // Above and below the text. The text begins at PAD from the left.
struct cell { u32 ch : 24, col : 8; };
static struct cell grid[ROWS][COLS];
static int cx, cy, top, cols, rows, scroll, col, esc, args[4], nargs;
static struct app a;
static struct menu menu;
static int shell_in;  // What the keys and the paste are written to.
enum { C_COPY = 1, C_PASTE };

static u32 color(int c)
{
	static const u32 L[8] = {0, 0xFFC0392B, 0xFF2E7D32, 0xFF9A6A00, 0xFF1F5FA8, 0xFF8E3A8E, 0xFF0B7F75, 0};
	static const u32 D[8] = {0, 0xFFF07F72, 0xFF7FCB83, 0xFFF2B95A, 0xFF7FB4F0, 0xFFD69ADB, 0xFF4FD0C2, 0};
	u32 v = a.t.bg == THEMES[1].bg ? D[c & 7] : L[c & 7];
	return v ? v : a.t.text;
}

static struct cell *row(int y) { return grid[y % ROWS]; }

static void newline(void)
{
	cx = 0;
	if (++cy >= top + rows)
		top = cy - rows + 1;
	memset(row(cy), 0, sizeof grid[0]);
}

static void put(int c)
{
	if (esc == 1) {
		esc = c == '[' ? 2 : 0, nargs = 0, args[0] = 0;
	} else if (esc == 2) {
		if (c >= '0' && c <= '9') {
			args[nargs] = args[nargs] * 10 + c - '0';
		} else if (c == ';') {
			nargs = MIN(nargs + 1, 3), args[nargs] = 0;
		} else {
			esc = 0;
			if (c == 'm')
				for (int i = 0; i <= nargs; i++)
					col = args[i] >= 30 && args[i] < 38 ? args[i] - 30 : args[i] ? col : 0;
			else if (c == 'K')
				memset(row(cy) + cx, 0, (u64)(COLS - cx) * sizeof(struct cell));
			else if (c == 'J')
				for (top = cy, cx = 0; cy < top + rows - 1; cy++)
					memset(row(cy), 0, sizeof grid[0]);
			else if (c == 'H')
				cy = top, cx = 0, memset(row(cy), 0, sizeof grid[0]);
		}
	} else if (c == 27) {
		esc = 1;
	} else if (c == '\n') {
		newline();
	} else if (c == '\r') {
		cx = 0;
	} else if (c == '\t') {
		cx = MIN((cx / 8 + 1) * 8, cols - 1);
	} else if (c >= 32) {
		if (cx >= cols)
			newline();
		row(cy)[cx++] = (struct cell){(u32)c & 0xFFFFFF, (u32)col & 255};
	}
}

static void feed(const char *b, int n)
{
	static char part[8];
	static int have;
	for (int i = 0; i < n; i++) {
		part[have++] = b[i], part[have] = 0;
		u8 f = (u8)part[0];
		int need = f >= 0xF0 ? 4 : f >= 0xE0 ? 3 : f >= 0xC0 ? 2 : 1;
		if (have < need && (have == 1 || (b[i] & 0xC0) == 0x80))
			continue;
		const char *s = part;
		put(utf8_next(&s));
		have = 0;
	}
}

// The text on the screen, one line for each row, without the spaces at the end of a row.
static u64 screen_text(char *out, u64 max)
{
	u64 n = 0;
	int first = MAX(MAX(0, cy - ROWS + 1), top - scroll);
	for (int y = 0; y < rows && first + y <= cy; y++) {
		struct cell *r = row(first + y);
		int last = 0;
		for (int x = 0; x < cols; x++)
			if (r[x].ch > 32)
				last = x + 1;
		for (int x = 0; x < last && n + 5 < max; x++) {
			char b[5] = {0};
			int k = utf8_put(b, r[x].ch > 32 ? r[x].ch : ' ');
			memcpy(out + n, b, (u64)k);
			n += (u64)k;
		}
		if (n + 1 < max)
			out[n++] = '\n';
	}
	out[n] = 0;
	return n;
}

// Writes what the clipboard holds to the shell, as if it were typed.
static void paste(void)
{
	char p[512];
	i64 k = SYS(SYS_CLIP_GET, p, sizeof p);
	if (k > 0)
		write(shell_in, p, (u64)k);
}

static void draw(void)
{
	int cw = text_w(F_MONO, "MMMMMMMMMM") / 10, ch = text_h(F_MONO) + 1;
	int nr = MAX(2, (a.c.h - 2 * PADY) / ch);
	cols = MIN(COLS, MAX(10, (a.c.w - 2 * PAD) / cw));
	if (nr != rows) {
		rows = nr;
		top = MAX(0, MAX(cy - rows + 1, MIN(top, cy)));
	}
	fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
	menu_begin(&a, &menu);
	int first = MAX(MAX(0, cy - ROWS + 1), top - scroll);
	for (int y = 0; y < rows && first + y <= cy; y++) {
		struct cell *r = row(first + y);
		for (int x = 0; x < cols; x++) {
			char b[5] = {0};
			if (r[x].ch > 32) {
				utf8_put(b, r[x].ch);
				text(&a.c, F_MONO, PAD + x * cw, PADY + y * ch, b, color(r[x].col));
			}
		}
	}
	if (!scroll)
		fill(&a.c, PAD + cx * cw, PADY + (cy - top) * ch, a.focused ? cw : 1, ch - 1, (a.t.accent & 0xFFFFFF) | 0x90000000);
	// The menu of a right click. Paste is off when the clipboard is empty.
	static char copy[32768];
	struct choice m[2] = {{N("Kopyala"), NULL, C_COPY, B_PLAIN}, {N("Yapıştır"), NULL, C_PASTE, B_PLAIN}};
	if (menu.open) {
		char p[512];
		m[1].style = SYS(SYS_CLIP_GET, p, sizeof p) > 0 ? B_PLAIN : B_OFF;
	}
	switch (menu_end(&a, &menu, m, menu.open ? 2 : 0)) {
	case C_COPY: SYS(SYS_CLIP_SET, copy, screen_text(copy, sizeof copy)); break;
	case C_PASTE: paste(); break;
	}
	app_show(&a);
}

int main(void)
{
	int in[2], out[2];
	if (SYS(SYS_PIPE, in) < 0 || SYS(SYS_PIPE, out) < 0 || !app_open(&a, N("Terminal"), 720, 440))
		return 1;
	int sh = spawn("/programs/shell", (const char *[]){"shell", NULL}, (int[]){in[0], out[1], out[1]}, 0);
	close(in[0]);
	close(out[1]);
	shell_in = in[1];
	draw();
	while (app_next(&a, 15)) {
		const struct sz_event *e = &a.ev;
		int change = e->type != EV_NONE && e->type != EV_MOVE;
		if (a.menu && !menu.open)  // The right button opens the menu.
			menu_open(&a, &menu, a.mx, a.my);
		if (e->type == EV_KEY && !menu.open) {  // While the menu is open, the keys are its.
			char b[8];
			int n = 0;
			const char *s = e->key == 103 ? "\033[A" : e->key == 108 ? "\033[B" : e->key == 14 ? "\177" : NULL;
			scroll = 0;
			if (s) {
				write(shell_in, s, strlen(s));
			} else if ((e->mods & MOD_CTRL) && e->key == 46) {
				write(shell_in, "\3", 1);
			} else if ((e->mods & MOD_CTRL) && e->key == 38) {
				write(shell_in, "\14", 1);
			} else if ((e->mods & MOD_CTRL) && e->key == 47) {
				paste();
			} else if (e->ch && !(e->mods & MOD_CTRL)) {
				n = utf8_put(b, e->ch);
				write(shell_in, b, (u64)n);
			}
		} else if (e->type == EV_WHEEL) {
			scroll = MAX(0, MIN(scroll + (int)e->key * 3, MIN(top, ROWS - rows - 1)));
		}
		i64 n;
		char b[2048];
		for (int k = 0; k < 16 && (n = SYS(SYS_POLL, out[0])) > 0; k++) {
			n = read(out[0], b, sizeof b);
			feed(b, (int)n);
			change = 1;
		}
		if (n == E_PIPE)
			break;
		if (change || menu.open)
			draw();
	}
	SYS(SYS_KILL, sh);
	return 0;
}
