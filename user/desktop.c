// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The desktop: it places the windows, draws them, and decides which of them
// gets the keyboard and the pointer. When it stops, the kernel starts it again
// and the windows of the other programs are still there.
#include "ask.h"
#include "habits.h"
#include "tone.h"
#include "gfx.h"
#include "lock.h"

#define BAR 30
#define TITLE 40
#define DOCK 72
#define ICON 48
#define ROUND 12
#define NF 32
#define REACH 34  // How far a window's shadow goes.

struct frame {
	int id, pid, x, y, w, h, min, max, rx, ry, rw, rh, seen;
	u32 *px;
	char title[NAME_MAX], app[32], about[256];
	int place;  // Which of the six places it opened in.
	int ghost;  // It leaves no trace.
};

static struct frame frames[NF], *order[NF];  // The last one in order is on top.
static int nframes, W, H, mx, my, dark, mods;
static int dx0, dy0, dx1, dy1;  // What must be drawn again, in units.
static int px, py, oldx, oldy, hot;  // The arrow, in dots. What it was on.
static struct settings set;
static u64 set_seen, remind_seen, remind_at;
static struct canvas back;
static u32 *screen, *wall;
static struct frame *drag, *grab, *under;  // Under: the one that the pointer was last in.
static int dragx, dragy, sizing, pressx, pressy;
static int asking, picked, nitems, confirm, model_there;
static struct field query;
// What was opened last. A program is noted when it is started from here, a document when a window shows it.
static char opened[PATH_MAX];

static void note_opening(const char *what)
{
	if (!strcmp(opened, what))
		return;
	strlcpy(opened, what, sizeof opened);
	habit_add(what);
}

static struct item items[7];
static char toast[200];
static u64 toast_until;

// The notice of a program that stopped by a fault, or ran out of memory. It stays in the
// corner for about 12 seconds. Its buttons open the program again, and ask the assistant why.
#define NOTICE_W 360
static struct {
	int on, ask, app;  // Ask: whether the assistant can say why. App: which one in the dock it is, or -1.
	u64 until;
	char head[96], why[120], question[200];
} notice;
static int notice_h(void) { return notice.ask || notice.app >= 0 ? 118 : 72; }
static int toast_y(void) { return BAR + 14 + (notice.on ? notice_h() + 10 : 0); }  // Below the notice.
enum { FULL = 1, LEFT, RIGHT };  // What f->max can be.

static void mark(int x, int y, int w, int h)
{
	x = MAX(x, 0), y = MAX(y, 0), w = MIN(w, W - x), h = MIN(h, H - y);
	if (w <= 0 || h <= 0)
		return;
	if (dx0 >= dx1)
		dx0 = x, dy0 = y, dx1 = x + w, dy1 = y + h;
	dx0 = MIN(dx0, x), dy0 = MIN(dy0, y), dx1 = MAX(dx1, x + w), dy1 = MAX(dy1, y + h);
}
static void mark_all(void) { dx0 = dy0 = 0, dx1 = W, dy1 = H; }
static void mark_frame(const struct frame *f) { mark(f->x - REACH, f->y - REACH, f->w + 2 * REACH, f->h + TITLE + 2 * REACH + REACH / 4); }

static void say(const char *s, int seconds)
{
	strlcpy(toast, s, sizeof toast);
	toast_until = now_us() + (u64)seconds * 1000000;
	mark_all();
}

static struct frame *top(void)
{
	for (int i = nframes; i--;)
		if (!order[i]->min)
			return order[i];
	return NULL;
}

static void post(struct frame *f, u32 type, int x, int y, u32 key, u32 ch)
{
	struct sz_event e = {type, x, y, key, ch, (u32)mods};
	if (f)
		SYS(SYS_DESK_SEND, f->id, &e);
}

static void raise(struct frame *f)
{
	struct frame *old = top();
	f->min = 0;
	int i = 0;
	while (order[i] != f)
		i++;
	for (; i + 1 < nframes; i++)
		order[i] = order[i + 1];
	order[i] = f;
	if (old != f)
		post(old, EV_BLUR, 0, 0, 0, 0);
	post(f, EV_FOCUS, 0, 0, 0, 0);
	mark_all();
}

static float sine(float x)  // For any x, and good enough for a picture.
{
	x -= 6.2831853f * (float)(int)(x / 6.2831853f);
	x += x < 0 ? 6.2831853f : 0;
	float k = x > 3.1415927f ? (x -= 3.1415927f, -1.0f) : 1.0f, p = x * (3.1415927f - x);
	return k * 16 * p / (49.348022f - 4 * p);
}

// Soft hills, one behind the other, under a sky.
static void paint_wall(void)
{
	static const u32 C[4][2][6] = {
		{{0xDDF1F4, 0xB6E3E4, 0x7FCDD0, 0x46AEB8, 0x1F8496, 0x145C73}, {0x0B1220, 0x12283A, 0x134150, 0x0F5A62, 0x0C4350, 0x08202D}},
		{{0xF7E6F1, 0xEDC6E2, 0xCFA0DC, 0xA27ACF, 0x7159B8, 0x473B8C}, {0x120F22, 0x2A1C46, 0x4A2A66, 0x5C357C, 0x3A2459, 0x1A1230}},
		{{0xEFF6E2, 0xCFE6B8, 0x9FCF8E, 0x66AE72, 0x3A855E, 0x1F5C4A}, {0x0C1712, 0x17301F, 0x20502F, 0x2A6B42, 0x1A4630, 0x0D241B}},
		{{0xFFF0DC, 0xFFD3A6, 0xFCA878, 0xEC7560, 0xB84A5C, 0x6F2E55}, {0x1C0F18, 0x401C2A, 0x762F36, 0xA84C3B, 0x5E2536, 0x2A1122}}};
	const u32 *c = C[set.wall][dark];
	int w = W * S, h = H * S;
	for (int x = 0; x < w; x++) {
		float u = (float)x / (float)w, top[6];
		for (int k = 1; k < 6; k++) {
			float f = (float)k;
			top[k] = (float)h * (.20f + .145f * f + .062f * sine(u * (2.6f + .5f * f) + f * 1.9f) + .028f * sine(u * (6.2f - .4f * f) + f * 2.7f));
		}
		int k = 0;
		for (int y = 0; y < h; y++) {
			while (k < 5 && (float)y >= top[k + 1])
				k++;
			// Lighter along its edge, and turning into the next color below.
			float from = k ? top[k] : 0, t = ((float)y - from) / ((float)h * (k ? .42f : .62f)), l = k ? 1 - t * 6 : 0, edge = k ? (float)y - from : 1;
			u32 v = 0xFF000000;
			int noise = (int)(((u32)(x * 7919) ^ (u32)(y * 104729)) * 2654435761u >> 24);
			t = MIN(t, 1), l = MAX(l, 0) * (dark ? 9 : 16);
			for (int i = 0; i < 24; i += 8) {
				float p = (float)(c[k] >> i & 255), q = (float)(c[MIN(k + 1, 5)] >> i & 255), n = p + (q - p) * t + l;
				if (edge < 1 && k) {  // A smooth step from the hill behind.
					float o = (float)(wall[MAX(y - 1, 0) * w + x] >> i & 255);
					n = o + (n - o) * edge;
				}
				v |= (u32)MIN(255, (int)(n + (float)noise / 256)) << i;
			}
			wall[y * w + x] = v;
		}
	}
}

static void apply(void)
{
	dark = set.dark;
	lang_set(set.lang);
	paint_wall();
	for (int i = 0; i < nframes; i++)
		post(order[i], EV_THEME, 0, 0, (u32)(dark | set.lang << 1), 0);
	static int loud = -1;
	if (set.sound != loud) {
		SYS(SYS_SOUND, SOUND_LEVEL, 0, set.sound);
		if (loud >= 0 && set.sound)
			tone_play(880, 160, 60);  // So loud is it now.
		loud = set.sound;
	}
	mark_all();
}

// Another program may have saved something since the desktop last looked. It must not be written over.
static void fresh(void) { set = settings_load(); }

static void change(void)
{
	int e = settings_save(set);
	set_seen = settings_version();
	apply();
	if (e < 0)
		say(error_text(e), 4);
}

// The kernel keeps the events. The ones there when the desktop starts are old, and so is an
// event that has not grown since it was last seen. A repeated event grows its count, so it is
// new again. The newest few are looked at each time, since a new event comes to the top.
struct known { u32 key, count; };
struct told { char name[32]; u64 at; };
static struct known known[EVENTS_MAX];
static int next_known;
static struct told told[8];

// What tells two events apart: their kind, their program and what went wrong.
static u32 key_of(const struct sz_record *r)
{
	u32 h = 2166136261u ^ r->kind << 8 ^ r->sub << 16 ^ (u32)r->num;
	for (const char *s = r->name; *s; s++)
		h = (h ^ (u8)*s) * 16777619u;
	return h;
}

