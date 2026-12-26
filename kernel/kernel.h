// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#pragma once
#include "../include/abi.h"
#include "part.h"

#define NULL ((void *)0)
#define PAGE 4096ull
#define KBASE 0xFFFFFF8000000000ull
#define RAM_BASE 0x40000000ull
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define ROUND_UP(x, a) (((x) + (a) - 1) & ~((u64)(a) - 1))
typedef __builtin_va_list va_list;

static inline u64 v2p(const void *v) { return (u64)v - KBASE; }
static inline void *p2v(u64 p) { return (void *)(p + KBASE); }

// Device registers use these plain loads and stores. The hypervisor of a Mac
// cannot decode the fancier forms that a compiler may choose on its own.
static inline u32 r32(u64 pa) { u32 v; asm volatile("ldr %w0, [%1]" : "=r"(v) : "r"(pa + KBASE)); return v; }
static inline void w32(u64 pa, u32 v) { asm volatile("str %w0, [%1]" : : "r"(v), "r"(pa + KBASE)); }
static inline void w64(u64 pa, u64 v) { asm volatile("str %0, [%1]" : : "r"(v), "r"(pa + KBASE)); }
static inline void barrier(void) { asm volatile("dsb sy" : : : "memory"); }

// lib.c
void *memcpy(void *d, const void *s, unsigned long n);
void *memmove(void *d, const void *s, unsigned long n);
void *memset(void *d, int c, unsigned long n);
int memcmp(const void *a, const void *b, unsigned long n);
unsigned long strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, unsigned long n);
unsigned long strlcpy(char *d, const char *s, unsigned long n);
u32 crc32(u32 crc, const void *data, u64 n);
void kprintf(const char *f, ...);
void panic(const char *f, ...) __attribute__((noreturn));

// mem.c
struct proc;
void mem_init(u64 ram);
void *page_alloc(int order);  // Zeroed, 2^order pages in one piece.
void page_free(void *p);
int order_for(u64 bytes);
void *kmalloc(u64 n);
void kfree(void *p);
u64 mem_total(void), mem_free(void);
enum { MAP_R = 0, MAP_W = 1, MAP_X = 2, MAP_SHARED = 4, MAP_PLAIN = 8 };  // Plain: without a cache.
int map_page(u64 *l1, u64 va, u64 pa, int flags);
u64 *walk(u64 *l1, u64 va, int make);
void unmap_range(u64 *l1, u64 va, u64 len);
void free_user_table(u64 *l1);
int copy_in(struct proc *p, void *dst, u64 uva, u64 n);
int copy_out(struct proc *p, u64 uva, const void *src, u64 n);
int copy_str(struct proc *p, char *dst, u64 uva, u64 max);
void flush_tlb(void);         // On every processor.
void use_table(u64 *l1);      // Changes the programs' half of the memory, on this one.
extern u64 *kernel_table;     // One without any program in it.

// dev.c
void uart_init(void), uart_putc(char c);
int uart_getc(void);
void gic_init(void);
void timer_init(void);
u64 now_us(void), now_unix(void);
extern u64 clock_base;
void irq_handle(void);
void power(int how);
void gic_enable(u32 irq);
void gic_cpu_init(void), gic_send(int cpu);
void timer_cpu_init(void), timer_start(void), timer_stop(void);

// virtio.c
void virtio_init(void);
extern u64 disk_sectors;
int disk_rw(u64 sector, void *buf, u32 count, int write);
int disk_flush(void);
void input_poll(void);
u32 ram_size_mb(void);
extern u32 model_mb;
#define MODEL_PA 0x80000000ull  // Where the machine shows the file of the language model.
int fb_init(int w, int h);
void nic_send(const void *frame, u32 len);
void nic_poll(void);
extern u32 nic_irq;
int rng(void *buf, u32 n);  // Random bytes. Fails without a device that makes them.
extern u32 *fb;
extern int fb_w, fb_h;

