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
	SYS_COUNT
};

// Errors are returned as negative numbers.
enum {
	E_INVAL = -1, E_NOENT = -2, E_NOMEM = -3, E_NOSPC = -4, E_FAULT = -5, E_BADF = -6,
	E_EXIST = -7, E_PERM = -8, E_IO = -9, E_AGAIN = -10, E_ISDIR = -11, E_NOTDIR = -12,
	E_NOTEMPTY = -13, E_NOEXEC = -14, E_INTR = -15, E_PIPE = -16, E_NOSYS = -17,
};

enum { O_READ = 1, O_WRITE = 2, O_APPEND = 4 };
enum { KIND_NONE, KIND_FILE, KIND_DIR, KIND_DEL };
enum { SPAWN_DETACH = 1 };
enum { POWER_OFF, POWER_REBOOT };

#define PATH_MAX 128
#define NAME_MAX 64

struct sz_stat {
	u32 kind;
	u32 versions;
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
	char name[32];
};

struct sz_info {
	u64 mem_total, mem_free;
	u64 disk_total, disk_used;
	u64 uptime_us, idle_us;  // The idle time is an average of all processors.
	u32 procs, screen_w, screen_h, has_disk;
	u32 cpus, pad;
};

struct sz_time {
	u64 unix_s;
	u64 mono_us;
};

enum {
	EV_NONE, EV_KEY, EV_MOVE, EV_DOWN, EV_UP, EV_WHEEL, EV_RESIZE, EV_CLOSE, EV_FOCUS,
	EV_BLUR, EV_THEME,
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
};

struct sz_input {
	u16 type, code;
	i32 value;
};
