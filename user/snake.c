// The snake game.
#include "gfx.h"

#define SIDE 20
static struct app a;
static int sx[SIDE * SIDE], sy[SIDE * SIDE], len, dx, dy, nx, ny, fx, fy, best, over_;
static u64 seed;

static int rnd(int n) { seed = seed * 6364136223846793005ull + 1442695040888963407ull; return (int)((seed >> 33) % (u64)n); }

static int on_snake(int x, int y)
{
	for (int i = 0; i < len; i++)
		if (sx[i] == x && sy[i] == y)
			return 1;
	return 0;
}

static void food(void) { do fx = rnd(SIDE), fy = rnd(SIDE); while (on_snake(fx, fy)); }

static void start(void)
{
	len = 3, nx = dx = 1, ny = dy = 0, over_ = 0;
	for (int i = 0; i < len; i++)
		sx[i] = 8 - i, sy[i] = 10;
	food();
}

static void step(void)
{
	dx = nx, dy = ny;
	int x = sx[0] + dx, y = sy[0] + dy;
	if (x < 0 || y < 0 || x >= SIDE || y >= SIDE || on_snake(x, y)) {
		over_ = 1, best = MAX(best, len - 3);
		return;
	}
	int ate = x == fx && y == fy;
	len += ate && len < SIDE * SIDE - 1;
	for (int i = len - 1; i; i--)
		sx[i] = sx[i - 1], sy[i] = sy[i - 1];
	sx[0] = x, sy[0] = y;
	if (ate)
		food();
}

int main(void)
{
	if (!app_open(&a, N("Yılan"), 420, 470))
		return 1;
	seed = now_us();
	start();
	for (u64 last = 0; app_next(&a, 20);) {
		if (a.ev.type == EV_KEY) {
			int k = (int)a.ev.key;
			int x = k == 106 ? 1 : k == 105 ? -1 : 0, y = k == 108 ? 1 : k == 103 ? -1 : 0;
			if ((x || y) && (x != -dx || y != -dy))
				nx = x, ny = y;
			if (over_ && (a.ev.ch == '\n' || a.ev.ch == ' '))
				start();
		}
		u64 t = now_us(), pace = (u64)MAX(70, 150 - len * 2) * 1000;
		if (a.focused && !over_ && t - last > pace)
			step(), last = t;
		int s = MIN(a.c.w - 20, a.c.h - 56) / SIDE, ox = (a.c.w - s * SIDE) / 2, oy = 44;
		char b[64];
		fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
		fmt(b, sizeof b, L("Puan %d"), len - 3);
		text(&a.c, F_BOLD, ox, 14, b, a.t.text);
		fmt(b, sizeof b, L("En iyi %d"), best);
		text(&a.c, F_UI, ox + s * SIDE - text_w(F_UI, b), 14, b, a.t.muted);
		rrect(&a.c, ox - 4, oy - 4, s * SIDE + 8, s * SIDE + 8, 8, a.t.panel);
		circle(&a.c, (float)(ox + fx * s) + (float)s / 2, (float)(oy + fy * s) + (float)s / 2, (float)s * .36f, 0xFFF2A541);
		for (int i = 0; i < len; i++)
			rrect(&a.c, ox + sx[i] * s + 1, oy + sy[i] * s + 1, s - 2, s - 2, i ? 5 : 8, a.t.accent);
		if (over_ || !a.focused) {
			const char *m = over_ ? L("Bitti. Yeniden oynamak için Enter") : L("Durdu. Devam etmek için tıkla");
			int w = text_w(F_BOLD, m) + 32;
			rrect(&a.c, (a.c.w - w) / 2, oy + s * SIDE / 2 - 20, w, 40, 10, a.t.bg);
			text(&a.c, F_BOLD, (a.c.w - w) / 2 + 16, oy + s * SIDE / 2 - 8, m, a.t.text);
		}
		app_show(&a);
	}
	return 0;
}
