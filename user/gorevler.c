// The task manager.
#include "gfx.h"

static struct app a;
static struct sz_proc now[64], old[64];
static struct sz_info info;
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

static void meter(int x, int y, int w, const char *label, const char *value, int pct)
{
	text(&a.c, F_UI, x, y, label, a.t.muted);
	text(&a.c, F_BOLD, x + w - text_w(F_BOLD, value), y, value, a.t.text);
	rrect(&a.c, x, y + 22, w, 6, 3, a.t.line);
	rrect(&a.c, x, y + 22, MAX(6, w * MIN(pct, 100) / 100), 6, 3, a.t.accent);
}

static void draw(void)
{
	char s[64], z[32];
	int w = a.c.w, half = (w - 52) / 2;
	fill(&a.c, 0, 0, w, a.c.h, a.t.bg);
	rrect(&a.c, 16, 14, w - 32, 90, 8, a.t.panel);
	struct canvas g = clip(a.c, 18, 16, w - 36, 86);
	float step = (float)(w - 36) / 119;
	for (int i = 1; i < 120; i++)
		line(&g, 18 + step * (float)(i - 1), 98 - (float)load[i - 1] * .78f, 18 + step * (float)i, 98 - (float)load[i] * .78f, 2, a.t.accent);
	fmt(s, sizeof s, L("İşlemci %%%d, %u çekirdek"), load[119], info.cpus);
	text(&a.c, F_BOLD, 28, 22, s, a.t.text);
	u64 used = info.mem_total - info.mem_free;
	size_text(z, sizeof z, used);
	meter(16, 114, half, L("Bellek"), z, (int)(used * 100 / (info.mem_total + 1)));
	size_text(z, sizeof z, info.disk_used);
	meter(36 + half, 114, half, L("Disk"), z, (int)(info.disk_used * 100 / (info.disk_total + 1)));
	int y = 158;
	text(&a.c, F_SMALL, 28, y, L("Ad"), a.t.muted);
	text(&a.c, F_SMALL, w - 250, y, L("İşlemci"), a.t.muted);
	text(&a.c, F_SMALL, w - 120, y, L("Bellek"), a.t.muted);
	y += 20;
	int found = 0;
	for (int i = 0; i < n && y < a.c.h - 76; i++) {
		if (now[i].state == PROC_ZOMBIE)
			continue;
		int p = percent(&now[i]);
		if (now[i].pid == sel || over(&a, 12, y, w - 24, 28))
			rrect(&a.c, 12, y, w - 24, 28, 6, now[i].pid == sel ? a.t.hover : a.t.panel);
		found |= now[i].pid == sel;
		text(&a.c, F_UI, 28, y + 5, L(now[i].name), a.t.text);
		fmt(s, sizeof s, L("%%%d,%d"), p / 10, p % 10);
		text(&a.c, F_UI, w - 250, y + 5, s, a.t.text);
		size_text(z, sizeof z, now[i].pages * 4096ull);
		text(&a.c, F_UI, w - 120, y + 5, z, a.t.text);
		if (hit(&a, 12, y, w - 24, 28))
			sel = now[i].pid, found = 1, a.again = 1;
		y += 29;
	}
	if (!found)
		sel = 0;
	if (button(&a, w - 126, a.c.h - 44, 110, 32, L("Durdur"), sel > 1 ? B_DANGER : B_OFF))
		SYS(SYS_KILL, sel);
	char r[300], line[340];
	strlcpy(line, L("İzinlerini görmek için bir program seç."), sizeof line);
	for (int i = 0; i < n; i++)
		if (now[i].pid == sel && sel > 1) {
			rights_text(r, sizeof r, now[i].rights);
			fmt(line, sizeof line, L("İzinleri: %s"), r);
		}
	text_fit(&a.c, F_SMALL, 18, a.c.h - 34, w - 160, line, a.t.muted);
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
