// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Processes: starting a program, sharing the processor, waiting and ending.
//
// The kernel itself is never interrupted. Interrupts are taken while a program
// runs, or in the idle loop. One lock (cpu.c) lets one processor in at a time,
// so what is said here about processes cannot change under one's hands.
#include "kernel.h"

#define KSTACK_ORDER 2
#define KSTACK (PAGE << KSTACK_ORDER)
#define STACK_TOP 0x7FF0000000ull
#define STACK_PAGES 64
#define HEAP_BASE 0x1000000000ull
#define TREE_PROCS 32  // Live processes that one program without R_LAUNCH may have, with what it started.

struct proc procs[NPROC];
static int next_pid = 1, turn, hurried;

void switch_to(struct context *from, struct context *to);
void ret_to_user(void);
void fp_save(void *), fp_load(void *);

void proc_init(void)
{
	cpu_first();
	struct proc *p = &procs[0];
	p->pid = next_pid++;
	p->state = PROC_RUNNING;
	p->l1 = kernel_table;
	p->rights = ~0u;
	strlcpy(p->name, "kernel", sizeof p->name);
	strlcpy(p->cwd, "/", PATH_MAX);
	cur = p;
}

static u8 ghost_layer[LAYERS + 1];  // Is it one that nobody can keep?

static void reap(struct proc *p)
{
	int ghost = p->ghost;
	page_free(p->kstack);
	memset(p, 0, sizeof *p);
	wiping -= ghost;
}

static void ready(struct proc *p);

void proc_stop(struct proc *p)
{
	p->killed = 1;
	if (p->state == PROC_SLEEPING)
		ready(p);
}

void ghost_mark(struct proc *p)
{
	if (!p->ghost)
		p->ghost = 1, wiping++;
}

static void ready(struct proc *p)
{
	p->state = PROC_READY, p->ready_at = now_us();
	cpu_kick();
}

// Gives this processor to the next process that is ready. The lock stays closed
// until the other one is on its own stack, so no other processor can take up a
// process that is not put away completely.
void schedule(void)
{
	struct cpu *c = this_cpu();
	struct proc *old = c->run, *idle = &c->idle, *next = NULL;
	u64 t = now_us();
	old->cpu_us += t - c->slice_start;
	c->slice_start = t;
	c->resched = c->claimed = 0;
	if (old != idle && old->state == PROC_RUNNING)
		old->state = PROC_READY, old->ready_at = t;
	for (int i = 0; i < NPROC; i++)
		if (procs[i].state == PROC_ZOMBIE && !procs[i].parent && &procs[i] != old)
			reap(&procs[i]);
	// A program that woke up from sleep goes first, so a key or a click is answered
	// before the programs that only spin. The others take turns, as before.
	// Two programs that wake each other without end must not keep those away, so one
	// in nine picks is by turns whatever woke up.
	// A rule may change the order within each of the two groups (rule.c).
	int rule = rule_on(t);
	for (int pass = hurried >= 8; pass < 2 && !next; pass++) {
		hurried = pass ? 0 : hurried + 1;
		for (int i = 1, most = 0; i <= NPROC && (rule || !next); i++) {
			struct proc *p = &procs[(turn + i) % NPROC];
			if (p->state != PROC_READY || !(pass || p->woke))
				continue;
			int points = rule ? rule_points(p, t) : 0;
			if (!next || points > most)
				next = p, most = points;
		}
		if (next && pass)  // Whoever woke up takes nobody's turn.
			turn = (int)(next - procs);
	}
	if (next && next->woke)
		rule_waited(next, t);
	if (next)
		next->state = PROC_RUNNING, next->woke = 0;
	else
		next = idle;
	if (next == old)
		return;
	if (old == idle && c->id)
		timer_start();
	c->run = next;
	fp_save(old->fp);
	fp_load(next->fp);
	use_table(next->l1);
	switch_to(&old->ctx, &next->ctx);
}

