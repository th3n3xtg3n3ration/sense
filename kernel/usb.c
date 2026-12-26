// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// USB keyboards, mice and tablets, also behind hubs. The controller is an xHCI one on PCI Express.
//
// Two things run here. usb_poll() looks a few hundred times a second at what the controller has to
// say and never waits. usb_work() finds what was plugged in or taken out. The first process calls it,
// and it sleeps while a device takes its time.
#include "kernel.h"
#include "hid.h"

#define NDEV 16
#define NEP 4
#define TRBS 256
enum { TRB_NORMAL = 1, TRB_SETUP, TRB_DATA, TRB_STATUS, TRB_LINK = 6, TRB_SLOT = 9, TRB_SLOT_OFF, TRB_ADDRESS, TRB_CONFIGURE, TRB_EVALUATE, TRB_EP_RESET, TRB_EP_AT = 16, TRB_MOVED = 32, TRB_DONE, TRB_PORT };
enum { FULL = 1, LOW, HIGH, SUPER };

struct trb { u32 a, b, status, control; };
struct ring { struct trb *t; u32 at, cycle; };
struct ep {
	struct ring ring;
	u8 *buf, was[8];
	u32 len;
	int id, keys, live;
	struct hid_map map;
};
static struct dev {
	int slot, speed, root, port, hub, tt_slot, tt_port;  // The port is that of the hub above it, and hub is how many ports it has itself.
	u32 route, depth, max0;
	struct dev *up;
	u32 *in, *out;
	struct ring ep0;
	int done;               // What came of the last question: 0 while it is open.
	u32 left;
	u8 *buf;
	struct ep ep[NEP];
	int neps, tried;        // Tried: it is of no use here, or did not answer, and stays as it is.
	void *pages[5 + NEP * 2];
} devs[NDEV];

static u64 op, run, bell;  // Where the registers are. All zero without a controller.
static u32 csz, nports;         // The bytes of a context.
static struct ring commands, events;
static u64 *slots;
static int cmd_done;
static u32 cmd_slot;
static struct hid_point point = {16384, 16384, 0};
static u16 held;                // The key that repeats, and when it does so next.
static u64 held_at;

// Memory that the controller reads and writes. On a Pi it does not see the caches of the processor.
static void *dma_page(void)
{
	static u64 next = 0x02000000;
	if (!pi)
		return page_alloc(0);
	void *p = next < 0x02400000 ? p2v(next) : NULL;
	next += PAGE;
	return p ? memset(p, 0, PAGE) : NULL;
}

static void put(struct ring *r, u64 what, u32 status, u32 control)
{
	struct trb *t = &r->t[r->at];
	t->a = (u32)what, t->b = (u32)(what >> 32), t->status = status;
	barrier();
	t->control = control | r->cycle;
	if (++r->at == TRBS - 1) {
		t = &r->t[r->at];
		t->a = (u32)v2p(r->t), t->b = (u32)(v2p(r->t) >> 32), t->status = 0;
		barrier();
		t->control = TRB_LINK << 10 | 2 | (control & 16) | r->cycle;
		r->at = 0, r->cycle ^= 1;
	}
	barrier();
}

static void ring_new(struct ring *r, void *page) { *r = (struct ring){page, 0, 1}; }

static void emit(u16 type, u16 code, i32 value)
{
	win_poll_input(type, code, value);
	if (type != 1 || code >= 256)
		return;
	if (value)
		held = code, held_at = now_us() + 400000;
	else if (code == held)
		held = 0;
}

static void listen(struct dev *d, struct ep *e)
{
	put(&e->ring, v2p(e->buf), e->len, TRB_NORMAL << 10 | 1 << 5 | 1 << 2);
	w32(bell + (u64)d->slot * 4, (u32)e->id);
}

static void heard(struct dev *d, struct ep *e, u32 code, u32 left)
{
	if (code != 1 && code != 13) {
		e->live = 0;  // usb_work() starts it again, or finds that the device is gone.
		return;
	}
	u8 r[64] = {0};
	u32 n = left < e->len ? MIN(e->len - left, sizeof r) : 0;
	memcpy(r, e->buf, n);
	if (!e->keys)
		hid_move(&e->map, &point, r, n, emit);
	else if (n >= 8)
		hid_keys(e->was, r, emit), memcpy(e->was, r[2] == 1 ? e->was : r, 8);
	listen(d, e);
}

