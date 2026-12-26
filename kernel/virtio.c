// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The disk, the keyboard, the pointer, the network card, the sound card and random numbers
// (virtio), and the screen (ramfb).
#include "kernel.h"

#define SLOTS 32
#define SLOT(i) (0x0A000000ull + (i) * 0x200ull)
#define QSIZE 64

struct desc { u64 addr; u32 len; u16 flags, next; };
struct avail { u16 flags, idx, ring[QSIZE], used_event; };
struct used { u16 flags, idx; struct { u32 id, len; } ring[QSIZE]; u16 avail_event; };
struct queue {
	u64 dev;
	struct desc *desc;
	struct avail *avail;
	volatile struct used *used;
	u16 seen;
	u32 nr;
};

static struct queue disk, dice, rxq, txq, inputs[4];
static u8 *rx_buf, *tx_buf;
u32 nic_irq;
static struct sz_input *input_buf[4];
static int ninputs;
u64 disk_sectors;

static int add_queue(struct queue *q, u64 dev, u32 nr)
{
	q->dev = dev, q->nr = nr;
	w32(dev + 0x30, nr);
	if (r32(dev + 0x34) < QSIZE)
		return -1;
	w32(dev + 0x38, QSIZE);
	u8 *m = page_alloc(1);
	q->desc = (void *)m;
	q->avail = (void *)(m + 2048);
	q->used = (void *)(m + 4096);
	u64 a[3] = {v2p(m), v2p(m + 2048), v2p(m + 4096)};
	u32 reg[3] = {0x80, 0x90, 0xA0};
	for (int i = 0; i < 3; i++) {
		w32(dev + reg[i], (u32)a[i]);
		w32(dev + reg[i] + 4, (u32)(a[i] >> 32));
	}
	w32(dev + 0x44, 1);
	return 0;
}

// Agrees with a device on what it does, and gives it its queues.
static int setup(struct queue *const *q, u32 n, u64 dev, u64 want)
{
	w32(dev + 0x70, 0);
	w32(dev + 0x70, 1 | 2);
	u64 have = 0;
	for (u32 i = 0; i < 2; i++) {
		w32(dev + 0x14, i);
		have |= (u64)r32(dev + 0x10) << (32 * i);
	}
	have &= want | (1ull << 32);
	for (u32 i = 0; i < 2; i++) {
		w32(dev + 0x24, i);
		w32(dev + 0x20, (u32)(have >> (32 * i)));
	}
	w32(dev + 0x70, 1 | 2 | 8);
	if (!(r32(dev + 0x70) & 8))
		return -1;
	for (u32 i = 0; i < n; i++)
		if (add_queue(q[i], dev, i))
			return -1;
	w32(dev + 0x70, 1 | 2 | 4 | 8);
	return 0;
}

static void submit(struct queue *q, u16 head)
{
	q->avail->ring[q->avail->idx % QSIZE] = head;
	barrier();
	q->avail->idx++;
	barrier();
	w32(q->dev + 0x50, q->nr);
}

// The network card. Each packet has a place of 2 KB, and 12 bytes before it that
// are not used here.
#define PLACE 2048u
#define HEAD 12u

static void nic_init(u64 d, u32 irq)
{
	rx_buf = page_alloc(order_for(QSIZE * PLACE)), tx_buf = page_alloc(order_for(QSIZE * PLACE));
	if (!rx_buf || !tx_buf)
		return;
	u32 m[2] = {r32(d + 0x100), r32(d + 0x104)};
	memcpy(net.mac, m, 6);
	txq.avail->flags = 1;  // No interrupt for a packet that has gone.
	for (u16 k = 0; k < QSIZE; k++) {
		rxq.desc[k] = (struct desc){v2p(rx_buf + k * PLACE), PLACE, 2, 0};
		submit(&rxq, k);
	}
	nic_irq = irq;
	gic_enable(irq);
	net.up = 1;
}

void nic_send(const void *frame, u32 len)
{
	static u32 sent;
	barrier();
	// A packet that finds no place is lost, as on any network.
	if ((u16)(txq.avail->idx - txq.used->idx) >= QSIZE || len > PLACE - HEAD)
		return;
	u16 k = (u16)(sent++ % QSIZE);
	u8 *b = tx_buf + k * PLACE;
	memset(b, 0, HEAD);
	memcpy(b + HEAD, frame, len);
	txq.desc[k] = (struct desc){v2p(b), HEAD + len, 0, 0};
	submit(&txq, k);
}