// Sleeps until wake(chan) or the deadline. Zero means no deadline.
int sleep_on(void *chan, u64 deadline)
{
	if (cur->killed)
		return E_INTR;
	cur->chan = chan;
	cur->wake_at = deadline;
	cur->state = PROC_SLEEPING;
	schedule();
	cur->chan = NULL;
	cur->wake_at = 0;
	return cur->killed ? E_INTR : 0;
}

void wake(void *chan)
{
	for (int i = 0; i < NPROC; i++)
		if (procs[i].state == PROC_SLEEPING && procs[i].chan == chan)
			procs[i].woke = 1, ready(&procs[i]);
}

void wake_timers(void)
{
	u64 t = now_us();
	for (int i = 0; i < NPROC; i++)
		if (procs[i].state == PROC_SLEEPING && procs[i].wake_at && procs[i].wake_at <= t)
			procs[i].woke = 1, ready(&procs[i]);
}

// The process whose memory a program uses. A thread has none of its own.
struct proc *memory_of(struct proc *p) { return p->team ? p->team : p; }

// Counts pages for the memory of the process, or refuses when that goes over its limit.
// The event tells what was asked for, in bytes.
int charge(struct proc *p, u64 pages)
{
	p = memory_of(p);
	if (p->pages + pages > p->limit) {
		event_add(EVT_LIMIT, LIMIT_MEMORY, p->pid, p->name, (i64)(pages * PAGE), "");
		return E_NOMEM;
	}
	p->pages += (u32)pages;
	return 0;
}

void uncharge(struct proc *p, u64 pages) { memory_of(p)->pages -= (u32)pages; }

// How many processes and threads are live in one tree.
static int in_tree(int tree)
{
	int n = 0;
	for (int i = 0; i < NPROC; i++)
		if (procs[i].state != PROC_FREE && procs[i].state != PROC_ZOMBIE && procs[i].tree == tree)
			n++;
	return n;
}

struct file *file_new(int type)
{
	struct file *f = kmalloc(sizeof *f);
	if (f)
		f->type = type, f->refs = 1;
	return f;
}

void file_get(struct file *f)
{
	if (f)
		f->refs++;
}

// The last close of a file that was written saves it, as one step on the disk.
int file_put(struct file *f)
{
	int r = 0;
	if (!f || --f->refs)
		return 0;
	if (f->type == F_PIPE_R || f->type == F_PIPE_W) {
		if (f->type == F_PIPE_R)
			f->pipe->readers--;
		else
			f->pipe->writers--;
		wake(f->pipe);
		if (!f->pipe->readers && !f->pipe->writers)
			kfree(f->pipe);
	} else if (f->type == F_SOCK && f->sock) {
		sock_close(f->sock);
	} else if (f->type == F_FILE) {
		if (f->flags & O_WRITE)
		{
			int was = fs_layer;
			fs_layer = f->layer;
			r = fs_write(f->path, f->data, f->size);
			if (!r && !f->layer)
				trail_note(TRAIL_WRITE, f->path);
			fs_layer = was;
		}
		if (!f->borrowed)
			kfree(f->data);
	}
	kfree(f);
	return r;
}

struct elf { u8 id[16]; u16 type, machine; u32 version; u64 entry, phoff, shoff; u32 flags; u16 ehsize, phsize, phnum; };
struct phdr { u32 type, flags; u64 off, va, pa, filesz, memsz, align; };

