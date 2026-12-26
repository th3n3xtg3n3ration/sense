// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The contract between the kernel and programs. Both sides include this file.
#pragma once

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef int i32;
typedef long long i64;

enum {
	SYS_EXIT, SYS_WRITE, SYS_READ, SYS_OPEN, SYS_CLOSE, SYS_SPAWN, SYS_WAIT, SYS_KILL,
	SYS_SLEEP, SYS_TIME, SYS_PIPE, SYS_MEM, SYS_STAT, SYS_LIST, SYS_MKDIR, SYS_REMOVE,
	SYS_RENAME, SYS_HISTORY, SYS_RESTORE, SYS_PROCS, SYS_INFO, SYS_CHDIR, SYS_CWD,
	SYS_POWER, SYS_CLIP_SET, SYS_CLIP_GET, SYS_POLL,
	SYS_WIN_CREATE, SYS_WIN_UPDATE, SYS_WIN_EVENT, SYS_WIN_RESIZE, SYS_WIN_TITLE, SYS_WIN_CLOSE,
	SYS_DESK_OPEN, SYS_DESK_LIST, SYS_DESK_SEND, SYS_DESK_INPUT,
	SYS_CONNECT, SYS_NET, SYS_RANDOM, SYS_SHARED,
	SYS_THREAD, SYS_HOLD, SYS_RELEASE,
	SYS_DIAL, SYS_SERVE,  // Two pipes to the language model, and how it gets its end of them.
	SYS_EVENTS,  // The record of what went wrong, newest first.
	SYS_RULE,    // Sets or reads the rule for the order of programs (kernel/rule.c).
	SYS_WIN_ABOUT,  // What a window is about: a path, or an address. The desktop reads it.
	SYS_PART,    // Puts a part into the kernel that was written while it runs (kernel/part.c). One of PF_* if it made a mistake.
	SYS_LAYER,   // Layers over the files: LAYER_NEW, _LIST, _KEEP, _DROP. A program is put into one with SPAWN_IN.
	SYS_MOMENT,  // Moments of the whole disk: hold, let go, list, or put into a layer.
	SYS_CAUSE,   // The sentence of the person that begins what this program does next. Its children carry it.
	SYS_TRAIL,   // Who read, changed and sent what, the newest first. With no room, it is emptied.
	SYS_LIMIT,   // What the person takes away from a program: LIMIT_LIST or LIMIT_SET.
	SYS_NEXT,    // Another kernel on trial (kernel/next.c): NEXT_LOOK, NEXT_START or NEXT_DROP.
	SYS_LOCK,    // The lock of the disk: one of DISK_*.
	SYS_INSTALL, // Programs that a person puts into the system: INSTALL_LIST, _LOOK, _ADD or _DROP.
	SYS_ANSWER,  // Waits on a port for a machine of the home network. Gives the connection.
	SYS_SOUND,   // One of SOUND_*. A frame is two numbers of 16 bits, left and right, and a second has 48000.
	SYS_COUNT
};
// SOUND_PLAY: behind what is there, and it waits for room. SOUND_MIX: together with it, from now on, at once.
// SOUND_LEFT: how many frames are not heard yet. SOUND_SONG: the song of another program ends, since there is one at
// a time. SOUND_LEVEL: how loud all of it is, from 0 to SOUND_STEPS. Only the desktop sets it.
enum { SOUND_PLAY, SOUND_MIX, SOUND_LEFT, SOUND_STOP, SOUND_SONG, SOUND_LEVEL };
#define SOUND_RATE 48000
#define SOUND_STEPS 8
enum { LAYER_NEW, LAYER_LIST, LAYER_KEEP, LAYER_DROP,
       LAYER_ENTER, LAYER_LEAVE };  // The one that made a layer may work in it itself, and come out again.

// What the kernel holds once for everybody. SYS_SHARED gives its address, to read only.
enum { SHARED_FONTS, SHARED_MODEL };

