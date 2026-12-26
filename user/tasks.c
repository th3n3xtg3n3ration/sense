// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The task manager.
#include "gfx.h"

#define GRAPH 96  // The height of the card with the history of the processor.
enum { T_STOP = 1 };  // What can be done with a program. A new feature gets a line in the menu.

static struct app a;
static struct sz_proc now[64], old[64];
static struct sz_info info;
static struct menu menu;
static int n, m, sel, load[120];
static u64 stamp, before, idle;

static void sample(void)
{
	memcpy(old, now, sizeof old);
	m = n, before = stamp, stamp = now_us();
	n = (int)SYS(SYS_PROCS, now, 64);
	u64 was = info.idle_us;
	SYS(SYS_INFO, &info);
	idle = info.idle_us - was;
	memmove(load, load + 1, sizeof load - sizeof *load);
	load[119] = before ? 100 - (int)MIN(100, idle * 100 / (stamp - before + 1)) : 0;
}

static int percent(const struct sz_proc *p)
{
	for (int i = 0; i < m; i++)
		if (old[i].pid == p->pid)
			return (int)((p->cpu_us - old[i].cpu_us) * 1000 / (stamp - before + 1));
	return 0;
}

// A meter: its name and value on one row, and a bar of 4 under it.
static void meter(int x, int y, int w, const char *label, const char *value, int pct)
{
	int ty = y + (LINE - text_h(F_UI)) / 2, vy = y + (LINE - text_h(F_BOLD)) / 2;
	text(&a.c, F_UI, x, ty, label, a.t.muted);
	text(&a.c, F_BOLD, x + w - text_w(F_BOLD, value), vy, value, a.t.text);
	rrect(&a.c, x, y + LINE, w, 4, 2, a.t.line);
	if (pct > 0)
		rrect(&a.c, x, y + LINE, MAX(4, w * MIN(pct, 100) / 100), 4, 2, a.t.accent);
}

// Text that ends at x, which is where the numbers of a column end.
static void right_text(int font, int x, int y, const char *s, u32 color) { text(&a.c, font, x - text_w(font, s), y, s, color); }

static void draw_graph(int y, int w)
{
	struct canvas g = clip(a.c, PAD + 1, y + 1, w - 2 * PAD - 2, GRAPH - 2);
	float step = (float)(w - 2 * PAD - 24) / 119;
	rrect(&a.c, PAD, y, w - 2 * PAD, GRAPH, 12, a.t.panel);
	for (int i = 1; i < 120; i++)
		line(&g, PAD + 12 + step * (float)(i - 1), (float)(y + GRAPH - 10) - (float)load[i - 1] * (GRAPH - 20) / 100.f,
		     PAD + 12 + step * (float)i, (float)(y + GRAPH - 10) - (float)load[i] * (GRAPH - 20) / 100.f, 2, a.t.accent);
}

static void draw(void)
{
	char s[64], z[32], r[300];
	int w = a.c.w, h = a.c.h, cw = (w - 2 * PAD - 2 * PAD) / 3, mem_r = w - PAD, cpu_r = mem_r - 120, y = 0;
	fill(&a.c, 0, 0, w, h, a.t.bg);
	menu_begin(&a, &menu);
	// The three meters: processor, memory and disk.
	fmt(s, sizeof s, "%%%d", load[119]);
	meter(PAD, y, cw, L("İşlemci"), s, load[119]);
	u64 used = info.mem_total - info.mem_free;
	size_text(z, sizeof z, used);
	meter(PAD + cw + PAD, y, cw, L("Bellek"), z, (int)(used * 100 / (info.mem_total + 1)));
	size_text(z, sizeof z, info.disk_used);
	meter(PAD + 2 * (cw + PAD), y, cw, L("Disk"), z, (int)(info.disk_used * 100 / (info.disk_total + 1)));
	draw_graph(y + LINE + 4 + 24, w);
	// The table: its heading, then a row for each program.
	int head = y + LINE + 4 + 24 + GRAPH + 24, found = 0;
	int ty = head + (LINE - text_h(F_SMALL)) / 2;
	text(&a.c, F_SMALL, PAD, ty, L("Ad"), a.t.muted);
	right_text(F_SMALL, cpu_r, ty, L("İşlemci"), a.t.muted);
	right_text(F_SMALL, mem_r, ty, L("Bellek"), a.t.muted);
	y = head + LINE;
	for (int i = 0; i < n && y + LINE <= h - FOOT; i++, y += LINE) {
		if (now[i].state == PROC_ZOMBIE)
			continue;
		int p = percent(&now[i]), on = over(&a, GAP, y, w - 2 * GAP, LINE);
		int row = now[i].pid == sel;
		if (row || on)
			rrect(&a.c, GAP, y, w - 2 * GAP, LINE, 8, row ? a.t.hover : a.t.panel);
		found |= row;
		ty = y + (LINE - text_h(F_UI)) / 2;
		text_fit(&a.c, F_UI, PAD, ty, cpu_r - 60 - PAD, now[i].name, a.t.text);
		fmt(s, sizeof s, L("%%%d,%d"), p / 10, p % 10);
		right_text(F_UI, cpu_r, ty, s, a.t.text);
		size_text(z, sizeof z, now[i].pages * 4096ull);
		right_text(F_UI, mem_r, ty, z, a.t.text);
		if (on && a.menu)
			sel = now[i].pid, found = 1, menu_open(&a, &menu, a.mx, a.my);
		if (hit(&a, GAP, y, w - 2 * GAP, LINE))
			sel = now[i].pid, found = 1, a.again = 1;
	}
	if (!found)
		sel = 0;
	// The footer: the rights of the chosen program at the left, and the button that stops it.
	int bx = w - PAD, by = footer(&a), bty = by + (CTL - text_h(F_UI)) / 2;
	int stoppable = sel > 1;
	if (button_right(&a, &bx, by, L("Durdur"), stoppable ? B_DANGER : B_OFF))
		SYS(SYS_KILL, sel);
	char line[340];
	strlcpy(line, L("İzinlerini görmek için bir program seç."), sizeof line);
	for (int i = 0; i < n; i++)
		if (now[i].pid == sel && sel > 1) {
			rights_text(r, sizeof r, now[i].rights);
			fmt(line, sizeof line, L("İzinleri: %s"), r);
		}
	text_fit(&a.c, F_UI, PAD, bty, bx - PAD - GAP, line, a.t.muted);
	// The menu of the chosen program, which is drawn last so that it is on top.
	struct choice list[1] = {{N("Durdur"), NULL, T_STOP, stoppable ? B_DANGER : B_OFF}};
	if (menu_end(&a, &menu, list, menu.open ? 1 : 0) == T_STOP)
		SYS(SYS_KILL, sel);
}

int main(void)
{
	if (!app_open(&a, N("Görevler"), 560, 520))
		return 1;
	sample();
	while (app_next(&a, 250)) {
		if (now_us() - stamp > 900000)
			sample();
		draw();
		app_show(&a);
	}
	return 0;
}