// The name of a program as the person sees it, or else its file name.
static const char *shown_name(const char *name)
{
	for (int i = 0; i < LEN(APPS); i++)
		if (!strcmp(APPS[i].name, name))
			return L(APPS[i].title);
	return name;
}

// Whether a notice was given for this program in the last ten seconds. When it was not, this one is noted.
static int told_lately(const char *name, u64 now)
{
	struct told *slot = &told[0];
	for (int i = 0; i < LEN(told); i++)
		if (!strcmp(told[i].name, name)) {
			slot = &told[i];
			break;
		} else if (told[i].at < slot->at) {
			slot = &told[i];
		}
	if (!strcmp(slot->name, name) && now - slot->at < 10000000)
		return 1;
	strlcpy(slot->name, name, sizeof slot->name), slot->at = now;
	return 0;
}

static void tell(const struct sz_record *r)
{
	u64 now = now_us();
	if (told_lately(r->name, now))
		return;
	char name[32];
	strlcpy(name, shown_name(r->name), sizeof name);
	int fault = r->kind == EVT_FAULT;  // A program that got no memory may still run.
	fmt(notice.head, sizeof notice.head, fault ? L("%s çalışmayı durdurdu") : L("%s yeterli bellek bulamadı"), name);
	fmt(notice.question, sizeof notice.question, fault ? L("%s neden çalışmayı durdurdu?") : L("%s neden yeterli bellek bulamadı?"), name);
	if (fault)
		fmt(notice.why, sizeof notice.why, L("Sebebi: %s"), fault_text(r->sub));
	else
		strlcpy(notice.why, r->kind == EVT_LIMIT ? L("Bir programın alabileceği en çok belleğe ulaştı") : L("Bir programı kapatmak yer açar"), sizeof notice.why);
	notice.app = -1;
	for (int i = 0; i < LEN(APPS); i++)
		if (!strcmp(APPS[i].name, name))
			notice.app = i;
	notice.ask = model_there, notice.on = 1, notice.until = now + 12000000;
	mark_all();
}

// Looks at the newest events. The first look only remembers what is there already.
static void faults_check(void)
{
	static struct sz_record r[EVENTS_MAX];
	static int ready;
	int first = !ready;
	ready = 1;
	i64 n = SYS(SYS_EVENTS, r, first ? EVENTS_MAX : 6);
	for (i64 i = n - 1; i >= 0; i--) {  // The oldest first, so that the newest notice is the one shown.
		int k = -1;
		if (r[i].kind != EVT_FAULT && r[i].kind != EVT_NOMEM && (r[i].kind != EVT_LIMIT || r[i].sub != LIMIT_MEMORY))
			continue;
		u32 key = key_of(&r[i]);
		for (int j = 0; j < LEN(known); j++)
			if (known[j].key == key)
				k = j;
		if (k >= 0 && known[k].count == r[i].count)
			continue;
		if (k < 0)
			k = next_known, next_known = (next_known + 1) % LEN(known);
		known[k].key = key, known[k].count = r[i].count;
		if (!first)
			tell(&r[i]);
	}
}

// Other programs change the settings and add reminders by writing their files.
static void watch(void)
{
	u64 v = settings_version();
	if (v != set_seen || !set_seen) {
		struct settings was = set;
		set_seen = v ? v : 1;
		set = settings_load();
		if (memcmp(&was, &set, sizeof set))
			apply();
	}
	struct sz_time t;
	char what[PATH_MAX], m[200];
	SYS(SYS_TIME, &t);
	v = reminders_version();
	if (v != remind_seen || (remind_at && remind_at <= t.unix_s)) {
		if (reminder_due(t.unix_s, what, sizeof what, &remind_at)) {
			fmt(m, sizeof m, L("Hatırlatma: %s"), what);
			say(m, 60), tone_chime();
		}
		remind_seen = reminders_version();
	}
	faults_check();
}

static void name_of(int pid, char *out)
{
	static struct sz_proc p[64];
	i64 n = SYS(SYS_PROCS, p, 64);
	*out = 0;
	for (int i = 0; i < n; i++)
		if (p[i].pid == pid)
			strlcpy(out, p[i].name, 32);
}

static void refresh(void)
{
	static struct sz_win w[NF];
	i64 n = SYS(SYS_DESK_LIST, w, NF);
	for (int i = 0; i < nframes; i++)
		order[i]->seen = 0;
	for (int i = 0; i < n; i++) {
		struct frame *f = NULL;
		for (int k = 0; k < nframes; k++)
			if (order[k]->id == w[i].id)
				f = order[k];
		int new = !f;
		if (new) {
			int used = 0, step = 0;  // Each window opens in the first place that no other one took.
			for (int k = 0; k < nframes; k++)
				used |= 1 << order[k]->place;
			while (step < 5 && used >> step & 1)
				step++;
			for (int k = 0; k < NF && !f; k++)
				if (!frames[k].id)
					f = &frames[k];
			memset(f, 0, sizeof *f);
			f->id = w[i].id, f->pid = w[i].pid;
			f->x = MAX(8, (W - (int)w[i].w / S) / 2 - 90 + step * 36);
			f->y = MAX(BAR + 8, (H - DOCK - (int)w[i].h / S) / 2 - 60 + step * 28);
			// The whole window is in view, above the dock, unless it is too large for that.
			f->x = MAX(8, MIN(f->x, W - 8 - (int)w[i].w / S));
			f->y = MAX(BAR + 8, MIN(f->y, H - DOCK - 8 - TITLE - (int)w[i].h / S));
			f->place = step;
			name_of(f->pid, f->app);
			order[nframes++] = f;
		}
		int nw = (int)w[i].w / S, nh = (int)w[i].h / S;
		if (new || f->w != nw || f->h != nh || strcmp(f->title, w[i].title))
			mark_all();
		else if (w[i].damaged && !f->min)
			mark(f->x, f->y + TITLE, nw, nh);
		f->w = nw, f->h = nh, f->px = (u32 *)w[i].pixels, f->seen = 1;
		strlcpy(f->title, w[i].title, NAME_MAX);
		if (!w[i].ghost && strcmp(f->about, w[i].about) && !strncmp(w[i].about, "/documents/", 11) && w[i].about[strlen(w[i].about) - 1] != '/')
			note_opening(w[i].about);
		strlcpy(f->about, w[i].about, sizeof f->about);
		f->ghost = (int)w[i].ghost;
		if (new) {
			post(f, EV_THEME, 0, 0, (u32)(dark | set.lang << 1), 0);
			raise(f);
		}
	}
	int k = 0, lost = 0;
	for (int i = 0; i < nframes; i++) {
		struct frame *f = order[i];
		if (f->seen) {
			order[k++] = f;
			continue;
		}
		if (drag == f)
			drag = NULL;
		if (grab == f)
			grab = NULL;
		if (under == f)
			under = NULL;
		f->id = 0, lost = 1;
	}
	nframes = k;
	if (lost) {
		mark_all();
		if (top())
			post(top(), EV_FOCUS, 0, 0, 0, 0);
	}
}

static int ends_js(const char *p) { u64 n = strlen(p); return n > 3 && !strcmp(p + n - 3, ".js"); }

// `again`: a second window, even if there is one. With SPAWN_GHOST that one leaves no trace.
static void launch(const char *app, const char *arg, int again)
{
	char path[PATH_MAX];
	for (int i = nframes; !arg && !again && i--;)
		if (!strcmp(order[i]->app, app)) {
			raise(order[i]);
			return;
		}
	fmt(path, sizeof path, "/programs/%s", app);
	const char *argv[] = {app, arg, NULL};
	int e = spawn(path, argv, (int[]){-1, 1, 2}, SPAWN_DETACH | (again & SPAWN_GHOST));
	if (e >= 0 && !arg && !(again & SPAWN_GHOST))
		note_opening(app);
	if (e < 0) {
		char m[120];
		fmt(m, sizeof m, L("%s açılamadı: %s"), app, error_text(e));
		say(m, 4);
	}
}

// The one chat. It is a program with a pipe for its standard input: the desktop keeps the
// writing end, and also the reading end, so that it can see how much of the pipe is still
// unread. Then a line is never written when it would not fit, and the desktop never waits.
// Lines: "A" with a title, a tab and what the window is about, for what is meant; "Q" with a
// question, to be sent at once.
#define PIPE_MAX 8192  // The size of a pipe in the kernel.
static int chat_pid, chat_in = -1, chat_out = -1;

static int chat_alive(void)
{
	static struct sz_proc p[64];
	i64 n = SYS(SYS_PROCS, p, 64);
	for (i64 i = 0; i < n; i++)
		if (p[i].pid == chat_pid && p[i].state != PROC_FREE && p[i].state != PROC_ZOMBIE)
			return 1;
	return 0;
}

// Closes the pipe of a chat that has ended.
static void chat_stop(void)
{
	if (chat_out >= 0)
		close(chat_out);
	if (chat_in >= 0)
		close(chat_in);
	chat_pid = 0, chat_in = chat_out = -1;
}

