// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Physical pages (a buddy allocator), kernel memory, and page tables.
#include "kernel.h"

#define ORDERS 14
#define NIL 0xFFFFFFFFu
enum { PG_USED, PG_FREE, PG_SLAB };

struct page { u32 next, prev; u8 order, state, class; };
extern char _end[], _rodata[], _data[];

static struct page *pages;
static u32 npages, heads[ORDERS];
static u64 free_pages, usable;

static void push(u32 i, int o)
{
	pages[i] = (struct page){.next = heads[o], .prev = NIL, .order = (u8)o, .state = PG_FREE};
	if (heads[o] != NIL)
		pages[heads[o]].prev = i;
	heads[o] = i;
}

static void unlink(u32 i)
{
	struct page *p = &pages[i];
	if (p->prev != NIL)
		pages[p->prev].next = p->next;
	else
		heads[p->order] = p->next;
	if (p->next != NIL)
		pages[p->next].prev = p->prev;
	p->state = PG_USED;
}

static u32 index_of(const void *v) { return (u32)((v2p(v) - RAM_BASE) / PAGE); }

int wiping;  // How many programs are there that must leave no trace. Until the last is gone, all memory that comes free is wiped.

void page_free(void *v)
{
	u32 i = index_of(v);
	int o = pages[i].order;
	if (pages[i].state == PG_FREE)
		panic("page freed twice: %p", v);
	if (wiping)
		memset(v, 0, PAGE << o);
	free_pages += 1ull << o;
	while (o < ORDERS - 1) {
		u32 b = i ^ (1u << o);
		if (b >= npages || pages[b].state != PG_FREE || pages[b].order != o)
			break;
		unlink(b);
		i &= ~(1u << o);
		o++;
	}
	push(i, o);
}

void *page_alloc(int order)
{
	int o = order;
	while (o < ORDERS && heads[o] == NIL)
		o++;
	if (o >= ORDERS) {
		event_here(EVT_NOMEM, 0, (i64)((1ull << order) * PAGE), "");
		return NULL;
	}
	u32 i = heads[o];
	unlink(i);
	while (o > order) {
		o--;
		push(i + (1u << o), o);
	}
	pages[i].order = (u8)order;
	pages[i].state = PG_USED;
	free_pages -= 1ull << order;
	void *v = p2v(RAM_BASE + i * PAGE);
	memset(v, 0, PAGE << order);
	return v;
}

int order_for(u64 bytes)
{
	int o = 0;
	while ((PAGE << o) < bytes)
		o++;
	return o;
}

u64 mem_total(void) { return usable * PAGE; }
u64 mem_free(void) { return free_pages * PAGE; }

// Small objects come from pages that are cut into pieces of one size.
#define CLASSES 7  // 32 bytes to 2048 bytes.
static void *slab[CLASSES];

void *kmalloc(u64 n)
{
	int c = 0;
	if (n > 2048)
		return n > (PAGE << (ORDERS - 1)) ? NULL : page_alloc(order_for(n));
	while ((32ull << c) < n)
		c++;
	if (!slab[c]) {
		u8 *pg = page_alloc(0);
		if (!pg)
			return NULL;
		pages[index_of(pg)].state = PG_SLAB;
		pages[index_of(pg)].class = (u8)c;
		for (u64 k = 0; k < PAGE; k += 32ull << c) {
			*(void **)(pg + k) = slab[c];
			slab[c] = pg + k;
		}
	}
	void *v = slab[c];
	slab[c] = *(void **)v;
	memset(v, 0, 32ull << c);
	return v;
}

void kfree(void *v)
{
	if (!v)
		return;
	struct page *p = &pages[index_of(v)];
	if (p->state != PG_SLAB) {
		page_free(v);
		return;
	}
	if (wiping)
		memset(v, 0, 32ull << p->class);
	*(void **)v = slab[p->class];
	slab[p->class] = v;
}

#define PTE_VALID 1ull
#define PTE_TABLE 3ull
#define PTE_NORMAL 0x700ull  // Accessed, inner shareable, normal memory.
#define PTE_USER (1ull << 6)
#define PTE_RO (1ull << 7)
#define PTE_NG (1ull << 11)
#define PTE_PXN (1ull << 53)
#define PTE_UXN (1ull << 54)
#define PTE_SHARED (1ull << 55)  // Not ours to free. The hardware ignores it.
#define PTE_ADDR 0x0000FFFFFFFFF000ull

void flush_tlb(void) { asm volatile("dsb ishst; tlbi vmalle1is; dsb ish; isb" : : : "memory"); }

// Processes share one number for their addresses, so what this processor
// remembers of the last one has to go. The others have their own memory.
u64 *kernel_table;
void use_table(u64 *l1)
{
	asm volatile("dsb ish; msr ttbr0_el1, %0; isb; tlbi vmalle1; dsb nsh; isb" : : "r"(v2p(l1)) : "memory");
}