// Errors are returned as negative numbers.
enum {
	E_INVAL = -1, E_NOENT = -2, E_NOMEM = -3, E_NOSPC = -4, E_FAULT = -5, E_BADF = -6,
	E_EXIST = -7, E_PERM = -8, E_IO = -9, E_AGAIN = -10, E_ISDIR = -11, E_NOTDIR = -12,
	E_NOTEMPTY = -13, E_NOEXEC = -14, E_INTR = -15, E_PIPE = -16, E_NOSYS = -17,
	E_NONET = -18, E_REFUSED = -19, E_TIMEOUT = -20, E_RESET = -21,
	E_TLS = -22, E_CERT = -23, E_NOHOST = -24, E_ANSWER = -25,  // Only from the library.
};

enum { O_READ = 1, O_WRITE = 2, O_APPEND = 4 };
enum { KIND_NONE, KIND_FILE, KIND_DIR, KIND_DEL };
// SPAWN_DOCS: the program, and whatever it starts, changes files only under /documents.
// SPAWN_GHOST: a layer of its own that nobody can keep. It is gone with its last program, and so is their memory.
enum { SPAWN_DETACH = 1, SPAWN_DOCS = 2, SPAWN_GHOST = 4 };
// The program, and whatever it starts, sees the files with the changes of this layer, and what
// it writes stays there until the one that made the layer keeps it or throws it away.
#define SPAWN_IN(layer) ((layer) << 8)
enum { POWER_OFF, POWER_REBOOT };

// What a program may do beyond computing and opening windows (kernel/rights.c).
enum {
	R_READ = 1,       // Read every file.
	R_WRITE = 2,      // Change every file.
	R_DOCS = 4,       // Read and change what is in /belgeler.
	R_SET = 8,        // Read and change what is in /ayar.
	R_FILE = 16,      // Read and change the file that it is opened with.
	R_CLIP = 32,      // The clipboard.
	R_PROCS = 64,     // See the other programs.
	R_KILL = 128,     // Stop them.
	R_POWER = 256,    // Turn the machine off.
	R_DESK = 512,     // See all windows and every key.
	R_NET = 2048,     // Talk to other computers.
	R_RULE = 4096,    // Give the kernel a rule for the order of programs.
	R_LOCK = 16384,   // Show the screen of the lock.
	R_HOME = 32768,   // Talk to machines of the home network, and be called by them.
	R_LIMIT = 8192,   // Take something away from a program, or give it back.
	R_LAUNCH = 1024,  // What it starts gets rights of its own, not only what this one has.
};

#define PATH_MAX 128
#define NAME_MAX 64

struct sz_stat {
	u32 kind;
	u32 versions;
	u32 rights, pad;  // Of a program in /program.
	u64 size;
	u64 mtime;
	char name[NAME_MAX];
};

// One change that a layer over the files holds. Before is what the disk has, after what it would have.
struct sz_change { u32 before, after; u64 old_size, size; u32 stale, pad; char path[128]; };
// A moment of the whole disk that is held: SYS_MOMENT with a name.
enum { MOMENT_HOLD, MOMENT_FREE, MOMENT_LIST,
       MOMENT_INTO };  // Fills a layer with what has to change so that all files are as they were then.
#define MOMENTS 8
struct sz_moment { u64 seq, mtime; char name[64]; };
struct sz_version {
	u64 seq;
	u64 size;
	u64 mtime;
	u32 kind;
	u32 pad;
};

enum { PROC_FREE, PROC_READY, PROC_RUNNING, PROC_SLEEPING, PROC_ZOMBIE };

struct sz_proc {
	i32 pid, parent;
	u32 state;
	u32 pages;
	u64 cpu_us;
	u32 rights, limit;  // The most pages it may hold.
	char name[32];
};

