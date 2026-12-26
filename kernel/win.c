// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Windows. A window is a piece of memory that a program draws in, and a queue
// of events for that program. The kernel knows nothing of how a desktop looks:
// one program, the desktop, may see every window and gets the raw input.
#include "kernel.h"

#define NWIN 32
#define NEV 512
#define NIN 256
#define WIN_VA 0x2000000000ull
#define DESK_VA 0x3000000000ull
#define FB_VA 0x3800000000ull
#define SLOT_SHIFT 26

struct win {
	int id, dead, ready, damaged;
	struct proc *owner;
	u32 *buf, *shown;  // What the program draws in, and what the desktop sees.
	u32 pages;         // What the buffer took from the owner's memory.
	u32 w, h, sw, sh;
	char title[NAME_MAX];
	char about[256];   // The path or the address that the window is about.
	struct sz_event ev[NEV];
	u32 head, tail;
};

static struct win wins[NWIN];
static struct proc *desk;
int is_desk(const struct proc *p) { return p == desk; }
static int next_id = 1, desk_dirty;
static struct sz_input in[NIN];
static u32 in_head, in_tail;

static u64 bytes(u32 w, u32 h) { return ROUND_UP((u64)w * h * 4, PAGE); }

static int map_buf(struct proc *p, u64 va, void *buf, u64 len, int write)
{
	for (u64 o = 0; o < len; o += PAGE) {
		int e = map_page(p->l1, va + o, v2p(buf) + o, MAP_SHARED | write);
		if (e)
			return e;
	}
	flush_tlb();
	return 0;
}

// The pictures of the letters are large, so all programs read the same ones.
extern const u8 fonts_bin[], fonts_end[];
i64 sys_shared(u64 what)
{
	static const u64 va = 0x3C00000000ull, model = 0x4000000000ull;
	u64 len = (u64)(fonts_end - fonts_bin);
	if (what == SHARED_MODEL && model_mb && !cur->team) {
		int e = map_huge(cur->l1, model, MODEL_PA, (u64)model_mb << 20);
		return e ? e : (i64)model;
	}
	if (what != SHARED_FONTS || cur->team)
		return what == SHARED_MODEL ? E_NOENT : E_INVAL;
	u8 b;
	if (!copy_in(cur, &b, va, 1))
		return (i64)va;
	int e = map_buf(cur, va, (void *)fonts_bin, len, 0);
	return e ? e : (i64)va;
}

static void notify_desk(void)
{
	desk_dirty = 1;
	wake(&desk);
}

void win_poll_input(u16 type, u16 code, i32 value)
{
	if (!desk || in_head - in_tail == NIN)
		return;
	in[in_head++ % NIN] = (struct sz_input){type, code, value};
	wake(&desk);
}

static struct win *mine(int id)
{
	for (int i = 0; i < NWIN; i++)
		if (wins[i].id == id && id > 0 && wins[i].owner == cur && !wins[i].dead)
			return &wins[i];
	return NULL;
}

static void release(struct win *w)
{
	if (w->buf != w->shown && w->buf)
		page_free(w->buf);
	if (w->buf)
		uncharge(w->owner, w->pages);
	w->buf = NULL, w->pages = 0, w->dead = 1, w->owner = NULL;
	if (!w->shown)
		memset(w, 0, sizeof *w);
	notify_desk();
}

void win_proc_exit(struct proc *p)
{
	for (int i = 0; i < NWIN; i++)
		if (wins[i].id && wins[i].owner == p)
			release(&wins[i]);
	if (p != desk)
		return;
	// The programs keep their windows. The next desktop will find them.
	desk = NULL;
	for (int i = 0; i < NWIN; i++) {
		struct win *w = &wins[i];
		if (w->shown && w->shown != w->buf)
			page_free(w->shown);
		w->shown = NULL;
		if (w->dead)
			memset(w, 0, sizeof *w);
	}
}

static int resize(struct win *w, u32 nw, u32 nh)
{
	if (nw < 16 || nh < 16 || nw > 4096 || nh > 4096 || bytes(nw, nh) > (1ull << SLOT_SHIFT))
		return E_INVAL;
	u64 va = WIN_VA + ((u64)(w - wins) << SLOT_SHIFT);
	if (charge(cur, bytes(nw, nh) / PAGE))
		return E_NOMEM;
	u32 *b = page_alloc(order_for(bytes(nw, nh)));
	if (!b) {
		uncharge(cur, bytes(nw, nh) / PAGE);
		return E_NOMEM;
	}
	if (w->buf) {
		unmap_range(cur->l1, va, bytes(w->w, w->h));
		if (w->buf != w->shown)
			page_free(w->buf);
		uncharge(w->owner, w->pages);
	}
	w->buf = b, w->pages = (u32)(bytes(nw, nh) / PAGE), w->w = nw, w->h = nh, w->ready = 0;
	return map_buf(cur, va, b, bytes(nw, nh), 1);
}

static i64 create(u32 w, u32 h, u64 title)
{
	for (int i = 0; i < NWIN; i++) {
		struct win *n = &wins[i];
		if (n->id)
			continue;
		char t[NAME_MAX];
		if (copy_str(cur, t, title, NAME_MAX))
			return E_FAULT;
		n->id = next_id++;
		n->owner = cur;
		strlcpy(n->title, t, NAME_MAX);
		int e = resize(n, w, h);
		if (e) {
			release(n);
			return e;
		}
		return n->id;
	}
	return E_AGAIN;
}