static int load_elf(struct proc *p, const u8 *d, u64 size, u64 *entry)
{
	const struct elf *h = (const void *)d;
	if (size < sizeof *h || memcmp(h->id, "\177ELF\2\1", 6) || h->machine != 183 ||
	    h->phsize != sizeof(struct phdr) || h->phoff > size ||
	    h->phnum > (size - h->phoff) / sizeof(struct phdr))
		return E_NOEXEC;
	const struct phdr *ph = (const void *)(d + h->phoff);
	for (int i = 0; i < h->phnum; i++, ph++) {
		if (ph->type != 1 || !ph->memsz)
			continue;
		if (ph->off > size || ph->filesz > size - ph->off || ph->filesz > ph->memsz ||
		    ph->va < PAGE || ph->va >= HEAP_BASE || ph->memsz > HEAP_BASE - ph->va || ph->va % PAGE)
			return E_NOEXEC;
		if ((ph->flags & 3) == 3)
			return E_NOEXEC;  // Never both writable and executable.
		if (charge(p, ROUND_UP(ph->memsz, PAGE) / PAGE))
			return E_NOMEM;
		for (u64 o = 0; o < ph->memsz; o += PAGE) {
			u64 *e = walk(p->l1, ph->va + o, 0);
			if (e && *e)
				return E_NOEXEC;
			u8 *pg = page_alloc(0);
			if (!pg)
				return E_NOMEM;
			if (o < ph->filesz)
				memcpy(pg, d + ph->off + o, MIN(PAGE, ph->filesz - o));
			if (ph->flags & 1)
				for (u64 c = 0; c < PAGE; c += 16)
					asm volatile("dc cvau, %0" : : "r"(pg + c));
			int fl = (ph->flags & 2 ? MAP_W : 0) | (ph->flags & 1 ? MAP_X : 0);
			if (map_page(p->l1, ph->va + o, v2p(pg), fl)) {
				page_free(pg);
				return E_NOMEM;
			}
		}
	}
	asm volatile("dsb ish; ic ialluis; dsb ish; isb");
	*entry = h->entry;
	return 0;
}

// Puts the arguments, which come as strings one after the other, on the new
// stack, with the table of pointers that a program expects below them.
static int load_stack(struct proc *p, const char *args, int len, struct frame *f)
{
	if (charge(p, STACK_PAGES))
		return E_NOMEM;
	for (u64 i = 1; i <= STACK_PAGES; i++) {
		void *pg = page_alloc(0);
		if (!pg)
			return E_NOMEM;
		if (map_page(p->l1, STACK_TOP - i * PAGE, v2p(pg), MAP_W)) {
			page_free(pg);
			return E_NOMEM;
		}
	}
	u64 table[33], text = STACK_TOP - ROUND_UP((u64)len, 16);
	int argc = 0, start = 0;
	for (int i = 0; i < len; i++)
		if (!args[i]) {
			if (argc < 32)
				table[argc++] = text + (u64)start;
			start = i + 1;
		}
	table[argc] = 0;
	u64 sp = text - ROUND_UP((u64)(argc + 1) * 8, 16);
	if (copy_out(p, text, args, (u64)len) || copy_out(p, sp, table, (u64)(argc + 1) * 8))
		return E_FAULT;
	f->sp = sp;
	f->x[0] = (u64)argc;
	f->x[1] = sp;
	return 0;
}

const struct program *program_find(const char *path)
{
	if (strncmp(path, "/programs/", 10))
		return NULL;
	for (const struct program *g = programs; g->name; g++)
		if (!strcmp(g->name, path + 10))
			return g;
	return NULL;
}