void nic_poll(void)
{
	if (!net.up)
		return;
	w32(rxq.dev + 0x64, r32(rxq.dev + 0x60));
	barrier();
	while (rxq.used->idx != rxq.seen) {
		barrier();
		u32 at = rxq.seen++ % QSIZE, id = rxq.used->ring[at].id % QSIZE, len = MIN(rxq.used->ring[at].len, PLACE);
		if (len > HEAD)
			net_input(rx_buf + id * PLACE + HEAD, len - HEAD);
		submit(&rxq, (u16)id);
	}
}

// The sound card: one way out, of 48000 frames a second with two numbers of 16 bits.
#define BLOCKS 8u  // 80 ms. Fewer, and a busy machine would make holes in it.
static struct {
	int there, broken;
	u32 stream, next;
	struct queue ask, news, out, in;
	struct { short pcm[SOUND_BLOCK * 2]; u32 stream, end[2]; } *block;
} card;

// Asks the card one thing. What it says about it goes to `out`, after its one number of 4 bytes.
static int card_ask(const u32 *what, u32 n, u32 *out, u32 more)
{
	static u32 q[8], a[1 + 8];
	if (card.broken)
		return E_IO;
	memcpy(q, what, n * 4), memset(a, 0, sizeof a);
	card.ask.desc[0] = (struct desc){v2p(q), n * 4, 1, 1};
	card.ask.desc[1] = (struct desc){v2p(a), 4 + more * 4, 2, 0};
	submit(&card.ask, 0);
	for (u64 end = now_us() + 300000; card.ask.used->idx == card.ask.seen;)
		if (now_us() > end) {
			card.broken = 1;  // It may still write its answer, so nothing else is asked.
			return E_IO;
		}
	card.ask.seen++;
	barrier();
	memcpy(out, a + 1, more * 4);
	return *(volatile u32 *)a == 0x8000 ? 0 : E_IO;
}

static void card_init(u32 streams)
{
	card.ask.avail->flags = card.out.avail->flags = 1;  // No interrupts: the timer looks.
	for (u32 i = 0; i < MIN(streams, 8u) && !card.there; i++) {
		u32 is[8];  // Who it belongs to, what it can, the formats and the rates, and then the direction and how many numbers a frame has.
		if (!card_ask((u32[]){0x100, i, 1, 32}, 4, is, 8) && !(is[6] & 0xFF) && is[2] >> 5 & 1 && is[4] >> 7 & 1 && (is[6] >> 16 & 0xFF) >= 2)
			card.stream = i, card.there = 1;
	}
	if (card.there && !(card.block = page_alloc(order_for(BLOCKS * sizeof *card.block))))
		card.there = 0;
}

int card_there(void) { return card.there && !card.broken; }

int card_start(void)
{
	const u32 one = SOUND_BLOCK * 4, form = 2 | 5 << 8 | 7 << 16;  // Two numbers, of 16 bits, and 48000 in a second.
	return card_ask((u32[]){0x101, card.stream, one * BLOCKS, one, 0, form}, 6, NULL, 0) || card_ask((u32[]){0x102, card.stream}, 2, NULL, 0) ||
		       card_ask((u32[]){0x104, card.stream}, 2, NULL, 0)
		       ? E_IO
		       : 0;
}

void card_stop(void)
{
	card_ask((u32[]){0x105, card.stream}, 2, NULL, 0);
	card_ask((u32[]){0x103, card.stream}, 2, NULL, 0);
}

short *card_block(void)
{
	barrier();
	return card.broken || (u16)(card.out.avail->idx - card.out.used->idx) >= BLOCKS ? NULL : card.block[card.next % BLOCKS].pcm;
}

// Hands over the block that card_block gave.
void card_play(void)
{
	u16 k = (u16)(card.next % BLOCKS), d = (u16)(k * 3);
	card.block[k].stream = card.stream;
	card.out.desc[d] = (struct desc){v2p(&card.block[k].stream), 4, 1, (u16)(d + 1)};
	card.out.desc[d + 1] = (struct desc){v2p(card.block[k].pcm), SOUND_BLOCK * 4, 1, (u16)(d + 2)};
	card.out.desc[d + 2] = (struct desc){v2p(card.block[k].end), 8, 2, 0};
	submit(&card.out, d);
	card.next++;
}

