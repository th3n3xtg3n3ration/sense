// Shows one picture. A picture may come from anybody, and its bytes are taken apart here: in a program
// that can see nothing but the file that it was opened with, and can reach nobody.
#include "gfx.h"
#include "image.h"

static struct app a;
static struct image im;
static char path[PATH_MAX], trouble[160];
static u64 bytes;
static int real;             // One dot of the picture on one dot of the screen. Else all of it fits.
static float at_x, at_y;     // Then what is in the middle, from 0 to 1.

// Over the window's own colour where the picture is clear.
static u32 over_bg(float r, float g, float b, float alpha, u32 bg)
{
	float k = 1 - alpha / 255;
	int R = (int)(r + (float)(bg >> 16 & 255) * k + .5f), G = (int)(g + (float)(bg >> 8 & 255) * k + .5f), B = (int)(b + (float)(bg & 255) * k + .5f);
	return 0xFF000000 | (u32)MIN(R, 255) << 16 | (u32)MIN(G, 255) << 8 | (u32)MIN(B, 255);
}

// The average of the square of the picture that one dot of the screen shows.
static u32 dot(float x, float y, float step)
{
	int x0 = (int)x, y0 = (int)y, x1 = MAX(x0 + 1, (int)(x + step)), y1 = MAX(y0 + 1, (int)(y + step)), n = 0;
	u32 r = 0, g = 0, b = 0, al = 0;
	for (int j = y0; j < MIN(y1, im.h); j++)
		for (int i = x0; i < MIN(x1, im.w); i++, n++) {
			u32 v = im.px[(u64)j * (u64)im.w + (u64)i], k = v >> 24;
			r += (v >> 16 & 255) * k / 255, g += (v >> 8 & 255) * k / 255, b += (v & 255) * k / 255, al += k;
		}
	float m = 1 / (float)MAX(n, 1);
	return over_bg((float)r * m, (float)g * m, (float)b * m, (float)al * m, a.t.bg);
}

// Between the four dots around a place, for a picture that is made larger.
static u32 between(float x, float y)
{
	x = MAX(0, x - .5f), y = MAX(0, y - .5f);
	int x0 = MIN((int)x, im.w - 1), y0 = MIN((int)y, im.h - 1);
	float fx = x - (float)x0, fy = y - (float)y0, s[4] = {0};
	for (int k = 0; k < 4; k++) {
		u32 v = im.px[(u64)MIN(y0 + k / 2, im.h - 1) * (u64)im.w + (u64)MIN(x0 + k % 2, im.w - 1)];
		float part = (k % 2 ? fx : 1 - fx) * (k / 2 ? fy : 1 - fy), al = (float)(v >> 24) * part;
		s[0] += (float)(v >> 16 & 255) * al / 255, s[1] += (float)(v >> 8 & 255) * al / 255, s[2] += (float)(v & 255) * al / 255, s[3] += al;
	}
	return over_bg(s[0], s[1], s[2], s[3], a.t.bg);
}

// The room for the picture, in dots of the screen, and the picture in it.
static void show(int w, int h)
{
	int s = a.c.s;
	float fit = MIN((float)w / (float)im.w, (float)h / (float)im.h), scale = real ? (float)im.full_w / (float)im.w : MIN(fit, (float)s);
	int pw = MAX(1, (int)((float)im.w * scale)), ph = MAX(1, (int)((float)im.h * scale));
	int left = pw <= w ? (w - pw) / 2 : -(int)(at_x * (float)(pw - w)), top = ph <= h ? (h - ph) / 2 : -(int)(at_y * (float)(ph - h));
	float step = 1 / scale;
	for (int y = MAX(top, 0); y < MIN(top + ph, h); y++) {
		u32 *q = a.c.px + (y + PAD * s) * a.c.stride + PAD * s;
		for (int x = MAX(left, 0); x < MIN(left + pw, w); x++) {
			float px = (float)(x - left) * step, py = (float)(y - top) * step;
			q[x] = scale > 1 ? between(px + step / 2, py + step / 2) : dot(MIN(px, (float)im.w - 1), MIN(py, (float)im.h - 1), step);
		}
	}
}

int main(int c, char **v)
{
	u8 *f = NULL;
	if (c < 2)
		return eprint("%s\n", L("picture DOSYA, bir PNG ya da JPEG resmi")), 1;
	strlcpy(path, v[1], sizeof path);
	const char *name = path;
	for (const char *p = path; *p; p++)
		if (*p == '/')
			name = p + 1;
	int e = E_NOENT;
	if ((f = (u8 *)read_file(path, &bytes)))
		e = image_open(&im, f, bytes);
	free(f);
	if (e)
		strlcpy(trouble, e == E_INVAL ? L("Bu, açabildiğim bir PNG ya da JPEG değil") : error_text(e), sizeof trouble);
	// The window is as large as the picture, up to most of the screen.
	int w = 420, h = 220;
	if (!e) {
		float k = MIN(1.f, MIN(900.f * 2 / (float)im.full_w, 500.f * 2 / (float)im.full_h));
		w = MAX(360, (int)((float)im.full_w * k / 2) + 2 * PAD), h = MAX(240, (int)((float)im.full_h * k / 2) + 2 * PAD + FOOT);
	}
	if (!app_open(&a, N("Resim"), w, h))
		return 1;
	a.title = NULL, at_x = at_y = .5f;
	SYS(SYS_WIN_TITLE, a.win, name);
	int lx = 0, ly = 0, held = 0;
	while (app_next(&a, -1)) {
		int rw = (a.c.w - 2 * PAD) * a.c.s, rh = (a.c.h - FOOT - 2 * PAD) * a.c.s;
		if (a.ev.type == EV_DOWN)
			held = a.my < a.c.h - FOOT, lx = a.mx, ly = a.my;
		if (a.ev.type == EV_UP)
			held = 0;
		if (real && held && a.ev.type == EV_MOVE) {
			at_x = MAX(0, MIN(1, at_x - (float)((a.mx - lx) * a.c.s) / (float)MAX(1, im.full_w - rw)));
			at_y = MAX(0, MIN(1, at_y - (float)((a.my - ly) * a.c.s) / (float)MAX(1, im.full_h - rh)));
			lx = a.mx, ly = a.my;
		}
		fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
		int y = footer(&a), right = a.c.w - PAD, ty = y + (CTL - text_h(F_UI)) / 2;
		if (e) {
			text_fit(&a.c, F_UI, PAD, ty, a.c.w - 2 * PAD, trouble, a.t.muted);
		} else {
			char s[80], z[32];
			int larger = im.full_w > rw || im.full_h > rh;
			if ((larger || real) && button_right(&a, &right, y, real ? L("Sığdır") : L("Gerçek boyut"), B_PLAIN))
				real = !real, a.again = 1;
			size_text(z, sizeof z, bytes);
			fmt(s, sizeof s, "%d x %d, %s", im.full_w, im.full_h, z);
			text_fit(&a.c, F_UI, PAD, ty, right - PAD - GAP, s, a.t.muted);
			if (rw > 0 && rh > 0)
				show(rw, rh);
		}
		app_about(&a, path);
		app_show(&a);
	}
	return 0;
}