static i64 next_event(struct win *w, u64 out, i64 wait_ms)
{
	u64 until = wait_ms > 0 ? now_us() + (u64)wait_ms * 1000 : 0;
	while (w->head == w->tail) {
		if (!wait_ms || (until && now_us() >= until))
			return 0;
		int e = sleep_on(w, until);
		if (e)
			return e;
	}
	struct sz_event e = w->ev[w->tail++ % NEV];
	return copy_out(cur, out, &e, sizeof e) ? E_FAULT : 1;
}

static i64 desk_send(int id, u64 ev)
{
	struct sz_event e;
	if (copy_in(cur, &e, ev, sizeof e))
		return E_FAULT;
	for (int i = 0; i < NWIN; i++) {
		struct win *w = &wins[i];
		if (w->id != id || w->dead)
			continue;
		if (e.type == EV_FOCUS)
			rule_front(w->owner->pid);
		struct sz_event *last = &w->ev[(w->head - 1) % NEV];
		if (w->head != w->tail && e.type == last->type && (e.type == EV_MOVE || e.type == EV_RESIZE))
			*last = e;
		else if (w->head - w->tail < NEV)
			w->ev[w->head++ % NEV] = e;
		else
			return E_AGAIN;
		wake(w);
		return 0;
	}
	return E_NOENT;
}

// Gives the desktop the list of windows. Only here do the pictures that it sees
// change, so it never draws from memory that a program has just given back.
static i64 desk_list(u64 out, u64 max)
{
	u64 n = 0;
	desk_dirty = 0;
	for (int i = 0; i < NWIN; i++) {
		struct win *w = &wins[i];
		u64 va = DESK_VA + ((u64)i << SLOT_SHIFT);
		if (!w->id)
			continue;
		if (w->shown && (w->dead || (w->ready && w->shown != w->buf))) {
			unmap_range(cur->l1, va, bytes(w->sw, w->sh));
			page_free(w->shown);
			w->shown = NULL;
		}
		if (w->dead) {
			memset(w, 0, sizeof *w);
			continue;
		}
		if (w->ready && !w->shown) {
			int e = map_buf(cur, va, w->buf, bytes(w->w, w->h), 0);
			if (e)
				return e;
			w->shown = w->buf, w->sw = w->w, w->sh = w->h;
		}
		if (!w->shown || n == max)
			continue;
		struct sz_win s = {.id = w->id, .pid = w->owner->pid, .ghost = (u32)w->owner->ghost, .w = w->sw, .h = w->sh,
				   .damaged = (u32)w->damaged, .slot = (u32)i, .pixels = va};
		strlcpy(s.title, w->title, NAME_MAX);
		strlcpy(s.about, w->about, sizeof s.about);
		w->damaged = 0;
		if (copy_out(cur, out + n++ * sizeof s, &s, sizeof s))
			return E_FAULT;
	}
	return (i64)n;
}

static i64 desk_input(u64 out, u64 max, i64 wait_ms)
{
	u64 until = wait_ms > 0 ? now_us() + (u64)wait_ms * 1000 : 0, n = 0;
	while (in_head == in_tail && !desk_dirty) {
		if (!wait_ms || (until && now_us() >= until))
			return 0;
		int e = sleep_on(&desk, until);
		if (e)
			return e;
	}
	for (; in_head != in_tail && n < max; n++)
		if (copy_out(cur, out + n * sizeof *in, &in[in_tail++ % NIN], sizeof *in))
			return E_FAULT;
	return (i64)n;
}

i64 sys_win(int nr, u64 a, u64 b, u64 c, u64 d)
{
	(void)d;
	struct win *w = NULL;
	if (((nr >= SYS_WIN_UPDATE && nr <= SYS_WIN_CLOSE) || nr == SYS_WIN_ABOUT) && !(w = mine((int)a)))
		return E_BADF;
	if (nr >= SYS_DESK_LIST && nr <= SYS_DESK_INPUT && desk != cur)
		return E_PERM;
	switch (nr) {
	case SYS_WIN_CREATE:
		return create((u32)a, (u32)b, c);
	case SYS_WIN_UPDATE:
		if (b == 2)  // How many events wait.
			return (i64)(w->head - w->tail);
		if (!b) {  // Otherwise the program only wants to know the address.
			w->ready = w->damaged = 1;
			notify_desk();
		}
		return (i64)(WIN_VA + ((u64)(w - wins) << SLOT_SHIFT));
	case SYS_WIN_EVENT:
		return next_event(w, b, (i64)c);
	case SYS_WIN_RESIZE:
		return resize(w, (u32)b, (u32)c);
	case SYS_WIN_TITLE:
		if (copy_str(cur, w->title, b, NAME_MAX)) {
			w->title[0] = 0;
			return E_FAULT;
		}
		notify_desk();
		return 0;
	case SYS_WIN_ABOUT:
		{  // Too long a text is refused, and the old one stays.
			char t[sizeof w->about];
			int e = copy_str(cur, t, b, sizeof t);
			if (e)
				return e;
			strlcpy(w->about, t, sizeof w->about);
		}
		notify_desk();
		return 0;
	case SYS_WIN_CLOSE:
		unmap_range(cur->l1, WIN_VA + ((u64)(w - wins) << SLOT_SHIFT), bytes(w->w, w->h));
		release(w);
		return 0;
	case SYS_DESK_OPEN:
		if (!(cur->rights & R_DESK) || desk || !fb)
			return E_PERM;
		desk = cur;
		desk_dirty = 1;
		int e = map_buf(cur, FB_VA, fb, bytes((u32)fb_w, (u32)fb_h), MAP_W | (pi ? MAP_PLAIN : 0));
		return e ? e : (i64)FB_VA;
	case SYS_DESK_LIST:
		return desk_list(a, b);
	case SYS_DESK_SEND:
		return desk_send((int)a, b);
	case SYS_DESK_INPUT:
		return desk_input(a, b, (i64)c);
	}
	return E_NOSYS;
}