// What went wrong, as the kernel keeps it (kernel/events.c). The fault of an
// EVT_FAULT is one of FAULT_*, in sub. The num is the address of a fault, the
// error code of an exit, the process that stopped it, the right that was refused,
// or the bytes that were asked for when memory ran short. The text is the path
// that was refused, or the name of the process that stopped the program.
enum { EVT_FAULT, EVT_EXIT, EVT_KILLED, EVT_REFUSED, EVT_NOMEM, EVT_LIMIT, EVT_RULE, EVT_NEXT };
// EVT_NEXT: a whole kernel, named by the text, was kept when sub is 1. Otherwise it failed and the old one is back.
// EVT_RULE: a rule or a part was thrown away. The num is how much longer others waited, in
// microseconds, and the text names the one that waited, if it was a part. With a sub, one of
// PF_*, the part made a mistake instead.
// EVT_LIMIT is one of LIMIT_*, in sub. The num is the bytes that were asked for
// beyond the limit of memory, or zero when a program started too many others.
enum { LIMIT_MEMORY, LIMIT_PROGRAMS };
enum { FAULT_CODE, FAULT_MEMORY, FAULT_ALIGN, FAULT_STOP, FAULT_INSTRUCTION, FAULT_OTHER };
// DISK_LOOK gives one of LOCK_*, and more: DISK_US and DISK_TR for the screen of the lock, and to the desktop
// what a program asked it to show, once. Words go from the desktop to the kernel and to nobody else.
enum { DISK_LOOK, DISK_ASK, DISK_OPEN, DISK_LOCK, DISK_WORD, DISK_FREE, DISK_CHECK, DISK_HINT };
enum { LOCK_NONE, LOCK_SHUT, LOCK_OPEN, DISK_TR = 4, DISK_US = 8, DISK_DARK = 16, DISK_ASKED = 256 };
enum { ASK_NOTHING, ASK_SCREEN, ASK_LOCK, ASK_WORD, ASK_FREE };  // Times DISK_ASKED.
enum { NEXT_LOOK, NEXT_START, NEXT_DROP };
enum { NEXT_NONE, NEXT_TRYING, NEXT_KEPT, NEXT_AGAIN, NEXT_FAILED };
struct sz_next { u32 state, running; char name[64]; };  // Running: this is the kernel that was started by another one.
#define EVENTS_MAX 64  // How many the kernel keeps, and how many one call gives.
struct sz_record {
	u64 unix_s;
	i64 num;
	u32 kind, sub, pid, count;  // Count is how many times it happened.
	char name[32];
	char text[PATH_MAX];
};

// What a program did with a file or an address, and the sentence that began it.
enum { TRAIL_READ, TRAIL_WRITE, TRAIL_REMOVE, TRAIL_MOVE, TRAIL_NET };
#define TRAIL_MAX 256
struct sz_trace {
	u64 unix_s, out, in;  // Bytes, for an address.
	u32 kind, pid, count, cause;  // The number of the sentence, or 0 for none.
	u32 ip, port;  // For an address. Its name is in text when the name server has told it.
	char name[32], text[PATH_MAX], why[128];
};

// What a person took away from a program. It never gives more than the kernel's own table.
enum { LIMIT_LIST, LIMIT_SET };
enum { OFF_NET = 1, OFF_DOCS = 2, OFF_WRITE = 4, OFF_CLIP = 8, OFF_ALL = 15 };
#define LIMITS_MAX 16
struct sz_limit {
	char name[32], host[64];  // The only host that it may talk to, or empty for any.
	u32 off, mb;              // And the most memory, or 0.
};

// What an installed program wants, from the first lines of its file (kernel/install.c).
enum { INSTALL_LIST, INSTALL_LOOK, INSTALL_ADD, INSTALL_DROP };
#define INSTALL_MAX 16
struct sz_install {
	char name[32], host[64];     // The one host that it talks to, or empty for none.
	u32 rights, off, mb, size;   // OFF_WRITE in off: it only reads the documents.
};

// One line of a rule: whoever it is true for gets the points, and more points go first.
enum { RULE_NAME, RULE_FRONT, RULE_WAITED, RULE_MEMORY };
enum { RULE_NONE, RULE_TRIAL, RULE_KEPT, RULE_DROPPED };
#define RULE_LINES 8
struct sz_rule {
	u32 who;
	i32 points;     // From -100 to 100.
	u32 more;       // Waited more than so many milliseconds, or holds more than so many megabytes.
	char name[32];  // Of the program, for RULE_NAME.
};
struct sz_rules {
	u32 n, state;
	u32 without_us, with_us;  // How long the programs that the rule does not lift waited on average.
	struct sz_rule r[RULE_LINES];
	u32 part;   // Instead of lines, a part of the kernel decides.
	u32 fault;  // One of PF_*, when the part was thrown away because of one.
	char title[64];  // What the part is, in the words of whoever gave it.
	u32 paces;       // The part decides nothing but how fast programs use the network.
};