int rng(void *buf, u32 n)
{
	static u8 page[64];
	if (pi && !pi_rng(buf, n))
		return 0;
	if (!dice.dev) {  // Good enough for a port number. Programs are told that it failed.
		u64 x = now_us() * 6364136223846793005ull + now_unix();
		for (u32 i = 0; i < n; i++, x = x * 6364136223846793005ull + 1)
			((u8 *)buf)[i] = (u8)(x >> 56);
		return E_IO;
	}
	for (u32 done = 0; done < n;) {
		dice.desc[0] = (struct desc){v2p(page), sizeof page, 2, 0};
		submit(&dice, 0);
		while (dice.used->idx == dice.seen)
			asm volatile("yield");
		barrier();
		u32 got = MIN(MIN(dice.used->ring[dice.seen++ % QSIZE].len, sizeof page), n - done);
		memcpy((u8 *)buf + done, page, got);
		done += got;
	}
	memset(page, 0, sizeof page);
	return 0;
}

// No device writes into the memory any more.
void virtio_stop(void)
{
	for (int i = 0; i < SLOTS; i++)
		if (r32(SLOT(i)) == 0x74726976 && r32(SLOT(i) + 4) == 2 && r32(SLOT(i) + 8))
			w32(SLOT(i) + 0x70, 0);
	usb_stop();
	barrier();
}

static u64 described(const char *node, u64 base, u64 *size);

void virtio_init(void)
{
	if (pi) {
		disk_sectors = pi_disk();
		return;
	}
	for (int i = SLOTS - 1; i >= 0; i--) {
		u64 d = SLOT(i);
		if (r32(d) != 0x74726976 || r32(d + 4) != 2)
			continue;
		u32 id = r32(d + 8);
		if (id == 2 && !disk.dev && !setup((struct queue *[]){&disk}, 1, d, 1ull << 9)) {
			disk_sectors = r32(d + 0x100) | (u64)r32(d + 0x104) << 32;
		} else if (id == 4 && !dice.dev) {
			if (setup((struct queue *[]){&dice}, 1, d, 0))
				dice.dev = 0;
		} else if (id == 1 && !net.up && !setup((struct queue *[]){&rxq, &txq}, 2, d, 1 << 5)) {
			nic_init(d, 48 + (u32)i);
		} else if (id == 25 && !card.there) {
			if (!setup((struct queue *[]){&card.ask, &card.news, &card.out, &card.in}, 4, d, 0))
				card_init(r32(d + 0x104));
		} else if (id == 18 && ninputs < 4) {
			struct queue *q = &inputs[ninputs];
			if (setup(&q, 1, d, 0))
				continue;
			struct sz_input *b = input_buf[ninputs++] = page_alloc(0);
			for (u16 k = 0; k < QSIZE; k++) {
				q->desc[k] = (struct desc){v2p(&b[k]), sizeof *b, 2, 0};
				submit(q, k);
			}
		}
	}
	u64 size, pcie = described("pcie@", 0, &size);
	if (pcie && pcie < RAM_BASE)  // Else it is beyond what is mapped.
		usb_init(pcie, 0x10000000);
}

static int disk_op(u32 type, u64 sector, void *buf, u32 len)
{
	static struct { u32 type, zero; u64 sector; u8 status; } req;
	struct queue *q = &disk;
	if (!q->dev)
		return E_IO;
	req.type = type, req.zero = 0, req.sector = sector, req.status = 0xFF;
	q->desc[0] = (struct desc){v2p(&req), 16, 1, (u16)(len ? 1 : 2)};
	q->desc[1] = (struct desc){len ? v2p(buf) : 0, len, (u16)(1 | (type == 0 ? 2 : 0)), 2};
	q->desc[2] = (struct desc){v2p(&req.status), 1, 2, 0};
	submit(q, 0);
	while (q->used->idx == q->seen)
		asm volatile("yield");
	q->seen++;
	barrier();
	w32(q->dev + 0x64, r32(q->dev + 0x60));
	return *(volatile u8 *)&req.status ? E_IO : 0;
}

int disk_rw(u64 sector, void *buf, u32 count, int write)
{
	if (sector + count > disk_sectors)
		return E_IO;
	if (pi)
		return pi_disk_rw(sector, buf, count, write);
	return disk_op(write ? 1 : 0, sector, buf, count * 512);
}