// The boot code mapped memory as writable and executable. This takes each part
// of the kernel down to what it needs: code runs, constants are read, the rest
// is data.
static void protect_kernel(void)
{
	u64 ttbr;
	asm volatile("mrs %0, ttbr1_el1" : "=r"(ttbr));
	u64 *l1 = p2v(ttbr & PTE_ADDR), *l2 = page_alloc(0);
	u64 text = 0x40400000, ro = v2p(_rodata), data = v2p(_data);
	for (u64 i = 0; i < 512; i++) {
		u64 pa = RAM_BASE + (i << 21), f = PTE_NORMAL | PTE_VALID | PTE_UXN;
		if (pa >= text && pa < ro)
			f |= PTE_RO;
		else if (pa >= ro && pa < data)
			f |= PTE_RO | PTE_PXN;
		else
			f |= PTE_PXN;
		l2[i] = pa | f;
	}
	l1[1] = v2p(l2) | PTE_TABLE;
	for (int i = 2; i < 9; i++)
		l1[i] |= PTE_PXN;
	flush_tlb();
	kernel_table = page_alloc(0);
	use_table(kernel_table);
}

void mem_init(u64 ram)
{
	for (int i = 0; i < ORDERS; i++)
		heads[i] = NIL;
	npages = (u32)(ram / PAGE);
	pages = (struct page *)ROUND_UP((u64)_end, PAGE);
	u64 first = (v2p(pages) + ROUND_UP(npages * sizeof *pages, PAGE) - RAM_BASE) / PAGE;
	for (u32 i = 0; i < npages; i++)
		pages[i] = (struct page){.state = PG_USED};
	for (u32 i = (u32)first; i < npages; i++)
		page_free(p2v(RAM_BASE + i * PAGE));
	usable = free_pages;
	protect_kernel();
}

u64 *walk(u64 *t, u64 va, int make)
{
	if (va >> 39)
		return NULL;
	for (int shift = 30; shift > 12; shift -= 9) {
		u64 *e = &t[(va >> shift) & 511];
		if ((*e & PTE_TABLE) == PTE_VALID)
			return NULL;  // A huge block. No call takes an address in one.
		if (!(*e & PTE_VALID)) {
			void *n = make ? page_alloc(0) : NULL;
			if (!n)
				return NULL;
			*e = v2p(n) | PTE_TABLE;
		}
		t = p2v(*e & PTE_ADDR);
	}
	return &t[(va >> 12) & 511];
}

int map_page(u64 *l1, u64 va, u64 pa, int flags)
{
	u64 *e = walk(l1, va, 1);
	if (!e)
		return E_NOMEM;
	*e = pa | PTE_NORMAL | PTE_TABLE | PTE_USER | PTE_NG | PTE_PXN |
	     (flags & MAP_W ? 0 : PTE_RO) | (flags & MAP_X ? 0 : PTE_UXN) |
	     (flags & MAP_SHARED ? PTE_SHARED : 0) | (flags & MAP_PLAIN ? 2 << 2 : 0);
	return 0;
}

// Blocks of 1 GB each, only to read. The end of the last one may have nothing in it.
int map_huge(u64 *l1, u64 va, u64 pa, u64 len)
{
	for (u64 o = 0; o < len; o += 1ull << 30) {
		u64 *e = &l1[(va + o) >> 30 & 511];
		if (*e && (*e & PTE_TABLE) != PTE_VALID)
			return E_INVAL;
		*e = (pa + o) | PTE_NORMAL | PTE_VALID | PTE_USER | PTE_NG | PTE_PXN | PTE_UXN | PTE_RO | PTE_SHARED;
	}
	flush_tlb();
	return 0;
}

void unmap_range(u64 *l1, u64 va, u64 len)
{
	for (u64 a = va; a < va + len; a += PAGE) {
		u64 *e = walk(l1, a, 0);
		if (e)
			*e = 0;
	}
	flush_tlb();
}

static void free_level(u64 *t, int depth)
{
	for (int i = 0; i < 512; i++) {
		if (!(t[i] & PTE_VALID) || (depth < 2 && (t[i] & PTE_TABLE) == PTE_VALID))
			continue;
		if (depth < 2)
			free_level(p2v(t[i] & PTE_ADDR), depth + 1);
		else if (!(t[i] & PTE_SHARED))
			page_free(p2v(t[i] & PTE_ADDR));
	}
	page_free(t);
}

void free_user_table(u64 *l1) { free_level(l1, 0); }

// The kernel never touches a program's addresses directly. It looks each page
// up and checks that the program itself could read or write there.
static int copy_user(struct proc *p, u8 *k, u64 uva, u64 n, int out)
{
	while (n) {
		u64 *e = walk(p->l1, uva, 0);
		if (!e || !(*e & PTE_VALID) || (out && (*e & PTE_RO)))
			return E_FAULT;
		u64 off = uva & (PAGE - 1), m = MIN(n, PAGE - off);
		u8 *u = (u8 *)p2v(*e & PTE_ADDR) + off;
		if (out)
			memcpy(u, k, m);
		else
			memcpy(k, u, m);
		k += m, uva += m, n -= m;
	}
	return 0;
}

int copy_in(struct proc *p, void *dst, u64 uva, u64 n) { return copy_user(p, dst, uva, n, 0); }
int copy_out(struct proc *p, u64 uva, const void *src, u64 n) { return copy_user(p, (void *)src, uva, n, 1); }

int copy_str(struct proc *p, char *dst, u64 uva, u64 max)
{
	for (u64 i = 0; i < max; i++) {
		int r = copy_user(p, (u8 *)&dst[i], uva + i, 1, 0);
		if (r)
			return r;
		if (!dst[i])
			return 0;
	}
	return E_INVAL;
}