// The sound card. A block is 10 ms, and card_block gives the next free one, or nothing.
#define SOUND_BLOCK 480u
int card_there(void), card_start(void);
void card_stop(void), card_play(void);
short *card_block(void);

// sound.c
void sound_tick(void);
i64 refused(u32 right, const char *path);  // syscall.c
i64 sys_sound(int what, u64 at, u64 n);

// usb.c
void usb_init(u64 space, u64 window), usb_poll(void), usb_work(void), usb_stop(void);

// pi.c
#define PI_MAGIC 0x34495053454E5345ull  // From pi/start.S.
extern int pi;                // This is a Raspberry Pi and not a virtual machine.
u32 pi_ram_mb(void);
int pi_fb(int w, int h), pi_rng(void *buf, u32 n), device_there(u64 pa), pi_cpu(int i, u64 at);
void pi_power(int how);
u64 pi_disk(void);
int pi_disk_rw(u64 sector, void *buf, u32 count, int write), pi_disk_flush(void);

// fs.c
extern u64 fs_newest;
struct version {
	struct version *older;
	u64 seq, size, mtime, sector;
	u32 kind;
	u64 root;  // The record that it is in. That is the sector before it, or a batch.
};
// What a layer has in place of a file on the disk. It lives in memory only.
struct over {
	struct over *next;
	int layer, stale;  // Stale: the file on the disk was changed after the layer had touched it.
	u8 *data;
	struct version v;
};
struct node {
	char path[PATH_MAX];
	struct version *head;
	struct over *top;
};
int fs_mount(u64 sectors);  // E_PERM: the disk is locked.
// The lock. A word is what the person types, and its place 1 is for the recovery key.
int fs_locked(void);
int fs_unlock(const char *word);
int fs_check(const char *word);
int fs_lock(const char *word, const char *spare);  // Writes everything again, now encrypted.
int fs_lock_word(const char *word, const char *next);
int fs_lock_off(const char *word);
int fs_hint(int set);                             // -1 only asks.
void fs_tidy(void);                                // Wipes a part of what was there before the lock.
int fs_key(u8 key[32], int take);                  // For the next kernel.
void disk_ready(void);                             // After the disk is there, or was opened.
int fs_format(u64 sectors);
int fs_kind(const char *path);
int fs_stat(const char *path, struct sz_stat *st);
int fs_list(const char *dir, int index, struct sz_stat *st);
int fs_read(const char *path, u64 seq, void **data, u64 *size);
int fs_write(const char *path, const void *data, u64 size);
int fs_mkdir(const char *path);
int fs_remove(const char *path);
int fs_rename(const char *from, const char *to);
int fs_history(const char *path, struct sz_version *out, int max);
int fs_restore(const char *path, u64 seq);
u64 fs_used(void), fs_total(void);
// Moments of all files. A cleaning keeps what they need.
int fs_hold(const char *name);
int fs_free(const char *name);
int fs_moment(int i, struct sz_moment *out);
int fs_moment_into(const char *name);  // Into the layer that fs_layer names.
// A layer over the files. While fs_layer names one, all calls above see the files with its
// changes, and what they write stays in memory.
extern int fs_layer;
#define LAYERS 8
#define LAYER_MAX (16u << 20)  // Bytes that one layer may hold.
int fs_layer_new(void);                                        // Its number from 1 on, or an error.
int fs_layer_change(int layer, int i, struct sz_change *out);  // The change with this index, or E_NOENT.
int fs_layer_keep(int layer);  // Writes everything as one record: after a power cut all of it is there, or nothing.
void fs_layer_drop(int layer);

