// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Another kernel on trial, started from the running one.
//
// The new kernel takes the place of the old one in the memory. One processor does not go with
// it: it runs a few instructions of the old kernel (watch.S) and looks whether the new one still
// counts. When it stops counting for 6 seconds, or panics, or its shell keeps ending, the machine
// starts again, and it starts with the old kernel, because that is what the machine loads.
//
// What happened is in /settings/kernel, a line "STATE NAME" that only the kernel writes:
//   trying  it was started and has not proved itself. Whoever finds this at a cold start is the
//           old kernel, and knows that the new one failed.
//   kept    it ran for KEEP_US. From then on the old kernel starts it at each start.
//   again   it was kept before, and was started again.
//   failed  the old kernel is back, and the new one is not started again.
// The image is copied to /settings/kernel.image, which no program can write, so what the person
// agreed to is what is started later.
#include "kernel.h"

#define STATE "/settings/kernel"
#define IMAGE "/settings/kernel.image"
#define MAGIC 0x4C414952545F5353ull
#define FIRST 0x40200000ull     // Where a kernel begins.
#define KEEP_US 20000000ull
#define HAND 16384
#define SEGS 8

// In the last 16 KB of the memory. The code comes 4 KB behind it. All versions of
// the kernel agree on what stands before the entry. watch.S knows the places of all of it.
static struct hand {
	u64 magic, beat, count, spare;
	u64 here[8], go[8];     // Of each processor: it has left the old kernel, and where the new one wants it.
	u64 entry, from, to;
	struct { u64 src, dst, len; } seg[SEGS + 1];
	u8 key[32];             // Of a locked disk that is open, so that nobody has to type the password again.
	u64 keyed;
} *hand;                        // Only in a kernel that was started by another one.
static char name[64];
static int state;               // One of NEXT_*.
static u64 began;
static u32 starts;
static int dropped;             // The person wants the old one next time, whatever comes of this one.
int next_leaving;               // The other processors come to next_leave (cpu.c).
static int ready_, gone, free_; // The last pages are written. How many came. The one that watched may go.
static u64 last_pages;
_Static_assert(__builtin_offsetof(struct hand, here) == 32 && __builtin_offsetof(struct hand, go) == 96 && __builtin_offsetof(struct hand, entry) == 160 && __builtin_offsetof(struct hand, seg) == 184 && NCPU <= 8, "watch.S knows these");

extern const u8 next_code[], next_here[], next_load[], next_watch[], next_park[], next_code_end[];
static const char *const WORDS[] = {"", "trying", "kept", "again", "failed"};

int next_file(const char *path) { return !strcmp(path, STATE) || !strcmp(path, IMAGE); }

static void clean(const void *p, u64 n)  // To the memory itself, for whoever reads it without a cache.
{
	for (u64 a = (u64)p & ~63ull; a < (u64)p + n; a += 64)
		asm volatile("dc civac, %0" : : "r"(a));
	asm volatile("dsb sy; ic iallu; dsb sy; isb");
}

static int put_state(int s)
{
	char t[96];
	state = s;
	if (dropped)
		return 0;
	strlcpy(t, WORDS[s], sizeof t);
	u64 n = strlen(t);
	t[n++] = ' ', n += strlcpy(t + n, name, sizeof t - n);
	t[n++] = '\n';
	return fs_write(STATE, t, n);
}