static void chat_start(void)
{
	int p[2];
	chat_stop();
	if (SYS(SYS_PIPE, p) < 0)
		return;
	chat_pid = spawn("/programs/chat", (const char *[]){"chat", "--desk", NULL}, (int[]){p[0], 1, 2}, SPAWN_DETACH);
	chat_in = p[0], chat_out = p[1];
	if (chat_pid <= 0)
		chat_stop();
}

// Keeps a line free of tabs and newlines, which end a line, and of nothing else.
static void one_line(char *out, const char *s, u64 n)
{
	strlcpy(out, s, n);
	for (char *c = out; *c; c++)
		if (*c == '\t' || *c == '\n' || *c == '\r')
			*c = ' ';
}

// Gives the chat a line. "A" with a title and what it is about, or "Q" with a question. The
// kind 0 only opens the chat, or raises it when it is there already.
static void to_chat(int kind, const char *s, const char *about)
{
	char line[600], t[NAME_MAX], w[256];
	if (!chat_pid || !chat_alive())
		chat_start();
	if (!chat_pid)
		return;
	for (int i = 0; i < nframes; i++)
		if (!strcmp(order[i]->app, "chat")) {
			raise(order[i]);
			break;
		}
	if (!kind)
		return;
	if (kind == 'A') {
		one_line(t, s, sizeof t), one_line(w, about ? about : "", sizeof w);
		fmt(line, sizeof line, "A%s\t%s\n", t, w);
	} else {
		one_line(w, s, sizeof w);
		fmt(line, sizeof line, "Q%s\n", w);
	}
	u64 n = strlen(line);
	// When the chat has not read what was sent before, the line is left out. What was said
	// there is worth more than one line, so the chat is never replaced.
	if (SYS(SYS_POLL, chat_in, 0) + (i64)n <= PIPE_MAX)
		SYS(SYS_WRITE, chat_out, line, n);
}

// Makes a window fill the screen or one half of it, or gives its size back.
static void place(struct frame *f, int how)
{
	if (!f->max)
		f->rx = f->x, f->ry = f->y, f->rw = f->w, f->rh = f->h;
	f->max = how;
	if (how) {
		f->x = how == RIGHT ? W / 2 : 0, f->y = BAR;
		post(f, EV_RESIZE, how == FULL ? W : W / 2, H - BAR - TITLE - DOCK, 0, 0);
	} else {
		f->x = f->rx, f->y = f->ry;
		post(f, EV_RESIZE, f->rw, f->rh, 0, 0);
	}
	mark_all();
}

// Drawing.

// Frosted glass: what is behind, blurred, with a tint over it.
static void glass(int x, int y, int w, int h, int r, u32 tint)
{
	enum { Q = 8, MW = 340, MH = 24 };
	static short m[2][MH + 1][MW + 1][3];
	struct canvas *c = &back;
	int X = x * S, Y = y * S, WW = w * S, HH = h * S, n = MIN(MW, WW / Q), k = MIN(MH, HH / Q);
	for (int j = 0; j < k; j++)
		for (int i = 0; i < n; i++)
			for (int b = 0; b < 3; b++) {
				int sum = 0;
				for (int q = 0; q < 4; q++)
					sum += (int)(c->px[(Y + j * Q + q / 2 * 4 + 1) * c->stride + X + i * Q + q % 2 * 4 + 1] >> b * 8 & 255);
				m[0][j][i][b] = (short)(sum * 4);
			}
	for (int pass = 0; pass < 4; pass++)  // Along one way, then the other, twice.
		for (int j = 0; j < k; j++)
			for (int i = 0; i < n; i++)
				for (int b = 0; b < 3; b++) {
					int sum = 0;
					for (int q = -2; q <= 2; q++)
						sum += pass % 2 ? m[1][MAX(0, MIN(k - 1, j + q))][i][b] : m[0][j][MAX(0, MIN(n - 1, i + q))][b];
					m[!(pass % 2)][j][i][b] = (short)(sum / 5);
				}
	u32 a = tint >> 24, line_[W * S];
	for (int j = MAX(Y, c->y0 * S); j < MIN(Y + HH, c->y1 * S); j++) {
		int v = MAX(0, (j - Y) * 16 / Q - 8), vj = MIN(v / 16, k - 1), vk = MIN(vj + 1, k - 1), vf = v % 16;
		for (int i = 0; i < WW; i++) {
			int u = MAX(0, i * 16 / Q - 8), ui = MIN(u / 16, n - 1), uk = MIN(ui + 1, n - 1), uf = u % 16;
			u32 out = 0xFF000000;
			for (int b = 0; b < 3; b++) {
				int top = m[0][vj][ui][b] * (16 - uf) + m[0][vj][uk][b] * uf, low = m[0][vk][ui][b] * (16 - uf) + m[0][vk][uk][b] * uf;
				u32 behind = (u32)(top * (16 - vf) + low * vf) >> 12;
				out |= ((tint >> b * 8 & 255) * a + behind * (255 - a)) / 255 << b * 8;
			}
			line_[i] = out;
		}
		// The round corners keep what was there.
		int from = 0, e = MIN(j - Y, Y + HH - 1 - j), R = r * S;
		if (e < R) {
			float d = (float)(R - e) - .5f;
			from = R - (int)(__builtin_sqrtf((float)(R * R) - d * d) + .5f);
		}
		int x0 = MAX(X + from, c->x0 * S), x1 = MIN(X + WW - from, c->x1 * S);
		if (x1 > x0)
			memcpy(c->px + j * c->stride + x0, line_ + x0 - X, (u64)(x1 - x0) * 4);
	}
}

static int title_button(const struct frame *f, int k) { return f->x + f->w - 34 - k * 30; }
// Every window but the chat has the logo of Sense, left of its buttons. It asks about the window.
// A window that leaves no trace has none: the logo would carry what it is about into the chat.
static int has_logo(const struct frame *f) { return !f->ghost && strcmp(f->app, "chat") != 0; }

static void draw_frame(struct frame *f, int focused)
{
	const struct theme *t = &THEMES[dark];
	int x = f->x, y = f->y, w = f->w, h = f->h + TITLE;
	struct canvas *c = &back;
	if (x - REACH >= c->x1 || y - REACH >= c->y1 || x + w + REACH <= c->x0 || y + h + REACH * 2 <= c->y0)
		return;
	if (!f->max)
		shadow(c, x, y, w, h, ROUND, REACH, focused ? (dark ? 150 : 56) : dark ? 90 : 30);
	rrect(c, x, y, w, f->h < 2 * ROUND ? h : TITLE + ROUND, f->max ? 0 : ROUND, t->bg);
	int R = ROUND * S;
	for (int j = MAX(0, (c->y0 - y - TITLE) * S); j < MIN(f->h, c->y1 - y - TITLE) * S; j++) {
		int cut = 0, low = f->h * S - j;
		u32 *p = c->px + ((y + TITLE) * S + j) * c->stride + x * S;
		const u32 *q = f->px + j * w * S;
		if (!f->max && low <= R) {
			float d = (float)(R - low) + .5f, e = (float)R - __builtin_sqrtf((float)(R * R) - d * d);
			cut = (int)e + 1;
			u32 a = (u32)((1 - (e - (float)(int)e)) * 255);
			for (int side = 0; side < 2; side++) {
				int i = side ? w * S - cut : cut - 1, X = x * S + i;
				if (X >= c->x0 * S && X < c->x1 * S)
					for (int b = 0; b < 24; b += 8)
						p[i] = (p[i] & ~(255u << b)) | ((q[i] >> b & 255) * a + (p[i] >> b & 255) * (255 - a)) / 255 << b;
			}
		}
		int from = MAX(cut, (c->x0 - x) * S), to = MIN(w * S - cut, (c->x1 - x) * S);
		if (to > from)
			memcpy(p + from, q + from, (u64)(to - from) * 4);
	}
	rframe(c, x, y, w, h, f->max ? 0 : ROUND, .5f, dark ? 0x38FFFFFF : 0x30000000);
	int tag = f->ghost ? text_w(F_SMALL, L("Gizli")) + 2 * GAP : 0;
	text_fit(c, F_BOLD, x + PAD, y + (TITLE - text_h(F_BOLD)) / 2, w - (has_logo(f) ? 160 : 130) - (tag ? tag + GAP : 0), f->title, focused ? t->text : t->muted);
	if (tag) {  // It says so for as long as it is open.
		int tx = x + w - 130 - tag + PAD, ty = y + (TITLE - 20) / 2;
		rrect(c, tx, ty, tag, 20, 10, t->hover);
		text(c, F_SMALL, tx + GAP, ty + (20 - text_h(F_SMALL)) / 2, L("Gizli"), t->accent);
	}
	for (int k = 0; k < 3 + has_logo(f); k++) {
		int bx = title_button(f, k), by = y + 6, on = mx >= bx && mx < bx + 28 && my >= by && my < by + 28;
		u32 col = on && !k ? 0xFFFFFFFF : focused ? t->text : t->muted;
		float cx = (float)bx + 14, cy = (float)by + 14;
		if (k == 3) {
			if (on)
				rrect(c, bx, by, 28, 28, 8, t->hover);
			logo(c, cx, cy, 20, 255);
			continue;
		}
		if (on)
			rrect(c, bx, by, 28, 28, 8, k ? t->hover : t->danger);
		if (k == 0)
			line(c, cx - 4, cy - 4, cx + 4, cy + 4, 1.5f, col), line(c, cx - 4, cy + 4, cx + 4, cy - 4, 1.5f, col);
		else if (k == 1)
			rframe(c, bx + 9, by + 9, 10, 10, 2, 1.4f, col);
		else
			line(c, cx - 4, cy, cx + 4, cy, 1.5f, col);
	}
}