void usb_poll(void)
{
	if (!op)
		return;
	int any = 0;
	for (;; any = 1) {
		struct trb t = events.t[events.at];
		if ((t.control & 1) != events.cycle)
			break;
		barrier();
		t = events.t[events.at];
		if (++events.at == TRBS)
			events.at = 0, events.cycle ^= 1;
		u32 kind = t.control >> 10 & 63, code = t.status >> 24, id = t.control >> 16 & 31;
		if (kind == TRB_DONE) {
			cmd_done = (int)code, cmd_slot = t.control >> 24;
		} else if (kind == TRB_MOVED) {
			for (int i = 0; i < NDEV; i++) {
				struct dev *d = &devs[i];
				if (!d->slot || (u32)d->slot != t.control >> 24)
					continue;
				if (id == 1)
					d->done = d->done ? d->done : (int)code, d->left = t.status & 0xFFFFFF;
				for (int k = 0; k < d->neps; k++)
					if ((u32)d->ep[k].id == id)
						heard(d, &d->ep[k], code, t.status & 0xFFFFFF);
			}
		}
	}
	if (any) {
		u64 at = v2p(&events.t[events.at]);
		w32(run + 0x38, (u32)at | 8), w32(run + 0x3C, (u32)(at >> 32));
		wake(&cmd_done);
	}
	if (held && now_us() > held_at)
		win_poll_input(1, held, 2), held_at = now_us() + 35000;
}

static void rest(u32 ms)
{
	for (u64 end = now_us() + (u64)ms * 1000; now_us() < end;)
		next_beat(0), sleep_on(&held_at, MIN(end, now_us() + 100000));
}

static int wait_for(const int *done)
{
	for (u64 end = now_us() + 1000000; !*(const volatile int *)done;) {
		if (now_us() > end)
			return E_TIMEOUT;
		next_beat(0);  // This may take some seconds in all, and it is no reason to give a new kernel up.
		sleep_on(&cmd_done, now_us() + 5000);
	}
	return *done == 1 || *done == 13 ? 0 : E_IO;
}

static int command(u64 what, u32 control)
{
	cmd_done = 0;
	put(&commands, what, 0, control);
	w32(bell, 0);
	return wait_for(&cmd_done);
}

static u32 *part(u32 *context, u32 i) { return context + i * csz / 4; }

// One question over the way that every device has. The answer is in d->buf.
static int ask(struct dev *d, u8 type, u8 what, u16 value, u16 index, u16 len)
{
	int in = type >> 7;
	d->done = 0, d->left = 0;
	put(&d->ep0, (u64)type | (u64)what << 8 | (u64)value << 16 | (u64)index << 32 | (u64)len << 48, 8, TRB_SETUP << 10 | 1 << 6 | (len ? (in ? 3u : 2u) << 16 : 0));
	if (len)
		put(&d->ep0, v2p(d->buf), len, TRB_DATA << 10 | (u32)in << 16);
	put(&d->ep0, 0, 0, TRB_STATUS << 10 | 1 << 5 | (len && in ? 0 : 1u << 16));
	w32(bell + (u64)d->slot * 4, 1);
	int e = wait_for(&d->done);
	if (e == E_IO) {  // It said no. The way has to be opened again.
		command(0, TRB_EP_RESET << 10 | 1 << 16 | (u32)d->slot << 24);
		command(v2p(&d->ep0.t[d->ep0.at]) | d->ep0.cycle, TRB_EP_AT << 10 | 1 << 16 | (u32)d->slot << 24);
	}
	return e;
}

static void slot_context(struct dev *d, u32 *c, u32 last)
{
	c[0] = d->route | (u32)d->speed << 20 | (d->hub ? 1u << 26 : 0) | last << 27;
	c[1] = (u32)d->root << 16 | (u32)d->hub << 24;
	c[2] = (u32)d->tt_slot | (u32)d->tt_port << 8;
}

static void gone(struct dev *d)
{
	for (int i = 0; i < NDEV; i++)
		if (devs[i].up == d)
			gone(&devs[i]);
	for (int i = 0; i < d->neps; i++) {
		static const u8 none[8];
		if (d->ep[i].keys)  // Nobody will say that these keys went up.
			hid_keys(d->ep[i].was, none, emit);
		d->ep[i].live = 0;
	}
	if (d->slot)
		command(0, TRB_SLOT_OFF << 10 | (u32)d->slot << 24), slots[d->slot] = 0;
	void *pages[sizeof d->pages / sizeof *d->pages];
	memcpy(pages, d->pages, sizeof pages);
	memset(d, 0, sizeof *d);
	memcpy(d->pages, pages, sizeof pages);
}