// events.c
void event_add(u32 kind, u32 sub, int pid, const char *name, i64 num, const char *text);
void event_here(u32 kind, u32 sub, i64 num, const char *text);
int event_next(u64 *before, struct sz_record *out);
// trail.c
u32 trail_cause(const char *text);
void trail_note(u32 kind, const char *path);  // What the process that runs now did.
void trail_net(u32 ip, u32 port, u64 out, u64 in);
void trail_names(const u8 *b, u32 n);
int trail_next(u64 *before, struct sz_trace *out);
void trail_clear(void);
int trail_is(u32 ip, const char *host);  // Is this the address of the host, or of a name under it?
// limits.c
void limits_start(struct proc *p, const struct proc *from, const struct sz_install *in);
void limits_forget(const char *name);
int limits_ask(const struct proc *p, const u8 *b, u32 n);  // May it ask the name server this?
int limits_get(int i, struct sz_limit *out);
int limits_set(const struct sz_limit *l);
void limits_load(void);
int limits_file(const char *path);
int limits_host(const struct proc *p, u32 ip, u32 port);
// install.c
const struct sz_install *install_find(const char *path);
int install_get(int i, struct sz_install *out);
int install_look(const char *path, struct sz_install *out);
int install_add(const char *path, const struct sz_install *shown);
int install_drop(const char *name);
int install_read(const struct sz_install *in, void **data, u64 *size);
void install_load(void);
int is_or_under(const char *name, const char *host);

// proc.c
struct frame { u64 x[31], sp, pc, spsr; u64 pad[2]; };
struct context { u64 x19_30[12], sp; };

enum { F_NONE, F_CONSOLE, F_PIPE_R, F_PIPE_W, F_FILE, F_SOCK };
struct pipe { u8 buf[8192]; u32 head, tail; int readers, writers; };
struct file {
	int type, refs, flags;
	struct pipe *pipe;
	struct sock *sock;
	u8 *data;
	int borrowed;  // The data belongs to the kernel image.
	u64 size, cap, pos;
	int layer;     // Where it is saved.
	char path[PATH_MAX];
};
#define NFD 16
#define NPROC 64
struct proc {
	struct context ctx;
	__attribute__((aligned(16))) u8 fp[528];
	int pid, state, parent, exit_code, killed;
	void *chan;
	u64 wake_at;
	void *kstack;
	u64 *l1;
	u64 brk;
	u32 pages;
	u64 cpu_us;
	struct file *fd[NFD];
	u32 rights;
	u32 off, off_from;            // What the person took away: in all, and from who started it.
	char host[64], host_from[64];  // The only host that it may talk to.
	u32 most;       // The most pages it may hold without a limit from the person.
	int layer;      // The layer over the files that it works in, or 0.
	u32 cause;      // The sentence that began it, or 0.
	int ghost;      // It leaves no trace: no events, a clipboard of its own, and its memory is wiped.
	int docs_only;  // Changes files only under /documents, with SPAWN_DOCS or from a parent that has it.
	char name[32], cwd[PATH_MAX];
	char grant[PATH_MAX];  // The file that it was opened with.
	struct proc *team;     // Of a thread: the process whose memory it shares.
	int threads;           // Of a process: how many share its memory.
	u32 limit;             // The most pages that it and its threads may hold.
	int tree;              // The program whose children, with their children, count together.
	int woke;              // It was asleep, so it goes before the others that are ready.
	u64 ready_at;          // Since when it could run.
};
extern struct proc procs[NPROC];

// cpu.c
#define NCPU 8
struct cpu {
	struct proc *run;    // What runs here.
	int id, idling, online;
	int claimed;         // It is about to look for work, and has been left one process.
	int resched;         // The one that runs has had its turn.
	u64 slice_start;
	struct proc idle;    // Runs when nothing else can. It is not in procs.
};
extern struct cpu cpus[NCPU];
extern int ncpus;
// A process may go on on another processor after schedule(), so this is always
// asked again and never kept.
static inline struct cpu *this_cpu(void) { struct cpu *c; asm volatile("mrs %0, tpidr_el1" : "=r"(c)); return c; }
#define cur (this_cpu()->run)
void cpu_first(void), cpu_start_others(void), cpu_kick(void);
void kernel_enter(void), kernel_leave(void);
extern int kernel_stay;
void idle_loop(void) __attribute__((noreturn));
u64 idle_time(void);