static struct menu menu;  // Of the right button.

static int dock_x(int i) { return (W - LEN(APPS) * (ICON + 14) + 14) / 2 + i * (ICON + 14); }
static int in_box(int x, int y, int w, int h) { return mx >= x && my >= y && mx < x + w && my < y + h; }

static void draw_dock(void)
{
	const struct theme *t = &THEMES[dark];
	int x = dock_x(0) - 12, y = H - DOCK + 2, w = LEN(APPS) * (ICON + 14) + 10;
	shadow(&back, x, y, w, 64, 20, 18, 60);
	glass(x, y, w, 64, 20, dark ? 0x7022252C : 0x80FFFFFF);
	rframe(&back, x, y, w, 64, 20, .5f, dark ? 0x40FFFFFF : 0x90FFFFFF);
	for (int i = 0; i < LEN(APPS); i++) {
		int ix = dock_x(i), on = in_box(ix - 7, y, ICON + 14, 64) && !menu.open, run = 0;
		for (int k = 0; k < nframes; k++)
			run |= !strcmp(order[k]->app, APPS[i].name);
		app_icon(&back, (enum icon)APPS[i].icon, ix, y + 6 - (on ? 4 : 0), ICON);
		if (run)
			circle(&back, (float)ix + ICON / 2, (float)y + 59, 1.75f, t->text);
		if (on) {
			int tw = text_w(F_UI, L(APPS[i].title)) + 20, tx = ix + ICON / 2 - tw / 2;
			shadow(&back, tx, y - 34, tw, 26, 8, 10, 50);
			rrect(&back, tx, y - 34, tw, 26, 8, t->panel);
			rframe(&back, tx, y - 34, tw, 26, 8, .5f, t->line);
			text(&back, F_UI, tx + 10, y - 34 + (26 - text_h(F_UI)) / 2, L(APPS[i].title), t->text);
		}
	}
}

static void clock_text(char *b, u64 n)
{
	struct date d = today();
	const char *day = L(DAYS[d.weekday]), *month = L(MONTHS[d.month - 1]);
	if (set.lang)
		fmt(b, n, "%s, %d %s  %02d:%02d", day, d.day, month, d.hour, d.minute);
	else
		fmt(b, n, "%d %s %s  %02d:%02d", d.day, month, day, d.hour, d.minute);
}

static void draw_bar(void)
{
	const struct theme *t = &THEMES[dark];
	char b[64];
	int ty = (BAR - text_h(F_UI)) / 2;
	glass(0, 0, W, BAR, 0, dark ? 0x9016181D : 0x90FFFFFF);
	logo(&back, 21, BAR / 2 - .5f, 24, 255);
	text(&back, F_BOLD, 38, ty, "Sense", t->text);
	int x = W / 2 - 170, on = in_box(x, 3, 340, 24);
	rrect(&back, x, 3, 340, 24, 12, dark ? (on ? 0x38FFFFFF : 0x20FFFFFF) : on ? 0xE0FFFFFF : 0x90FFFFFF);
	icon(&back, I_SEARCH, (float)x + 9, 7, 16, t->muted);
	text(&back, F_UI, x + 30, ty, L("Ne yapmak istiyorsun?"), t->muted);
	text(&back, F_SMALL, x + 328 - text_w(F_SMALL, L("Ctrl+Boşluk")), ty + 1, L("Ctrl+Boşluk"), t->muted);
	clock_text(b, sizeof b);
	text(&back, F_UI, W - 14 - text_w(F_UI, b), ty, b, t->text);
	int rx = W - 34 - text_w(F_UI, b) - 100;
	for (int k = 0; k < 3; k++)
		if (in_box(rx + k * 32, 2, 28, 26))
			rrect(&back, rx + k * 32, 3, 28, 24, 8, dark ? 0x30FFFFFF : 0x80FFFFFF);
	text(&back, F_SMALL, rx + 14 - text_w(F_SMALL, set.lang ? "EN" : "TR") / 2, ty + 1, set.lang ? "EN" : "TR", t->text);
	icon(&back, dark ? I_SUN : I_MOON, (float)rx + 37, 5, 18, t->text);
	icon(&back, I_POWER, (float)rx + 69, 5, 18, t->text);
}

static int right_button(int k)
{
	char b[64];
	clock_text(b, sizeof b);
	return in_box(W - 34 - text_w(F_UI, b) - 100 + k * 32, 0, 32, BAR);
}

#define ASK_W 640
#define ASK_Y 110
#define ROW 42

// The index of the files follows them. It needs the model, so it is renewed only while
// the model is awake anyway, because somebody has just asked it something.
static void keep_index(void)
{
	static struct sz_proc pl[64];
	static u64 last;
	struct sz_info si = {0};
	u64 t = now_us();
	model_there = SYS(SYS_INFO, &si) >= 0 && (si.model_mb || si.away_mb);
	if (!model_there || t < 180000000 || t - last < 60000000)
		return;
	last = t;
	if (si.model_mb < 512)  // A model that can describe a file.
		return;
	i64 n = SYS(SYS_PROCS, pl, 64);
	for (i64 i = 0; i < n; i++)
		if (!strcmp(pl[i].name, "model")) {
			spawn("/programs/index", (const char *[]){"index", NULL}, (int[]){-1, -1, -1}, SPAWN_DETACH);
			return;
		}
}

static int ask_height(void) { return 66 + MAX(nitems, 1) * ROW + 10; }

static void draw_ask(void)
{
	const struct theme *t = &THEMES[dark];
	int x = (W - ASK_W) / 2, h = ask_height();
	shadow(&back, x, ASK_Y, ASK_W, h, 18, 50, dark ? 170 : 110);
	rrect(&back, x, ASK_Y, ASK_W, h, 18, dark ? 0xF823262D : 0xFAFFFFFF);
	rframe(&back, x, ASK_Y, ASK_W, h, 18, .5f, dark ? 0x38FFFFFF : 0x30000000);
	logo(&back, (float)x + 32, ASK_Y + 33, 34, 255);
	struct canvas in = clip(back, x + 58, ASK_Y, ASK_W - 74, h);
	int ty = ASK_Y + 33 - text_h(F_TITLE) / 2;
	int caret = text_wn(F_TITLE, query.s, query.at), shift = MAX(0, caret - (ASK_W - 90));
	text(&in, F_TITLE, x + 60 - shift, ty, query.s[0] ? query.s : L("Ne yapmak istiyorsun?"), query.s[0] ? t->text : t->muted);
	fill(&in, x + 60 + caret - shift, ty, 2, text_h(F_TITLE), t->accent);
	fill(&back, x + 14, ASK_Y + 62, ASK_W - 28, 1, t->line);
	int y = ASK_Y + 68;
	if (!nitems)
		text(&back, F_UI, x + 24, y + 12, query.s[0] ? L("Bunu anlamadım. Başka sözlerle dener misin?") :
		     L("Örnek: hesap makinesini aç, 10 dakika sonra çayı hatırlat, 12 * (3 + 4), diskte yer var mı"), t->muted);
	for (int i = 0; i < nitems; i++, y += ROW) {
		static const int ic[] = {I_SEARCH, I_CALC, 0, I_FILE, I_NOTE, I_SUN, I_TASKS, I_POWER, I_CALENDAR, I_GEAR, I_CHAT, I_GLOBE};
		int sel = i == picked;
		const char *l = items[i].label;
		if (sel)
			rrect(&back, x + 8, y, ASK_W - 16, ROW - 2, 10, t->hover);
		if (items[i].kind == ASK_APP)
			app_icon(&back, (enum icon)APPS[items[i].value].icon, x + 18, y + 6, 28);
		else
			icon(&back, (enum icon)ic[items[i].kind], (float)x + 20, (float)y + 8, 24, t->accent);
		if (sel && confirm)
			l = items[i].value == POWER_OFF ? L("Emin misin? Kapatmak için bir daha Enter'a bas")
							: L("Emin misin? Yeniden başlatmak için bir daha Enter'a bas");
		text_fit(&back, F_UI, x + 58, y + (ROW - 2 - text_h(F_UI)) / 2, ASK_W - 130, l, sel && confirm ? t->danger : t->text);
		if (sel && items[i].kind != ASK_INFO)
			text(&back, F_SMALL, x + ASK_W - 24 - text_w(F_SMALL, "Enter"), y + 12, "Enter", t->muted);
	}
}