static int configure(struct dev *d, const u8 *c, u32 n)
{
	u32 last = 1;
	int kind = 0, iface = 0;
	u16 report = 0;
	memset(d->in, 0, PAGE);
	for (u32 i = 0; i + 2 <= n && c[i] >= 2 && c[i] <= n - i; i += c[i]) {
		const u8 *p = c + i;
		if (p[1] == 4 && p[0] >= 9) {
			iface = p[2], report = 0;
			kind = p[3] || p[5] != 3 ? 0 : p[6] == 1 && p[7] == 1 ? 1 : 2;  // Keys, or something else that people hold.
		} else if (p[1] == 0x21 && p[0] >= 9) {
			report = (u16)(p[7] | p[8] << 8);
		} else if (p[1] == 5 && p[0] >= 7 && kind && p[2] & 0x80 && (p[3] & 3) == 3 && d->neps < NEP) {
			struct ep *e = &d->ep[d->neps];
			u32 size = (p[4] | (u32)p[5] << 8) & 0x7FF, gap = p[6], id = (p[2] & 15u) * 2 + 1;
			e->id = (int)id, e->keys = kind == 1, e->len = MIN(size, 64);
			if (!size || id < 3)
				continue;
			if (kind == 1) {
				ask(d, 0x21, 11, 0, (u16)iface, 0);  // The simple reports, that all keyboards have.
				ask(d, 0x21, 10, 0, (u16)iface, 0);  // And only when a key moves.
			} else if (!report || report > 2048 || ask(d, 0x81, 6, 0x2200, (u16)iface, report) || hid_parse(d->buf, report, &e->map)) {
				continue;
			} else if (p[6]) {
				ask(d, 0x21, 11, 1, (u16)iface, 0);  // Its own reports. Some start with the simple ones.
			}
			if (d->speed <= LOW) {
				u32 k = 3;
				while (k < 10 && 1u << (k + 1) <= gap * 8)
					k++;
				gap = k;
			} else {
				gap = gap ? MIN(gap - 1, 15) : 0;
			}
			for (int k = 0; k < 2; k++) {
				void **pg = &d->pages[5 + d->neps * 2 + k];
				if (!*pg && !(*pg = dma_page()))
					return E_NOMEM;
				memset(*pg, 0, PAGE);
			}
			ring_new(&e->ring, d->pages[5 + d->neps * 2]);
			e->buf = d->pages[6 + d->neps * 2];
			u32 *x = part(d->in, id + 1);
			u64 at = v2p(e->ring.t) | 1;
			x[0] = gap << 16, x[1] = 3 << 1 | 7 << 3 | size << 16, x[2] = (u32)at, x[3] = (u32)(at >> 32), x[4] = size | size << 16;
			d->in[1] |= 1u << id;
			last = MAX(last, id), d->neps++;
			kind = 0;
		}
	}
	if (!d->neps && !d->hub)
		return 0;
	d->in[1] |= 1;
	slot_context(d, part(d->in, 1), last);
	return command(v2p(d->in), TRB_CONFIGURE << 10 | (u32)d->slot << 24);
}