int disk_flush(void) { return pi ? pi_disk_flush() : disk_op(4, 0, NULL, 0); }

void input_poll(void)
{
	for (int i = 0; i < ninputs; i++) {
		struct queue *q = &inputs[i];
		while (q->used->idx != q->seen) {
			barrier();
			u16 id = (u16)q->used->ring[q->seen++ % QSIZE].id;
			struct sz_input e = input_buf[i][id];
			submit(q, id);
			win_poll_input(e.type, e.code, e.value);
		}
		w32(q->dev + 0x64, r32(q->dev + 0x60));
	}
}

// QEMU's firmware configuration device takes the address of the picture.
#define FWCFG 0x09020000ull
static u32 be32(u32 v) { return __builtin_bswap32(v); }

static void fw_dma(u32 control, void *buf, u32 len)
{
	static volatile struct { u32 control, len; u64 addr; } d __attribute__((aligned(16)));
	d.control = be32(control);
	d.len = be32(len);
	d.addr = __builtin_bswap64(v2p(buf));
	barrier();
	w64(FWCFG + 16, __builtin_bswap64(v2p((void *)&d)));
	barrier();
	while (be32(d.control) & ~1u)
		;
}

static void fw_read(u32 key, void *buf, u32 len) { fw_dma(key << 16 | 8 | 2, buf, len); }

// QEMU leaves a description of the machine at the start of the memory. The
// kernel looks up two things in it: how much memory there is at an address, and
// where PCI Express is. The file of the language model, if there is one, is also memory for the machine.
u32 model_mb;
static u64 described(const char *node, u64 base, u64 *size)
{
	const u32 *h = p2v(RAM_BASE);
	if (be32(h[0]) != 0xD00DFEED)
		return 0;
	const u32 *p = (const void *)((const u8 *)h + be32(h[2]));
	const char *names = (const char *)h + be32(h[3]);
	for (int inside = 0;;) {
		u32 t = be32(*p++);
		if (t == 1) {
			inside = !strncmp((const char *)p, node, strlen(node));
			p += strlen((const char *)p) / 4 + 1;
		} else if (t == 3) {
			u32 len = be32(p[0]);
			u64 at = (u64)be32(p[2]) << 32 | be32(p[3]);
			if (inside && !strcmp(names + be32(p[1]), "reg") && len >= 16 && (!base || at == base)) {
				*size = (u64)be32(p[4]) << 32 | be32(p[5]);
				return at;
			}
			p += 2 + (len + 3) / 4;
		} else if (t != 2 && t != 4) {
			return 0;
		}
	}
}

static u32 memory_at(u64 base)
{
	u64 size = 0;
	described("memory@", base, &size);
	return (u32)(size >> 20);
}

u32 ram_size_mb(void)
{
	if (pi)
		return pi_ram_mb();
	u32 mb = memory_at(RAM_BASE), more = mb == (MODEL_PA - RAM_BASE) >> 20 ? memory_at(MODEL_PA) : 0;
	if (more && !memcmp(p2v(MODEL_PA), "GGUF", 4))
		model_mb = more;
	return mb;
}

u32 *fb;
int fb_w, fb_h;

int fb_init(int w, int h)
{
	static struct { u32 size; u16 select, zero; char name[56]; } f;
	static struct __attribute__((packed)) { u64 addr; u32 fourcc, flags, w, h, stride; } c;
	static u32 count;
	if (pi)
		return pi_fb(w, h);
	fw_read(0x19, &count, 4);
	for (u32 i = 0; i < be32(count); i++) {
		fw_dma(2, &f, sizeof f);
		if (strcmp(f.name, "etc/ramfb"))
			continue;
		fb = page_alloc(order_for((u64)w * (u64)h * 4));
		if (!fb)
			return E_NOMEM;
		c.addr = __builtin_bswap64(v2p(fb));
		c.fourcc = be32(0x34325258);
		c.w = be32((u32)w), c.h = be32((u32)h), c.stride = be32((u32)w * 4);
		fw_dma((u32)__builtin_bswap16(f.select) << 16 | 8 | 16, &c, sizeof c);
		fb_w = w, fb_h = h;
		return 0;
	}
	return E_NOENT;
}