#define CW 34
#define CH 48
static u8 arrow[2][CH][CW];  // How much of the outline, and of the inside, is in each dot.

static void make_arrow(void)
{
	static const float P[7][2] = {{0, 0}, {0, 16.6f}, {3.9f, 13.1f}, {6.5f, 19}, {9.1f, 17.9f}, {6.6f, 12.1f}, {11.8f, 11.7f}};
	for (int j = 0; j < CH; j++)
		for (int i = 0; i < CW; i++) {
			float x = ((float)i + .5f) / S - 1.5f, y = ((float)j + .5f) / S - 1.5f, best = 1e9f;
			int in = 0;
			for (int k = 0; k < 7; k++) {
				const float *a = P[k], *b = P[(k + 1) % 7];
				float dx = b[0] - a[0], dy = b[1] - a[1], u = ((x - a[0]) * dx + (y - a[1]) * dy) / (dx * dx + dy * dy);
				u = MAX(0, MIN(1, u));
				float ex = x - a[0] - u * dx, ey = y - a[1] - u * dy;
				best = MIN(best, ex * ex + ey * ey);
				if ((a[1] > y) != (b[1] > y) && x < a[0] + (y - a[1]) * dx / dy)
					in = !in;
			}
			float d = __builtin_sqrtf(best) * (in ? -S : S);
			arrow[0][j][i] = (u8)(255 * MAX(0, MIN(1, 1.25f * S - d + .5f)));
			arrow[1][j][i] = (u8)(255 * MAX(0, MIN(1, .5f - d)));
		}
}

// Puts a part of the picture on the screen, with the arrow over it, row by row,
// so the arrow never goes away for a moment. All in dots.
static void show(int x0, int y0, int x1, int y1)
{
	static u32 row[4096];
	x0 = MAX(x0, 0), y0 = MAX(y0, 0), x1 = MIN(x1, W * S), y1 = MIN(y1, H * S);
	int ax = px - 3, ay = py - 3;
	for (int y = y0; y < y1 && x1 > x0; y++) {
		u32 *from = back.px + y * W * S;
		if (y >= ay && y < ay + CH && ax < x1 && ax + CW > x0) {
			memcpy(row + x0, from + x0, (u64)(x1 - x0) * 4);
			for (int x = MAX(ax, x0); x < MIN(ax + CW, x1); x++) {
				u32 o = arrow[0][y - ay][x - ax], n = arrow[1][y - ay][x - ax], v = 0xFF000000;
				for (int b = 0; b < 24; b += 8) {
					u32 p = ((row[x] >> b & 255) * (255 - o) + 255 * o) / 255;
					v |= (p * (255 - n) + (0x15181Du >> b & 255) * n) / 255 << b;
				}
				row[x] = v;
			}
			from = row;
		}
		memcpy(screen + y * W * S + x0, from + x0, (u64)(x1 - x0) * 4);
	}
}

static void show_arrow(void)
{
	int x = oldx, y = oldy;
	oldx = px, oldy = py;
	show(x - 3, y - 3, x - 3 + CW, y - 3 + CH);
	show(px - 3, py - 3, px - 3 + CW, py - 3 + CH);
}

// The desktop as a program that gfx.c knows, for its buttons and its menu. With a click it
// draws nothing.
static struct app as_app(u32 type, int click)
{
	return (struct app){.c = click ? clip(back, 0, 0, 0, 0) : back, .t = THEMES[dark], .mx = mx, .my = my, .px = mx, .py = my,
			    .clicked = click, .ev = {.type = type, .x = mx, .y = my}};
}

// Draws the buttons of the notice, or does what the one under the pointer is for.
static void notice_buttons(int click)
{
	struct app a = as_app(click ? EV_UP : EV_NONE, click);
	int x = W - 2 * PAD, y = BAR + 14 + notice_h() - PAD - CTL;
	if (notice.ask && button_right(&a, &x, y, L("Nedenini sor"), B_MAIN))
		to_chat('Q', notice.question, NULL);
	if (notice.app >= 0 && button_right(&a, &x, y, L("Yeniden aç"), notice.ask ? B_PLAIN : B_MAIN))
		launch(APPS[notice.app].name, NULL, 1);
}

// The menu of the right button, for an icon in the dock, a window, or the empty desktop.
enum { DM_NEW = 1, DM_GHOST, DM_MIN, DM_FULL, DM_LEFT, DM_RIGHT, DM_CLOSE, DM_ASK, DM_FILES, DM_THEME, DM_SETTINGS, DM_ASK_WINDOW, DM_LOCK };
static void open_ask(const char *text), lock_screen(void);
static int menu_app;             // The icon, or -1.
static struct frame *menu_frame;  // The window, or none.

static int menu_choices(struct choice *m)
{
	int k = 0, runs = 0;
	for (int i = 0; menu_app >= 0 && i < nframes; i++)
		runs |= !strcmp(order[i]->app, APPS[menu_app].name);
	if (menu_app >= 0) {
		if (strcmp(APPS[menu_app].name, "chat")) {  // There is one chat, so no second one.
			m[k++] = (struct choice){N("Yeni pencere"), NULL, DM_NEW, B_PLAIN};
			m[k++] = (struct choice){N("Gizli pencere"), NULL, DM_GHOST, B_PLAIN};
			m[k++] = (struct choice){0};
		}
		m[k++] = (struct choice){N("Pencerelerini kapat"), NULL, DM_CLOSE, runs ? B_PLAIN : B_OFF};
	} else if (menu_frame) {
		if (has_logo(menu_frame)) {
			m[k++] = (struct choice){N("Sense'e sor"), NULL, DM_ASK_WINDOW, B_PLAIN};
			m[k++] = (struct choice){0};
		}
		m[k++] = (struct choice){N("Küçült"), NULL, DM_MIN, B_PLAIN};
		m[k++] = (struct choice){menu_frame->max ? N("Eski boyu") : N("Büyüt"), menu_frame->max ? "Alt+↓" : "Alt+↑", DM_FULL, B_PLAIN};
		m[k++] = (struct choice){0};
		m[k++] = (struct choice){N("Sol yarıya yerleştir"), "Alt+←", DM_LEFT, B_PLAIN};
		m[k++] = (struct choice){N("Sağ yarıya yerleştir"), "Alt+→", DM_RIGHT, B_PLAIN};
		m[k++] = (struct choice){0};
		m[k++] = (struct choice){N("Kapat"), "Alt+F4", DM_CLOSE, B_PLAIN};
	} else {
		m[k++] = (struct choice){N("Bir şey iste"), N("Ctrl+Boşluk"), DM_ASK, B_PLAIN};
		m[k++] = (struct choice){0};
		m[k++] = (struct choice){N("Dosyalar"), NULL, DM_FILES, B_PLAIN};
		m[k++] = (struct choice){N("Ayarlar"), NULL, DM_SETTINGS, B_PLAIN};
		m[k++] = (struct choice){0};
		m[k++] = (struct choice){dark ? N("Açık temaya geç") : N("Koyu temaya geç"), NULL, DM_THEME, B_PLAIN};
		m[k++] = (struct choice){N("Ekranı kilitle"), "Super+L", DM_LOCK, B_PLAIN};
	}
	return k;
}

static void open_menu(int app, struct frame *f)
{
	struct choice m[12];
	menu_app = app, menu_frame = f;
	int n = menu_choices(m), h = 2 * GAP;
	for (int i = 0; i < n; i++)
		h += m[i].label ? LINE : GAP + 1;
	menu = (struct menu){2, app >= 0 ? dock_x(app) - 92 : mx, app >= 0 ? H - DOCK - h : my, -1, 0, 0, 0};
	mark_all();
}

static void minimize(struct frame *f)
{
	f->min = 1;
	post(f, EV_BLUR, 0, 0, 0, 0);
	mark_all();
}

static void menu_do(int id)
{
	struct frame *f = menu_frame;
	switch (id) {
	case DM_NEW: launch(APPS[menu_app].name, NULL, 1); break;
	case DM_GHOST: launch(APPS[menu_app].name, NULL, SPAWN_GHOST); break;
	case DM_MIN: minimize(f); break;
	case DM_FULL: place(f, f->max ? 0 : FULL); break;
	case DM_LEFT: place(f, LEFT); break;
	case DM_RIGHT: place(f, RIGHT); break;
	case DM_CLOSE:
		for (int i = 0; i < nframes; i++)
			if (menu_app >= 0 ? !strcmp(order[i]->app, APPS[menu_app].name) : order[i] == f)
				post(order[i], EV_CLOSE, 0, 0, 0, 0);
		break;
	case DM_ASK: open_ask(""); break;
	case DM_ASK_WINDOW: to_chat('A', f->title, f->about); break;
	case DM_FILES: launch("files", NULL, 0); break;
	case DM_SETTINGS: launch("settings", NULL, 0); break;
	case DM_THEME: fresh(), set.dark = !set.dark, change(); break;
	case DM_LOCK: lock_screen(); break;
	}
}