// A part of the kernel that is written while it runs. order() says who goes first, as
// the points of a rule do, slice() for how many milliseconds a program may go on, and pace()
// how many KB a second it may move over its connections, where 0 is as many as it can.
#define PART_CODE 512
#define PART_NAMES 8
#define PART_KEEP 8
#define PART_LOCALS 16
#define PART_NONE 0xFFFFFFFFu
// What the kernel tells a part about the program: its window has the keyboard, it just
// woke up, how many ms it has waited, the MB it holds, the ms it has computed in all, its
// threads, the time in ms since the start of the system, the KB that it has moved over the
// network in all, and the KB a second that all other programs move now.
enum { PI_FRONT, PI_WOKE, PI_WAITED, PI_MEMORY, PI_RAN, PI_THREADS, PI_NOW, PI_MOVED, PI_BUSY, PI_COUNT };
// The steps. The lowest 8 bits name the step, and the rest is its number.
enum { P_NUM, P_IN, P_GET, P_KGET, P_IS, P_GO, P_SET, P_KSET, P_ZERO, P_NOT, P_RET, P_ADD, P_SUB, P_MUL, P_DIV, P_REM, P_LT, P_LE, P_EQ };
enum { PF_NONE, PF_JUMP, PF_STACK, PF_CODE, PF_ZERO, PF_STEPS };
struct sz_part {
	u32 n, names;
	u32 order, slice, pace;  // Where they begin, or PART_NONE.
	i64 keep[PART_KEEP];  // The numbers that stay from one call to the next.
	char name[PART_NAMES][32], title[64];
	u32 code[PART_CODE];
};

enum { CPU_AES = 1, CPU_DOT = 2 };  // AES, and sums of products of 8-bit numbers. A Raspberry Pi 4 has neither.
struct sz_info {
	u64 mem_total, mem_free;
	u64 disk_total, disk_used;
	u64 uptime_us, idle_us;  // The idle time is an average of all processors.
	u32 procs, screen_w, screen_h, has_disk;
	u32 cpus;
	u32 model_mb;  // Zero when the machine was started without a language model.
	u32 cpu;       // What the processor can do, of CPU_*.
	u32 away_mb;   // Without a model here: the one of another machine at home that answers instead.
};

// Addresses are plain numbers: 10.0.2.15 is 0x0A00020F.
struct sz_net {
	u32 up, ip, mask, gateway, dns;
	u8 mac[6], pad[6];
	u64 sent, received;
};
enum { NET_TCP, NET_UDP };

struct sz_time {
	u64 unix_s;
	u64 mono_us;
};

enum {
	EV_NONE, EV_KEY, EV_MOVE, EV_DOWN, EV_UP, EV_WHEEL, EV_RESIZE, EV_CLOSE, EV_FOCUS,
	EV_BLUR, EV_THEME, EV_KEYUP,
};
enum { MOD_SHIFT = 1, MOD_CTRL = 2, MOD_ALT = 4, MOD_ALTGR = 8, MOD_SUPER = 16, MOD_CAPS = 32 };

struct sz_event {
	u32 type;
	i32 x, y;
	u32 key;  // An evdev key code, a mouse button, or the theme.
	u32 ch;   // The character that the key gives, or zero.
	u32 mods;
};

struct sz_win {
	i32 id, pid;
	u32 w, h;
	u32 damaged;
	u32 slot;
	u32 ghost, unused;  // Does it belong to a program that leaves no trace?
	u64 pixels;
	char title[NAME_MAX];
	char about[256];  // The path or the address that the window is about. Empty for none.
};

struct sz_input {
	u16 type, code;
	i32 value;
};