int proc_spawn(const char *path, const char *args, int len, struct file *fds[3], int parent, const char *cwd, const char *grant, int docs, int layer)
{
	struct proc *p = NULL;
	int launch = !!(cur->rights & R_LAUNCH);
	// A program that may not launch can start at most TREE_PROCS processes in all, itself
	// included, and so can its children. Its children are the same, so the limit cannot be
	// got round by starting many of them.
	if (!launch && in_tree(cur->tree) >= TREE_PROCS) {
		event_add(EVT_LIMIT, LIMIT_PROGRAMS, cur->pid, cur->name, 0, "");
		return E_NOMEM;
	}
	for (int i = 0; i < NPROC && !p; i++)
		if (procs[i].state == PROC_FREE)
			p = &procs[i];
	if (!p)
		return E_AGAIN;
	const struct program *g = program_find(path);
	const struct sz_install *in = g ? NULL : install_find(path);
	void *data = NULL;
	u64 size = 0, entry = 0;
	int r = 0;
	if (g)
		size = (u64)(g->end - g->start);
	else if ((r = in ? install_read(in, &data, &size) : fs_read(path, 0, &data, &size)))
		return r;
	memset(p, 0, sizeof *p);
	const char *name = path;
	for (const char *s = path; *s; s++)
		if (*s == '/')
			name = s + 1;
	strlcpy(p->name, g ? g->name : name, sizeof p->name);
	p->most = in ? (u32)MIN((u64)in->mb * ((1 << 20) / PAGE), mem_total() / 4 / PAGE) : limit_of(g, p->name);
	limits_start(p, cur, in);
	p->kstack = page_alloc(KSTACK_ORDER);
	p->l1 = page_alloc(0);
	p->brk = HEAP_BASE;
	struct frame *f = p->kstack ? (void *)((u8 *)p->kstack + KSTACK - sizeof *f) : NULL;
	if (!p->kstack || !p->l1)
		r = E_NOMEM;
	if (!r)
		r = load_elf(p, g ? g->start : data, size, &entry);
	if (!r)
		r = load_stack(p, args, len, f);
	kfree(data);
	if (r) {
		if (p->l1)
			free_user_table(p->l1);
		if (p->kstack)
			page_free(p->kstack);
		memset(p, 0, sizeof *p);
		return r;
	}
	f->pc = entry;
	p->ctx.x19_30[11] = (u64)ret_to_user;
	p->ctx.sp = (u64)f;
	for (int i = 0; i < 3; i++) {
		p->fd[i] = fds[i];
		file_get(fds[i]);
	}
	strlcpy(p->cwd, cwd, PATH_MAX);
	// Only a program through which a person starts others can give more than it
	// has. Otherwise a small program could let a mighty one do its work.
	p->rights = in ? in->rights : rights_of(g);
	// What a child of a limited program starts is limited too, whatever rights it has.
	p->docs_only = docs || cur->docs_only;
	p->cause = cur->cause;
	p->layer = layer;
	if (layer && ghost_layer[layer])
		ghost_mark(p);
	if (!launch)
		p->rights &= cur->rights;
	if (grant && p->rights & R_FILE && (launch || may(cur, grant, 1)))
		strlcpy(p->grant, grant, PATH_MAX);
	p->parent = parent;
	p->pid = next_pid++;
	p->tree = launch ? p->pid : cur->tree;
	ready(p);
	return p->pid;
}

// A thread runs in the memory of the process that starts it, and only computes:
// it has no files, no windows and no rights of its own. It ends with the process.
i64 sys_thread(u64 pc, u64 arg, u64 sp)
{
	struct proc *p = NULL;
	for (int i = 0; i < NPROC && !p; i++)
		if (procs[i].state == PROC_FREE)
			p = &procs[i];
	if (!p || cur->threads >= NCPU || cur->team || (!(cur->rights & R_LAUNCH) && in_tree(cur->tree) >= TREE_PROCS))
		return E_AGAIN;
	memset(p, 0, sizeof *p);
	if (!(p->kstack = page_alloc(KSTACK_ORDER)))
		return E_NOMEM;
	struct frame *f = (void *)((u8 *)p->kstack + KSTACK - sizeof *f);
	memset(f, 0, sizeof *f);
	f->pc = pc, f->sp = sp & ~15ull, f->x[0] = arg;
	p->ctx.x19_30[11] = (u64)ret_to_user;
	p->ctx.sp = (u64)f;
	p->l1 = cur->l1;
	p->team = cur;
	p->docs_only = cur->docs_only;
	p->cause = cur->cause;
	p->layer = cur->layer;
	if (cur->ghost)
		ghost_mark(p);
	p->parent = cur->pid;
	p->tree = cur->tree;
	strlcpy(p->name, cur->name, sizeof p->name);
	p->pid = next_pid++;
	cur->threads++;
	ready(p);
	return p->pid;
}