// Something is at a port and has been reset. Finds out what it is, and starts to listen to it.
static int hello(struct dev *d)
{
	for (int i = 0; i < 5; i++) {
		if (!d->pages[i] && !(d->pages[i] = dma_page()))
			return E_NOMEM;
		memset(d->pages[i], 0, PAGE);
	}
	d->in = d->pages[0], d->out = d->pages[1], d->buf = d->pages[2];
	u8 *config = d->pages[4];
	int e = command(0, TRB_SLOT << 10);
	if (e || !cmd_slot)
		return E_IO;
	d->slot = (int)cmd_slot;
	ring_new(&d->ep0, d->pages[3]);
	slots[d->slot] = v2p(d->out);
	d->max0 = d->speed == SUPER ? 512 : d->speed == HIGH ? 64 : 8;
	d->in[1] = 3;
	slot_context(d, part(d->in, 1), 1);
	u32 *x = part(d->in, 2);
	u64 at = v2p(d->ep0.t) | 1;
	x[1] = 3 << 1 | 4 << 3 | d->max0 << 16, x[2] = (u32)at, x[3] = (u32)(at >> 32), x[4] = 8;
	if ((e = command(v2p(d->in), TRB_ADDRESS << 10 | (u32)d->slot << 24)))
		return e;
	rest(10);
	if ((e = ask(d, 0x80, 6, 0x100, 0, 8)))
		return e;
	if (d->speed == FULL && d->buf[7] != 8 && d->buf[7] >= 8 && d->buf[7] <= 64) {
		d->max0 = d->buf[7];
		d->in[1] = 2;
		x[1] = 3 << 1 | 4 << 3 | d->max0 << 16;
		if ((e = command(v2p(d->in), TRB_EVALUATE << 10 | (u32)d->slot << 24)))
			return e;
	}
	int hub = d->buf[4] == 9 && d->speed != SUPER;  // Each fast hub has a slower one in it, for the things that are slower.
	if ((e = ask(d, 0x80, 6, 0x200, 0, 9)))
		return e;
	u32 all = MIN(d->buf[2] | (u32)d->buf[3] << 8, 2048);
	if ((e = ask(d, 0x80, 6, 0x200, 0, (u16)all)))
		return e;
	all = d->left < all ? all - d->left : 0;
	memcpy(config, d->buf, all);
	if (hub) {
		if ((e = ask(d, 0xA0, 6, 0x2900, 0, 8)))
			return e;
		d->hub = MIN(d->buf[2], 15);
	}
	if (all < 9 || (e = ask(d, 0, 9, config[5], 0, 0)))
		return e ? e : E_IO;
	if ((e = configure(d, config, all)))
		return e;
	for (int p = 1; p <= d->hub; p++)
		ask(d, 0x23, 3, 8, (u16)p, 0);
	if (d->hub)
		rest(120);
	for (int i = 0; i < d->neps; i++)
		d->ep[i].live = 1, listen(d, &d->ep[i]);
	return 0;
}

static struct dev *at_port(struct dev *up, int port)
{
	for (int i = 0; i < NDEV; i++)
		if ((devs[i].slot || devs[i].tried) && devs[i].up == up && devs[i].port == port)
			return &devs[i];
	return NULL;
}

static void came(struct dev *up, int port, int speed)
{
	struct dev *d = NULL;
	for (int i = 0; i < NDEV && !d; i++)
		if (!devs[i].slot && !devs[i].tried)
			d = &devs[i];
	if (!d || (up && up->depth >= 5))
		return;
	d->up = up, d->port = port, d->speed = speed, d->root = up ? up->root : port;
	d->depth = up ? up->depth + 1 : 0;
	d->route = up ? up->route | (u32)MIN(port, 15) << (up->depth * 4) : 0;
	if (up && speed <= LOW) {  // A fast hub speaks to the slow ones for the controller.
		int own = up->speed == HIGH;
		d->tt_slot = own ? up->slot : up->tt_slot, d->tt_port = own ? port : up->tt_port;
	}
	if (hello(d)) {
		struct dev was = *d;
		gone(d);
		d->up = was.up, d->port = was.port, d->root = was.root;
	}
	d->tried = 1;
}

static void look_at_hub(struct dev *h)
{
	for (int p = 1; p <= h->hub && h->slot; p++) {
		if (ask(h, 0xA3, 0, 0, (u16)p, 4))
			return;
		u32 s = h->buf[0] | (u32)h->buf[1] << 8, moved = h->buf[2];
		struct dev *d = at_port(h, p);
		if (moved & 1)
			ask(h, 0x23, 1, 16, (u16)p, 0);
		if (d && (!(s & 1) || moved & 1))
			gone(d), d = NULL;
		if (d || !(s & 1))
			continue;
		rest(100);
		ask(h, 0x23, 3, 4, (u16)p, 0);  // Reset.
		for (int i = 0; i < 20; i++) {
			rest(10);
			if (ask(h, 0xA3, 0, 0, (u16)p, 4))
				return;
			if (h->buf[2] & 16)
				break;
		}
		ask(h, 0x23, 1, 20, (u16)p, 0);
		s = h->buf[0] | (u32)h->buf[1] << 8;
		ask(h, 0xA3, 0, 0, (u16)p, 4);
		s = h->buf[0] | (u32)h->buf[1] << 8;
		rest(10);
		if (s & 2)
			came(h, p, s >> 9 & 1 ? LOW : s >> 10 & 1 ? HIGH : FULL);
	}
}