// Gives the menu an event, or draws it when there is none.
static void run_menu(u32 type, int click, u32 key, u32 ch)
{
	struct choice m[12];
	int there = !menu_frame, at = menu.at;
	for (int i = 0; i < nframes; i++)
		there |= order[i] == menu_frame;
	if (!there) {  // Its window has gone.
		menu.open = 0, mark_all();
		return;
	}
	struct app a = as_app(type, click || type != EV_NONE);
	a.clicked = click, a.ev.key = key, a.ev.ch = ch;
	int n = menu_choices(m);
	menu_begin(&a, &menu);
	int id = menu_end(&a, &menu, m, n);
	if (type != EV_NONE && (at != menu.at || !menu.open))
		mark_all();
	menu_do(id);
}

static void draw_notice(void)
{
	const struct theme *t = &THEMES[dark];
	int x = W - NOTICE_W - 16, y = BAR + 14, h = notice_h();
	shadow(&back, x, y, NOTICE_W, h, ROUND, 24, dark ? 150 : 90);
	rrect(&back, x, y, NOTICE_W, h, ROUND, t->panel);
	rframe(&back, x, y, NOTICE_W, h, ROUND, .5f, dark ? 0x38FFFFFF : 0x30000000);
	circle(&back, (float)x + PAD + 4, (float)y + 26, 4, t->danger);
	text_fit(&back, F_BOLD, x + PAD + 20, y + 26 - text_h(F_BOLD) / 2, NOTICE_W - 80, notice.head, t->text);
	text_fit(&back, F_UI, x + PAD + 20, y + 48 - text_h(F_UI) / 2, NOTICE_W - 52, notice.why, t->muted);
	float cx = (float)x + NOTICE_W - 21, cy = (float)y + 26;
	line(&back, cx - 4, cy - 4, cx + 4, cy + 4, 1.5f, t->muted), line(&back, cx - 4, cy + 4, cx + 4, cy - 4, 1.5f, t->muted);
	notice_buttons(0);
}

// The screens of the lock cover all of it. With a click it draws nothing.
static void run_lock(int click)
{
	struct app a = as_app(click ? EV_UP : EV_NONE, click);
	a.t = THEMES[lock_covers() || dark];
	lock_ui(&a, mods & MOD_CAPS);
}

// How the screen of the lock looks and which keys there are, before the disk with the settings is open.
static int hint(void) { return (set.lang ? 0 : DISK_TR) | (set.us_keys ? DISK_US : 0) | (dark ? DISK_DARK : 0); }

static void lock_show(int mode)
{
	for (int i = 0; lock_mode == LOCK_AWAY && i < nframes; i++)  // No key stays down.
		if (order[i] == top())
			post(order[i], EV_BLUR, 0, 0, 0, 0);
	menu.open = 0, asking = 0, drag = grab = NULL;
	lock_open(mode);
	mark_all();
}

// The state of the lock, and what a program asked to show.
static void lock_watch(void)
{
	static const int MODE[] = {LOCK_AWAY, LOCK_SCREEN, LOCK_NEW, LOCK_CHANGE, LOCK_REMOVE};
	i64 l = SYS(SYS_LOCK, DISK_LOOK);
	int state = (int)l & 3, asked = (int)(l / DISK_ASKED);
	if (l < 0)
		return;
	if (state == LOCK_SHUT && lock_mode != LOCK_BOOT) {
		set.lang = !(l & DISK_TR), set.us_keys = !!(l & DISK_US), set.dark = !!(l & DISK_DARK);
		apply();
		lock_show(LOCK_BOOT);
	} else if (state != LOCK_SHUT && lock_mode == LOCK_BOOT) {  // Opened at the other end, in the console.
		lock_show(LOCK_AWAY);
	}
	static int home_on;
	if (state != LOCK_SHUT && !home_on)  // It ends at once when no other machine is known.
		home_on = 1, spawn("/programs/home", (const char *[]){"home", "stay", NULL}, (int[]){-1, -1, -1}, SPAWN_DETACH);
	if (state == LOCK_OPEN && (l & (DISK_TR | DISK_US | DISK_DARK)) != hint())
		SYS(SYS_LOCK, DISK_HINT, hint());
	// No program takes a sheet away while somebody types into it, but the screen may always be locked.
	if (asked > 0 && asked < LEN(MODE) && (lock_mode == LOCK_AWAY || (asked == ASK_SCREEN && !lock_covers())))
		lock_show(MODE[asked]);
}

static void lock_screen(void)
{
	if (lock_mode == LOCK_AWAY)
		lock_show((SYS(SYS_LOCK, DISK_LOOK) & 3) == LOCK_OPEN ? LOCK_SCREEN : LOCK_NEW);
}

static void draw(void)
{
	int bar_x = dock_x(0) - 30, bar_y = H - DOCK - 16;
	// Glass shows what is around it, so it is drawn whole or not at all.
	if (dy0 < BAR)
		mark(0, 0, W, BAR);
	if (dy1 > bar_y && dx1 > bar_x && dx0 < W - bar_x)
		mark(bar_x, bar_y, W - 2 * bar_x, H - bar_y);
	back = clip(canvas_of(back.px, W, H), dx0, dy0, dx1 - dx0, dy1 - dy0);
	int x = dx0 * S, w = (dx1 - dx0) * S;
	for (int y = dy0 * S; y < dy1 * S; y++)
		memcpy(back.px + y * W * S + x, wall + y * W * S + x, (u64)w * 4);
	struct frame *t = top();
	int covers = lock_covers();
	for (int i = 0; i < nframes && !covers; i++)
		if (!order[i]->min)
			draw_frame(order[i], order[i] == t && !asking);
	if (dy1 > bar_y && dx1 > bar_x && dx0 < W - bar_x && !covers)
		draw_dock();
	if (dy0 < BAR && !covers)
		draw_bar();
	if (asking)
		draw_ask();
	if (toast[0] && !covers) {
		const struct theme *th = &THEMES[dark];
		int n = text_w(F_UI, toast) + 32, at = W - n - 16;
		int ty = toast_y();
		shadow(&back, at, ty, n, 38, 12, 24, 90);
		rrect(&back, at, ty, n, 38, 12, th->panel);
		rframe(&back, at, ty, n, 38, 12, .5f, dark ? 0x38FFFFFF : 0x30000000);
		text(&back, F_UI, at + 16, ty + (38 - text_h(F_UI)) / 2, toast, th->text);
	}
	if (notice.on && !covers)
		draw_notice();
	if (menu.open)
		run_menu(EV_NONE, 0, 0, 0);
	if (lock_mode)
		run_lock(0);
	show(x, dy0 * S, x + w, dy1 * S);
	dx0 = dx1 = 0;
	if (px != oldx || py != oldy)
		show_arrow();
}

// What the person does.

// What the words in the bar can mean. Without words it is what the person is likely to open now.
static int find_items(void)
{
	static struct habit h[12];
	struct sz_time t;
	struct sz_stat st;
	int n = 0;
	if (query.s[0])
		return ask(query.s, items, LEN(items));
	char *log = read_file(HABITS, NULL);
	if (!log)
		return 0;
	SYS(SYS_TIME, &t);
	int k = habits_rank(log, t.unix_s, date_of(t.unix_s).hour, opened, h, LEN(h));
	free(log);
	for (int i = 0; i < k && n < 4; i++) {
		struct item *it = &items[n];
		it->value = 0;
		strlcpy(it->arg, h[i].what, sizeof it->arg);
		int here = 0;  // What has a window already is in view, or in the dock.
		for (int f = 0; f < nframes; f++)
			here |= !strcmp(order[f]->app, h[i].what) || !strcmp(order[f]->about, h[i].what);
		if (here)
			continue;
		if (h[i].what[0] == '/') {
			if (stat(h[i].what, &st) < 0)  // It was moved or deleted.
				continue;
			it->kind = ASK_OPEN;
			fmt(it->label, sizeof it->label, "%s", h[i].what + (strncmp(h[i].what, "/documents/", 11) ? 0 : 11));
			n++;
			continue;
		}
		for (int a = 0; a < LEN(APPS); a++)
			if (!strcmp(APPS[a].name, h[i].what)) {
				it->kind = ASK_APP, it->value = a;
				strlcpy(it->label, L(APPS[a].title), sizeof it->label);
				n++;
				break;
			}
	}
	return n;
}

static void open_ask(const char *s)
{
	asking = 1, confirm = 0, picked = 0;
	strlcpy(query.s, s, sizeof query.s);
	query.at = (int)strlen(s);
	nitems = find_items();
	mark_all();
}