// rule.c
void rule_front(int pid);
int rule_on(u64 t), rule_points(const struct proc *p, u64 t);
void rule_waited(const struct proc *p, u64 t);
i64 rule_set(const struct sz_rule *r, u64 n);
const struct sz_rules *rule_now(void);
i64 rule_part(const struct sz_part *p);
int next_file(const char *path);
u64 next_room(u64 magic);         // Who started this kernel? The bytes at the end of the memory that belong to the kernel before.
i64 next_start(const char *path);  // Does not come back when it works.
i64 next_drop(void);
int next_key(void);  // Opens a locked disk with the key that the kernel before this one left.
void next_now(struct sz_next *out), next_begin(void), next_beat(int started), next_off(void);
int next_on_trial(void);
extern int next_leaving;
void next_leave(void);
int next_cpu(int i, u64 at);
void virtio_stop(void);
int cpu_start(int i);
int pace_wait(void);         // Waits until the program may use the network again. Then it may move PACE_PIECE bytes, or any number.
int pace_held(void);
void pace_moved(u64 bytes);
#define PACE_PIECE 8192
int rule_go_on(const struct cpu *c);  // May the program that runs keep the processor after this tick?

void proc_init(void);
int proc_spawn(const char *path, const char *args, int arglen, struct file *fds[3], int parent, const char *cwd, const char *grant, int docs, int layer);
i64 layer_new(void);
void proc_stop(struct proc *p);  // It ends as soon as it runs again.
int layer_ghost(void);           // A new layer that nobody can keep. It ends with its last program.
int proc_ghost(int pid);
void ghost_mark(struct proc *p);  // From now on it leaves no trace.
void clip_forget(int layer);      // A ghost has ended: its clipboard goes,
void model_forget(void);          // and what the model knows of it.
extern int wiping;
int layer_mine(int layer);       // Did the caller make it, and is it still there?
i64 layer_end(int layer, int keep);
void layer_done(int layer);
void schedule(void);
int sleep_on(void *chan, u64 deadline_us);
void wake(void *chan);
void wake_timers(void);
void proc_exit(int code) __attribute__((noreturn));
int proc_wait(int pid);
int proc_kill(int pid);
void file_get(struct file *f);
int file_put(struct file *f);
struct file *file_new(int type);
void sys_dispatch(struct frame *f);
void console_input(void);
int console_read(u8 *b, int n);

struct program { const char *name; const u8 *start, *end; };
extern const struct program programs[];
const struct program *program_find(const char *path);

// win.c
void win_poll_input(u16 type, u16 code, i32 value);
int is_desk(const struct proc *p);
void win_proc_exit(struct proc *p);
void sound_exit(struct proc *p);
i64 sys_win(int nr, u64 a, u64 b, u64 c, u64 d);
i64 sys_shared(u64 what);
i64 sys_thread(u64 pc, u64 arg, u64 sp);
i64 sys_hold(u64 at, u32 value, u64 ms);
i64 sys_release(u64 at);
int map_huge(u64 *l1, u64 va, u64 pa, u64 len);

// net.c
extern struct sz_net net;
void net_input(const u8 *frame, u32 n), net_tick(void);
struct sock *sock_open(int udp, u32 ip, u32 port, int *err);
struct sock *sock_wait(u32 port, int *err);
int net_home(u32 ip);  // Is it an address of the own network?
int sock_ready(struct sock *s), sock_is_udp(struct sock *s);
void sock_peer(struct sock *s, u32 *ip, u32 *port);
void sock_close(struct sock *s);
i64 sock_poll(struct sock *s), sock_give(struct sock *s, const u8 *b, u32 n);
u32 sock_take(struct sock *s, u8 *b, u32 n);

// rights.c
u32 rights_of(const struct program *g);  // NULL is a program from the disk.
u32 limit_of(const struct program *g, const char *name);  // The most pages it may hold.
struct proc *memory_of(struct proc *p);  // A thread counts with its team.
int charge(struct proc *p, u64 pages);  // Fails with E_NOMEM over the limit.
void uncharge(struct proc *p, u64 pages);
int may(const struct proc *p, const char *path, int write);