void usb_work(void)
{
	for (u32 p = 1; op && p <= nports; p++) {
		u64 r = op + 0x400 + (u64)(p - 1) * 16;
		u32 s = r32(r), keep = 0x0E00C3E0;  // The bits that a write leaves alone.
		struct dev *d = at_port(NULL, (int)p);
		int moved = s >> 17 & 1;
		if (moved)
			w32(r, (s & keep) | 1u << 17);
		if (d && (!(s & 1) || moved))
			gone(d), d = NULL;
		if (d || !(s & 1))
			continue;
		rest(100);
		if (!(r32(r) & 2)) {
			w32(r, (r32(r) & keep) | 1u << 4);
			for (int i = 0; i < 30 && !(r32(r) >> 21 & 1); i++)
				rest(10);
		}
		w32(r, (r32(r) & keep) | 0x7Fu << 17);
		rest(10);
		s = r32(r);
		if (s & 2)
			came(NULL, (int)p, (int)MIN(s >> 10 & 15, SUPER));
	}
	for (int i = 0; op && i < NDEV; i++) {
		struct dev *d = &devs[i];
		if (d->slot && d->hub)
			look_at_hub(d);
		for (int k = 0; k < d->neps && d->slot; k++) {
			struct ep *e = &d->ep[k];
			if (e->live)
				continue;
			u32 to = (u32)e->id << 16 | (u32)d->slot << 24;
			command(0, TRB_EP_RESET << 10 | to);
			if (!command(v2p(&e->ring.t[e->ring.at]) | e->ring.cycle, TRB_EP_AT << 10 | to))
				e->live = 1, listen(d, e);
		}
	}
}

static int until(u64 r, u32 bit, int on)
{
	for (u64 end = now_us() + 1000000; now_us() < end;)
		if (!(r32(r) & bit) == !on)
			return 1;
	return 0;
}

static void w64s(u64 r, u64 v) { w32(r, (u32)v), w32(r + 4, (u32)(v >> 32)); }

static void start(u64 at)
{
	u64 o = at + (r32(at) & 0xFF);
	run = at + (r32(at + 0x18) & ~31u), bell = at + (r32(at + 0x14) & ~3u);
	u32 p1 = r32(at + 4), p2 = r32(at + 8), nslots = MIN(p1 & 0xFF, 64), spare = (p2 >> 21 & 31) << 5 | p2 >> 27;
	csz = r32(at + 0x10) >> 2 & 1 ? 64 : 32, nports = p1 >> 24;
	w32(o, r32(o) & ~1u);
	if (!until(o + 4, 1, 1))
		return;
	w32(o, 2);
	if (!until(o, 2, 0) || !until(o + 4, 1 << 11, 0))
		return;
	slots = dma_page();
	void *c = dma_page(), *e = dma_page();
	u64 *table = dma_page(), *spares = dma_page();
	if (!slots || !c || !e || !table || !spares || spare > 512)
		return;
	for (u32 i = 0; i < spare; i++) {
		void *p = dma_page();
		if (!p)
			return;
		spares[i] = v2p(p);
	}
	slots[0] = spare ? v2p(spares) : 0;
	ring_new(&commands, c), ring_new(&events, e);
	table[0] = v2p(e), table[1] = TRBS;
	barrier();
	w32(o + 0x38, nslots);
	w64s(o + 0x30, v2p(slots));
	w64s(o + 0x18, v2p(c) | 1);
	w32(run + 0x28, 1);
	w64s(run + 0x38, v2p(e));
	w64s(run + 0x30, v2p(table));
	w32(o, 1);
	if (!until(o + 4, 1, 0))
		return;
	op = o;
	for (u32 p = 0; p < nports; p++)
		w32(o + 0x400 + (u64)p * 16, (r32(o + 0x400 + (u64)p * 16) & 0x0E00C3E0) | 1 << 9);
	kprintf("usb: %u ports\n", nports);
}

// Looks for a controller among what is on PCI Express. `space` is where the settings of the devices
// are, and `window` a free place for the registers of one of them.
void usb_init(u64 space, u64 window)
{
	for (u64 i = 0; space && i < 32; i++) {
		u64 f = space + (i << 15);
		if (r32(f) == 0xFFFFFFFF || r32(f + 8) >> 8 != 0x0C0330)
			continue;
		w32(f + 0x10, (u32)window);
		if ((r32(f + 0x10) & 6) == 4)
			w32(f + 0x14, (u32)(window >> 32));
		w32(f + 4, (r32(f + 4) & 0xFFFF) | 6);
		barrier();
		start(window);
		return;
	}
}

// The controller writes into the memory no more.
void usb_stop(void)
{
	if (op)
		w32(op, 0), until(op + 4, 1, 1), op = 0;
}