// Sleeps as long as the number at the address is still this one, and until
// somebody releases it. Threads wait for each other in this way.
static u32 *word_at(u64 at)
{
	u64 *e = at % 4 || at >> 39 ? NULL : walk(cur->l1, at, 0);
	return e && *e & 1 ? (u32 *)((u8 *)p2v(*e & 0x0000FFFFFFFFF000ull) + (at & (PAGE - 1))) : NULL;
}
i64 sys_hold(u64 at, u32 value, u64 ms)
{
	u32 *w = word_at(at);
	if (!w)
		return E_FAULT;
	return __atomic_load_n(w, __ATOMIC_ACQUIRE) == value ? sleep_on(w, ms ? now_us() + ms * 1000 : 0) : 0;
}
i64 sys_release(u64 at)
{
	u32 *w = word_at(at);
	if (!w)
		return E_FAULT;
	wake(w);
	return 0;
}

static struct proc *by_pid(int pid)
{
	for (int i = 0; i < NPROC; i++)
		if (procs[i].state != PROC_FREE && procs[i].pid == pid)
			return &procs[i];
	return NULL;
}

// Who made each layer: a process, or -1 when it only waits for its last program to end.
static int layer_of[LAYERS + 1];

int layer_ghost(void)
{
	int l = fs_layer_new();
	if (l > 0)
		layer_of[l] = -1, ghost_layer[l] = 1;
	return l;
}

int proc_ghost(int pid)
{
	struct proc *p = pid ? by_pid(pid) : NULL;
	return p && p->ghost;
}

static int layer_users(int layer, int stop)
{
	int n = 0;
	for (int i = 0; i < NPROC; i++) {
		struct proc *p = &procs[i];
		if (p->state == PROC_FREE || p->state == PROC_ZOMBIE || p->layer != layer)
			continue;
		n++;
		if (stop) {
			p->killed = 1;
			if (p->state == PROC_SLEEPING)
				ready(p);
		}
	}
	return n;
}

i64 layer_new(void)
{
	int l = fs_layer_new();
	if (l > 0)
		layer_of[l] = cur->pid;
	return l;
}

int layer_mine(int layer) { return layer > 0 && layer <= LAYERS && layer_of[layer] == cur->pid; }

// Throws a layer away as soon as nobody works in it any more.
void layer_done(int layer)
{
	if (!layer || layer_of[layer] != -1 || layer_users(layer, 0))
		return;
	fs_layer_drop(layer), layer_of[layer] = 0;
	if (ghost_layer[layer])
		ghost_layer[layer] = 0, clip_forget(layer), model_forget();
}

i64 layer_end(int layer, int keep)
{
	if (keep) {
		if (layer_users(layer, 0))
			return E_AGAIN;  // A program could still be in the middle of its work.
		int e = fs_layer_keep(layer);
		if (!e)
			layer_of[layer] = 0;
		return e;
	}
	layer_users(layer, 1);
	layer_of[layer] = -1;
	layer_done(layer);
	return 0;
}

void proc_exit(int code)
{
	struct proc *p = cur;
	if (p->team) {
		use_table(kernel_table);
		p->l1 = kernel_table;
		p->team->threads--;
		wake(&p->team->threads);
		p->parent = 0, p->state = PROC_ZOMBIE;
		schedule();
		panic("a dead thread ran");
	}
	// The memory goes only when nobody runs in it any more.
	while (p->threads) {
		for (int i = 0; i < NPROC; i++)
			if (procs[i].state != PROC_FREE && procs[i].state != PROC_ZOMBIE && procs[i].team == p) {
				procs[i].killed = 1;
				if (procs[i].state == PROC_SLEEPING)
					ready(&procs[i]);
			}
		p->chan = &p->threads, p->wake_at = now_us() + 20000, p->state = PROC_SLEEPING;
		schedule();
	}
	p->chan = NULL, p->wake_at = 0;
	for (int i = 0; i < NFD; i++) {
		file_put(p->fd[i]);
		p->fd[i] = NULL;
	}
	win_proc_exit(p);
	sound_exit(p);
	for (int i = 0; i < NPROC; i++)
		if (procs[i].state != PROC_FREE && procs[i].parent == p->pid)
			procs[i].parent = 0;
	use_table(kernel_table);
	free_user_table(p->l1);
	p->l1 = kernel_table;
	p->pages = 0;
	p->exit_code = code;
	p->state = PROC_ZOMBIE;
	for (int l = 1; l <= LAYERS; l++)
		if (layer_of[l] == p->pid)
			layer_end(l, 0);
	layer_done(p->layer);
	struct proc *up = p->parent ? by_pid(p->parent) : NULL;
	if (up)
		wake(up);
	schedule();
	panic("a dead process ran");
}