static void choose(int i)
{
	struct item *it = &items[i];
	char m[200];
	int e;
	if (i >= nitems)
		return;
	switch (it->kind) {
	case ASK_INFO:
		return;
	case ASK_POWER:
		if (!confirm) {
			confirm = 1;
			return;
		}
		SYS(SYS_POWER, it->value);
		break;
	case ASK_CALC:
		SYS(SYS_CLIP_SET, it->arg, strlen(it->arg));
		say(L("Sonuç panoya kopyalandı"), 4);
		break;
	case ASK_APP: launch(it->arg, NULL, 0); break;
	case ASK_OPEN: launch(ends_js(it->arg) ? "app" : "editor", it->arg, 1); break;
	case ASK_CHAT: to_chat('Q', it->arg, NULL); break;
	case ASK_BUILD: launch("studio", it->arg, 1); break;
	case ASK_WEB: launch("browser", it->arg, 1); break;
	case ASK_NOTE:
		e = add_note(it->arg);
		fmt(m, sizeof m, e < 0 ? L("Not alınamadı: %s") : L("Not alındı: %s"), e < 0 ? error_text(e) : it->arg);
		say(m, 4);
		break;
	case ASK_THEME: fresh(), set.dark = it->value, change(); break;
	case ASK_LANG: fresh(), set.lang = it->value, change(); break;
	case ASK_REMIND: {
		struct sz_time t;
		SYS(SYS_TIME, &t);
		struct date d = date_of(t.unix_s + (u64)it->value);
		e = reminder_add(t.unix_s + (u64)it->value, it->arg);
		if (e < 0)
			fmt(m, sizeof m, L("Not alınamadı: %s"), error_text(e));
		else
			fmt(m, sizeof m, L("%02d:%02d olunca haber vereceğim"), d.hour, d.minute);
		say(m, 4);
		break;
	}
	case ASK_CLOSE: post(top(), EV_CLOSE, 0, 0, 0, 0); break;
	}
	asking = 0;
}

static u32 char_of(int key)
{
	static const char *const tr[4] = {
		"1234567890*-\b\tqwertyuıopğü\n\1asdfghjklşi\"\1,zxcvbnmöç.",
		"!'^+%&/()=?_\b\tQWERTYUIOPĞÜ\n\1ASDFGHJKLŞİé\1;ZXCVBNMÖÇ:",
		">£#$½\1{[]}\\|\b\t@\1€\1₺\1\1\1\1\1\1~\n\1\1\1\1\1\1\1\1\1\1\1\1<\1`\1\1\1\1\1\1\1\1\1\1", ""};
	static const char *const us[2] = {
		"1234567890-=\b\tqwertyuiop[]\n\1asdfghjkl;'`\1\\zxcvbnm,./",
		"!@#$%^&*()_+\b\tQWERTYUIOP{}\n\1ASDFGHJKL:\"~\1|ZXCVBNM<>?"};
	if (key == 57)
		return ' ';
	if (key == 86)
		return set.us_keys ? (mods & MOD_SHIFT ? '>' : '<') : mods & MOD_ALTGR ? '|' : mods & MOD_SHIFT ? '>' : '<';
	if (key == 96)
		return '\n';
	if (key < 2 || key > 53)
		return 0;
	int up = !!(mods & MOD_SHIFT), letter = (key >= 16 && key <= 27) || (key >= 30 && key <= 40) || (key >= 44 && key <= 52);
	if ((mods & MOD_CAPS) && letter)
		up = !up;
	const char *s = set.us_keys ? us[up] : mods & MOD_ALTGR ? tr[2] : tr[up];
	int c = 0;
	for (int i = 2; i <= key && (c = utf8_next(&s)); i++)
		;
	return c <= 8 ? 0 : (u32)c;
}

static void on_key(int key, int down)
{
	static const struct { int key, mod; } M[] = {{42, MOD_SHIFT}, {54, MOD_SHIFT}, {29, MOD_CTRL}, {97, MOD_CTRL},
						     {56, MOD_ALT}, {100, MOD_ALTGR}, {125, MOD_SUPER}, {126, MOD_SUPER}};
	for (int i = 0; i < LEN(M); i++)
		if (M[i].key == key) {
			mods = down ? mods | M[i].mod : mods & ~M[i].mod;
			return;
		}
	if (lock_mode) {
		struct sz_event l = {EV_KEY, 0, 0, (u32)key, char_of(key), (u32)mods};
		if (key == 58 && down)
			mods ^= MOD_CAPS;
		else if (down)
			lock_key(&l);
		mark_all();
		return;
	}
	if (down && key == 38 && mods & MOD_SUPER) {
		lock_screen();
		return;
	}
	if (!down) {
		if (!asking)
			post(top(), EV_KEYUP, 0, 0, (u32)key, 0);
		return;
	}
	if (key == 58) {
		mods ^= MOD_CAPS;
		return;
	}
	if (key >= 113 && key <= 115) {  // Silent, quieter and louder.
		static int before = 6;
		if (!down)
			return;
		fresh();
		if (set.sound)
			before = set.sound;
		set.sound = key == 113 ? set.sound ? 0 : before : key == 114 ? MAX(set.sound - 1, 0) : MIN(set.sound + 1, SOUND_STEPS);
		change();
		char m[40];
		fmt(m, sizeof m, set.sound ? L("Ses 8 üzerinden %d") : L("Ses kapalı"), set.sound);
		say(m, 2);
		return;
	}
	if (menu.open) {
		run_menu(EV_KEY, 0, (u32)key, char_of(key));
		return;
	}
	if (key == 57 && (mods & MOD_CTRL)) {
		if (asking)
			asking = 0, mark_all();
		else
			open_ask("");
		return;
	}
	if (key == 15 && (mods & (MOD_ALT | MOD_SUPER)) && nframes > 1) {
		raise(order[0]);
		return;
	}
	if ((mods & (MOD_ALT | MOD_SUPER)) && top() && (key == 103 || key == 105 || key == 106 || key == 108)) {
		place(top(), key == 105 ? LEFT : key == 106 ? RIGHT : key == 103 ? FULL : 0);
		return;
	}
	if (key == 62 && (mods & MOD_ALT)) {
		post(top(), EV_CLOSE, 0, 0, 0, 0);
		return;
	}
	if (!asking) {
		post(top(), EV_KEY, 0, 0, (u32)key, char_of(key));
		return;
	}
	mark_all();
	struct sz_event e = {EV_KEY, 0, 0, (u32)key, char_of(key), (u32)mods};
	if (key == 1) {
		asking = 0;
	} else if (key == 103 || key == 108) {
		picked = MAX(0, MIN(nitems - 1, picked + (key == 108 ? 1 : -1))), confirm = 0;
	} else if (e.ch == '\n') {
		choose(picked);
	} else if (field_key(&query, &e)) {
		nitems = find_items();
		picked = 0, confirm = 0;
	}
}

static struct frame *at_pointer(int *part)
{
	for (int i = nframes; i--;) {
		struct frame *f = order[i];
		if (f->min || !in_box(f->x - 5, f->y, f->w + 10, f->h + TITLE + 5))
			continue;
		int right = mx >= f->x + f->w - 12, low = my >= f->y + TITLE + f->h - 12;
		*part = my < f->y + TITLE ? 1 : !f->max && right && low ? 2 : !in_box(f->x, f->y, f->w, f->h + TITLE) ? 3 : 0;
		return f;
	}
	return NULL;
}