// The segments of the file, checked. The result is where the kernel ends with its empty memory.
static u64 look(const u8 *d, u64 size, struct hand *h, u64 limit)
{
	struct { u8 id[16]; u16 type, machine; u32 version; u64 entry, phoff, shoff; u32 flags; u16 eh, phsize, phnum; } e;
	struct { u32 type, flags; u64 off, va, pa, filesz, memsz, align; } p;
	u64 end = 0;
	int n = 0;
	if (size < sizeof e)
		return 0;
	memcpy(&e, d, sizeof e);
	if (memcmp(e.id, "\177ELF\2\1", 6) || e.type != 2 || e.machine != 183 || e.entry != FIRST || e.phsize != sizeof p || e.phoff > size || e.phnum > 16 || (u64)e.phnum * sizeof p > size - e.phoff)
		return 0;
	for (int i = 0; i < e.phnum; i++) {
		memcpy(&p, d + e.phoff + (u64)i * sizeof p, sizeof p);
		if (p.type != 1 || !p.memsz)
			continue;
		if (n == SEGS || p.off > size || p.filesz > size - p.off || p.filesz > p.memsz || p.pa < FIRST || p.pa >= limit || p.memsz > limit - p.pa || (p.pa | p.off) & 15)
			return 0;
		end = MAX(end, p.pa + p.memsz);
		if (h && p.filesz)
			h->seg[n].src = v2p(d) + p.off, h->seg[n].dst = p.pa, h->seg[n].len = p.filesz, n++;
	}
	if (h)
		h->seg[n].len = 0, h->entry = e.entry, h->from = FIRST, h->to = ROUND_UP(end, 4096);
	return end;
}

// Each processor leaves the old kernel here and does not come back. The first one loads the new
// kernel, since devices send their interrupts to it, the last one watches, and the others wait.
void next_leave(void)
{
	int me = this_cpu()->id;
	if (!ready_) {
		gone++;
		kernel_leave();
		while (!__atomic_load_n(&ready_, __ATOMIC_ACQUIRE))
			asm volatile("yield");
	}
	const u8 *part = !me ? next_load : me == ncpus - 1 ? next_watch : next_park;
	u64 code = last_pages + 4096, low;
	// The low half of the addresses becomes the memory itself, so the code goes on when the MMU is off.
	asm volatile("ldr %0, =boot_low\n msr ttbr0_el1, %0\n isb\n tlbi vmalle1\n dsb sy\n isb" : "=r"(low));
	register u64 x0 asm("x0") = last_pages, x1 asm("x1") = code + (u64)(part - next_code), x2 asm("x2") = (u64)me;
	asm volatile("br %3" : : "r"(x0), "r"(x1), "r"(x2), "r"(code + (u64)(next_here - next_code)));
	__builtin_unreachable();
}

// Does not come back. `d` holds the file, behind the place of the new kernel.
static void go(const u8 *d, u64 size, u64 top)
{
	struct hand *h = p2v(top - HAND);
	int me = this_cpu()->id;
	__atomic_store_n(&next_leaving, me + 1, __ATOMIC_RELEASE);
	for (int i = 0; i < ncpus; i++)
		if (i != me)
			gic_send(i);
	kernel_leave();
	for (u64 until = now_us() + 3000000; __atomic_load_n(&gone, __ATOMIC_ACQUIRE) < ncpus - 1 && now_us() < until;)
		asm volatile("yield");
	kernel_enter();
	if (gone < ncpus - 1)
		power(POWER_REBOOT);
	virtio_stop();
	memset(h, 0, HAND);
	h->magic = MAGIC, h->count = (u64)ncpus;
	h->keyed = (u64)fs_key(h->key, 0);
	look(d, size, h, v2p(d));
	memcpy((u8 *)h + 4096, next_code, (u64)(next_code_end - next_code));
	clean(h, HAND), clean(d, size);
	last_pages = v2p(h);
	__atomic_store_n(&ready_, 1, __ATOMIC_RELEASE);
	next_leave();
}

// Under a new kernel the processors wait in the last pages, and the one that watches comes last.
int next_cpu(int i, u64 at)
{
	if (i >= (int)hand->count - !free_)
		return 0;
	hand->go[i] = at;
	clean(&hand->go[i], 8);
	return 1;
}

static u64 memory_top(void) { return RAM_BASE + ((u64)MIN(ram_size_mb(), 8192) << 20); }

u64 next_room(u64 magic)
{
	hand = magic == MAGIC ? p2v(memory_top() - HAND) : NULL;
	return hand ? HAND : 0;
}

// The disk is locked. The old kernel may have left the key.
int next_key(void)
{
	if (!hand || !hand->keyed)
		return E_PERM;
	int e = fs_key(hand->key, 1);
	memset(hand->key, 0, sizeof hand->key), hand->keyed = 0;
	clean(hand->key, sizeof hand->key + 8);
	return e;
}

