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
	SYS_COUNT
};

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
enum { SPAWN_DETACH = 1, SPAWN_DOCS = 2 };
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
enum { EVT_FAULT, EVT_EXIT, EVT_KILLED, EVT_REFUSED, EVT_NOMEM, EVT_LIMIT, EVT_RULE };
// EVT_RULE: a rule was thrown away. The num is how much longer others waited, in microseconds.
// EVT_LIMIT is one of LIMIT_*, in sub. The num is the bytes that were asked for
// beyond the limit of memory, or zero when a program started too many others.
enum { LIMIT_MEMORY, LIMIT_PROGRAMS };
enum { FAULT_CODE, FAULT_MEMORY, FAULT_ALIGN, FAULT_STOP, FAULT_INSTRUCTION, FAULT_OTHER };
#define EVENTS_MAX 64  // How many the kernel keeps, and how many one call gives.
struct sz_record {
	u64 unix_s;
	i64 num;
	u32 kind, sub, pid, count;  // Count is how many times it happened.
	char name[32];
	char text[PATH_MAX];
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
};

struct sz_info {
	u64 mem_total, mem_free;
	u64 disk_total, disk_used;
	u64 uptime_us, idle_us;  // The idle time is an average of all processors.
	u32 procs, screen_w, screen_h, has_disk;
	u32 cpus;
	u32 model_mb;  // Zero when the machine was started without a language model.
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
	u64 pixels;
	char title[NAME_MAX];
	char about[256];  // The path or the address that the window is about. Empty for none.
};

struct sz_input {
	u16 type, code;
	i32 value;
};