// Returns the exit code of the child, or E_AGAIN when it still runs.
int proc_wait(int pid)
{
	struct proc *p = by_pid(pid);
	if (!p || p->parent != cur->pid)
		return E_NOENT;
	if (p->state != PROC_ZOMBIE)
		return E_AGAIN;
	int code = p->exit_code;
	reap(p);
	return code;
}

int proc_kill(int pid)
{
	struct proc *p = by_pid(pid);
	if (!p || p->state == PROC_ZOMBIE)
		return E_NOENT;
	if (p == &procs[0] || (p->parent != cur->pid && !(cur->rights & R_KILL))) {
		event_here(EVT_REFUSED, 0, R_KILL, p->name);
		return E_PERM;
	}
	p->killed = 1;
	event_add(EVT_KILLED, 0, p->pid, p->name, cur->pid, cur->name);
	if (p->state == PROC_SLEEPING)
		ready(p);
	return 0;
}

// The kind of fault, as the record of events has it.
static u32 fault_kind(u32 ec)
{
	switch (ec) {
	case 0x20: return FAULT_CODE;
	case 0x24: return FAULT_MEMORY;
	case 0x22: case 0x26: return FAULT_ALIGN;
	case 0x3C: return FAULT_STOP;
	case 0x00: return FAULT_INSTRUCTION;
	}
	return FAULT_OTHER;
}

static const char *fault_name(u32 ec)
{
	switch (ec) {
	case 0x20: return "ran code that is not there";
	case 0x24: return "touched memory that is not its own";
	case 0x22: case 0x26: return "used a misaligned address";
	case 0x3C: return "stopped itself";
	case 0x00: return "ran an unknown instruction";
	}
	return "did something forbidden";
}

// Does a device answer at this address? A read where nothing is ends in a fault, and trap() goes on
// behind this one read.
extern const char probe_at[];
__attribute__((noinline)) int device_there(u64 pa)
{
	register u64 at asm("x9") = pa + KBASE;
	register u64 yes asm("x10") = 1;
	asm volatile(".globl probe_at\nprobe_at: ldr w11, [%1]\n	dsb sy" : "+r"(yes) : "r"(at) : "x11", "memory");
	return (int)yes;
}

void trap(struct frame *f, int kind)
{
	u64 esr, far;
	if (kind == 8 || kind == 9)
		kernel_enter();  // The way back, ret_to_user, opens the lock again.
	asm volatile("mrs %0, esr_el1; mrs %1, far_el1" : "=r"(esr), "=r"(far));
	u32 ec = (u32)(esr >> 26) & 63;
	if (kind == 9) {
		irq_handle();
	} else if (kind == 8 && ec == 0x15) {
		sys_dispatch(f);
	} else if (kind == 8) {
		kprintf("[%s:%d] %s (address %p, at %p)\n", cur->name, cur->pid, fault_name(ec), far, f->pc);
		event_here(EVT_FAULT, fault_kind(ec), (i64)far, "");
		if (cur->team) {  // Then the whole program is of no use.
			cur->team->killed = 1;
			if (cur->team->state == PROC_SLEEPING)
				ready(cur->team);
		}
		proc_exit(139);
	} else if (kind == 4 && f->pc == (u64)probe_at) {
		f->x[10] = 0, f->pc += 4, kernel_stay = 1;
	} else {
		panic("exception %d in the kernel: esr %lx, address %p, at %p, process %s", kind, esr, far, f->pc, cur->name);
	}
	if (cur->killed)
		proc_exit(137);
	if (this_cpu()->resched)
		schedule();
	if (cur->killed)
		proc_exit(137);
}