static void on_press(int button)
{
	static u64 last;
	static struct frame *last_f;
	int part;
	mark_all();
	if (lock_mode) {
		if (button == 272)
			run_lock(1);
		return;
	}
	if (menu.open) {
		run_menu(EV_DOWN, 0, 0, 0);
		return;
	}
	if (notice.on && in_box(W - NOTICE_W - 16, BAR + 14, NOTICE_W, notice_h())) {
		// A click beside its buttons only closes it.
		notice_buttons(1);
		notice.on = 0;
		mark_all();
		return;
	}
	if (toast[0] && in_box(W - text_w(F_UI, toast) - 48, toast_y(), text_w(F_UI, toast) + 32, 38)) {
		toast[0] = 0;
		return;
	}
	if (asking) {
		int x = (W - ASK_W) / 2, row = (my - ASK_Y - 68) / ROW;
		if (!in_box(x, ASK_Y, ASK_W, ask_height()))
			asking = 0;
		else if (my >= ASK_Y + 68 && row < nitems)
			confirm = confirm && picked == row, picked = row, choose(row);
		return;
	}
	if (my < BAR) {
		if (mx < 90 || in_box(W / 2 - 170, 0, 340, BAR))
			open_ask("");
		else if (right_button(0))
			fresh(), set.lang = !set.lang, change();
		else if (right_button(1))
			fresh(), set.dark = !set.dark, change();
		else if (right_button(2))
			open_ask(set.lang ? "turn off the computer" : "bilgisayarı kapat");
		return;
	}
	struct frame *f = at_pointer(&part);
	if (my >= H - DOCK && !f)
		for (int i = 0; i < LEN(APPS); i++)
			if (in_box(dock_x(i) - 7, H - DOCK, ICON + 14, DOCK)) {
				struct frame *t = top();
				if (button == 273) {
					open_menu(i, NULL);
				} else if (t && !strcmp(t->app, APPS[i].name) && button == 272) {
					minimize(t);
					if (top())
						post(top(), EV_FOCUS, 0, 0, 0, 0);
				} else if (!strcmp(APPS[i].name, "chat")) {
					to_chat(0, NULL, NULL);
				} else {
					launch(APPS[i].name, NULL, button != 272);
				}
				return;
			}
	if (!f) {
		if (button == 273 && my < H - DOCK)
			open_menu(-1, NULL);
		return;
	}
	if (f != top())
		raise(f);
	if (part == 1 && button == 273) {
		open_menu(-1, f);
		return;
	}
	if (part == 1) {
		for (int k = 0; k < 3 + has_logo(f); k++)
			if (in_box(title_button(f, k), f->y + 6, 28, 28)) {
				if (k == 0)
					post(f, EV_CLOSE, 0, 0, 0, 0);
				else if (k == 1)
					place(f, f->max ? 0 : FULL);
				else if (k == 2)
					minimize(f);
				else
					to_chat('A', f->title, f->about);
				return;
			}
		u64 t = now_us();
		if (last_f == f && t - last < 400000) {
			place(f, f->max ? 0 : FULL);
			last = 0;
			return;
		}
		last = t, last_f = f;
	}
	if (part == 1 || part == 2) {
		if (f->max && part == 2)
			return;
		drag = f, sizing = part == 2, pressx = mx, pressy = my;
		dragx = sizing ? f->w - mx : f->x - mx, dragy = sizing ? f->h - my : f->y - my;
		return;
	}
	if (part == 0) {
		grab = f;
		post(f, EV_DOWN, mx - f->x, my - f->y - TITLE, (u32)button - 272, 0);
	}
}

// What lights up under the pointer: a button of a window, one in the bar, or an icon in the dock.
static int hot_at(void)
{
	int part;
	if (asking || drag || menu.open)
		return 0;
	if (notice.on && in_box(W - NOTICE_W - 16, BAR + 14 + notice_h() - PAD - CTL, NOTICE_W, CTL))
		return 5 + (mx > W - 2 * PAD - button_w(L("Nedenini sor")) - GAP / 2) + 2 * (mx > W - 2 * PAD);
	if (my < BAR)
		return in_box(W / 2 - 170, 3, 340, 24) ? 1 : right_button(0) ? 2 : right_button(1) ? 3 : right_button(2) ? 4 : 0;
	for (int i = 0; i < LEN(APPS); i++)
		if (in_box(dock_x(i) - 7, H - DOCK + 2, ICON + 14, 64))
			return 10 + i;
	struct frame *f = at_pointer(&part);
	for (int k = 0; f && part == 1 && k < 3 + has_logo(f); k++)
		if (in_box(title_button(f, k), f->y + 6, 28, 28))
			return 1000 + (int)(f - frames) * 4 + k;
	return 0;
}

static void mark_hot(int h)
{
	if (h >= 1000)
		mark(frames[(h - 1000) / 4].x, frames[(h - 1000) / 4].y, frames[(h - 1000) / 4].w, TITLE);
	else if (h >= 10)
		mark(dock_x(0) - 60, H - DOCK - 50, W - 2 * dock_x(0) + 120, DOCK + 50);
	else if (h >= 5)
		mark(W - NOTICE_W - 16, BAR + 14, NOTICE_W, notice_h());
	else if (h)
		mark(0, 0, W, BAR);
}

static void on_move(void)
{
	if (lock_mode) {  // For the button under the pointer.
		mark_all();
		return;
	}
	if (menu.open) {
		run_menu(EV_MOVE, 0, 0, 0);
		return;
	}
	int part, h = hot_at();
	if (h != hot)
		mark_hot(hot), mark_hot(h), hot = h;
	if (drag && sizing) {
		post(drag, EV_RESIZE, MAX(260, MIN(W, mx + dragx)), MAX(160, MIN(H, my + dragy)), 0, 0);
	} else if (drag && drag->max) {
		if (mx - pressx > 12 || pressx - mx > 12 || my - pressy > 12) {
			place(drag, 0);
			dragx = -MIN(drag->rw / 2, 200), dragy = -TITLE / 2;
			drag->x = mx + dragx, drag->y = MAX(BAR, my + dragy);
		}
	} else if (drag) {
		mark_frame(drag);
		drag->x = mx + dragx;
		drag->y = MAX(BAR, MIN(H - TITLE, my + dragy));
		mark_frame(drag);
	} else {
		if (asking && in_box((W - ASK_W) / 2, ASK_Y + 68, ASK_W, nitems * ROW) && (my - ASK_Y - 68) / ROW != picked)
			picked = (my - ASK_Y - 68) / ROW, confirm = 0, mark_all();
		struct frame *f = grab ? grab : asking ? NULL : at_pointer(&part);
		if (f && !grab && part)
			f = NULL;
		if (under && under != f)  // Nothing in it is under the pointer any more.
			post(under, EV_MOVE, -10000, -10000, 0, 0);
		under = f;
		if (f)
			post(f, EV_MOVE, mx - f->x, my - f->y - TITLE, 0, 0);
	}
}

int main(void)
{
	struct sz_info s;
	SYS(SYS_INFO, &s);
	W = (int)s.screen_w / S, H = (int)s.screen_h / S;
	i64 fb = SYS(SYS_DESK_OPEN);
	if (fb < 0) {
		eprint("masa: ekran alınamadı: %s\n", error_text(fb));
		return 1;
	}
	screen = (u32 *)fb;
	back = canvas_of(malloc((u64)W * (u64)H * 4 * S * S), W, H);
	wall = malloc((u64)W * (u64)H * 4 * S * S);
	mx = W / 2, my = H / 2, oldx = px = mx * S, oldy = py = my * S;
	struct sz_info info;
	model_there = SYS(SYS_INFO, &info) >= 0 && info.model_mb;
	make_arrow();
	mark_all();
	watch();
	paint_wall();
	lock_watch();
	int minute = -1;
	for (u64 last = 0, checked = 0;;) {
		struct sz_input in[64];
		u64 t = now_us();
		int wait = 250;
		if (dx0 < dx1)
			wait = t - last >= 15000 ? 0 : (int)((15000 - (t - last)) / 1000 + 1);
		i64 n = SYS(SYS_DESK_INPUT, in, 64, wait);
		int moved = 0;
		for (int i = 0; i < n; i++) {
			struct sz_input *e = &in[i];
			if (e->type == 3 && e->code < 2) {
				int v = e->value * (e->code ? H : W) * S / 32768;
				if (e->code)
					py = v, my = v / S;
				else
					px = v, mx = v / S;
				moved = 1;
				continue;
			}
			if (moved)
				on_move(), moved = 0;
			if (e->type == 2 && e->code == 8 && !asking && !lock_mode) {
				int part;
				struct frame *f = at_pointer(&part);
				if (f && !part)
					post(f, EV_WHEEL, mx - f->x, my - f->y - TITLE, (u32)e->value, 0);
			} else if (e->type == 1 && e->code >= 272 && e->code < 275) {
				if (e->value) {
					on_press(e->code);
				} else {
					if (menu.open && e->code == 272)
						run_menu(EV_UP, 1, 0, 0);
					if (grab)
						post(grab, EV_UP, mx - grab->x, my - grab->y - TITLE, (u32)e->code - 272, 0);
					if (drag && !sizing && !drag->max && (mx != pressx || my != pressy)) {
						if (mx <= 1 || mx >= W - 2 || my <= 1)
							place(drag, mx <= 1 ? LEFT : mx >= W - 2 ? RIGHT : FULL);
					}
					drag = grab = NULL;
				}
			} else if (e->type == 1 && e->code < 256) {
				on_key(e->code, e->value);
			}
		}
		if (moved)
			on_move();
		refresh();
		t = now_us();
		if (t - checked > 250000)
			checked = t, watch(), lock_watch(), keep_index();
		if (today().minute != minute)
			minute = today().minute, mark(0, 0, W, lock_mode ? H : BAR);
		if (toast[0] && t > toast_until)
			toast[0] = 0, mark_all();
		if (notice.on && t > notice.until)
			notice.on = 0, mark_all();
		if (dx0 < dx1 && t - last >= 15000) {
			draw();
			last = now_us();
			if (lock_waits()) {  // The picture that says so is on the screen now.
				const char *s = lock_run(hint());
				mark_all();
				if (s)
					lock_watch(), watch();
				if (s && s[0])
					say(s, 5);
			}
		} else if (px != oldx || py != oldy) {
			show_arrow();
		}
	}
}