// Reads the image into one piece that the new kernel will not cover, and starts it.
static i64 start_image(int as)
{
	void *d;
	u64 size;
	int e = fs_read(IMAGE, 0, &d, &size);
	if (e)
		return e;
	if (ncpus < 2 || !look(d, size, NULL, v2p(d)) || v2p(d) + size > memory_top() - HAND) {
		kfree(d);
		return ncpus < 2 ? E_AGAIN : E_NOEXEC;
	}
	if ((e = put_state(as))) {
		kfree(d);
		return e;
	}
	kprintf("starting the kernel %s\n", name);
	go(d, size, memory_top());
	return E_IO;
}

i64 next_start(const char *path)
{
	void *d;
	u64 size;
	if (pi)  // The way there is known for the virtual machine only.
		return E_PERM;
	if (hand && state != NEXT_KEPT)  // The processor that watches this one still uses the last pages.
		return E_PERM;
	int e = fs_read(path, 0, &d, &size);
	if (e)
		return e;
	if (!look(d, size, NULL, memory_top() - HAND))
		e = E_NOEXEC;
	else if (ncpus < 2)
		e = E_AGAIN;
	else if (fs_remove(IMAGE), (e = fs_write(IMAGE, d, size))) {  // There may be no room for the one before as well.
		fs_remove(STATE), state = NEXT_NONE;
	} else {
		const char *s = path;
		for (const char *p = path; *p; p++)
			s = *p == '/' ? p + 1 : s;
		strlcpy(name, s, sizeof name);
		dropped = 0;
	}
	kfree(d);
	return e ? e : start_image(NEXT_TRYING);
}

// The person goes back to the kernel that the machine loads. It holds after the next start.
i64 next_drop(void)
{
	if (!state)
		return E_NOENT;
	int e = fs_remove(STATE);
	fs_remove(IMAGE);
	if (!e && !hand)
		state = NEXT_NONE;
	dropped = !e;
	return e;
}

void next_now(struct sz_next *out)
{
	*out = (struct sz_next){.state = (u32)state, .running = hand != NULL};
	strlcpy(out->name, name, sizeof out->name);
}

// After the disk is there. A cold start is one that no other kernel made.
void next_begin(void)
{
	void *d;
	u64 n;
	began = now_us();
	if (fs_read(STATE, 0, &d, &n))
		return;
	char *t = d;
	for (int i = 1; i < 5; i++) {
		u64 k = strlen(WORDS[i]);
		if (n > k + 1 && n < k + 2 + sizeof name && !memcmp(t, WORDS[i], k) && t[k] == ' ') {
			state = i;
			memcpy(name, t + k + 1, n - k - 2), name[n - k - 2] = 0;
		}
	}
	kfree(d);
	if (hand)
		return;
	if (state == NEXT_TRYING || state == NEXT_AGAIN) {
		kprintf("the kernel %s failed, this is the old one\n", name);
		put_state(NEXT_FAILED);
		event_add(EVT_NEXT, 0, 0, "kernel", 0, name);
	} else if (state == NEXT_KEPT) {
		if (start_image(NEXT_AGAIN) != E_AGAIN)  // With one processor this time, it can still start next time.
			put_state(NEXT_FAILED);
	}
}

// The loop of the first process calls this a few times a second, and says when it starts a program again.
void next_beat(int started)
{
	if (!hand || state == NEXT_KEPT)
		return;
	hand->beat++;
	clean(&hand->beat, 8);
	starts += (u32)started;
	if (starts > 6)
		panic("the shell or the desktop keeps ending");
	if (fs_locked() == LOCK_SHUT || now_us() - began < KEEP_US)
		return;
	put_state(NEXT_KEPT);
	event_add(EVT_NEXT, 1, 0, "kernel", 0, name);
	kprintf("the kernel %s stays\n", name);
	hand->beat = ~0ull;
	clean(&hand->beat, 8);
	free_ = 1;
	cpu_start(ncpus);  // The one that watched.
}

// Turned off by the person before it had proved itself. That is no failure.
void next_off(void)
{
	if (hand && state == NEXT_AGAIN)
		put_state(NEXT_KEPT);
	else if (hand && state == NEXT_TRYING)
		fs_remove(STATE);
}

int next_on_trial(void) { return hand != NULL; }
