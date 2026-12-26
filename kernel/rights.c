// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// What each program may do. The table is part of the kernel, so no program can
// change it. A program that is not in it, such as one from the disk, may compute,
// open windows, and use the one file that it was opened with.
#include "kernel.h"

#define ANY_FILE (R_READ | R_WRITE | R_DOCS | R_SET)

static const struct { const char *name; u32 rights; } T[] = {
	{"desktop", R_DESK | R_LAUNCH | R_READ | R_DOCS | R_SET | R_CLIP | R_PROCS | R_POWER | R_LOCK},
	{"shell", R_LAUNCH | ANY_FILE | R_LOCK},
	{"terminal", R_LAUNCH | R_CLIP},
	{"files", R_LAUNCH | ANY_FILE | R_CLIP},
	{"editor", R_DOCS | R_FILE | R_CLIP},
	{"paint", R_DOCS | R_FILE},
	{"picture", R_FILE},  // It takes files apart that may come from anybody.
	{"open", R_LAUNCH | R_READ},
	{"tasks", R_PROCS | R_KILL},
	{"settings", R_SET | R_CLIP},
	{"studio", R_LAUNCH | R_DOCS | R_CLIP},
	{"app", R_FILE},  // Whoever wrote the app, it can only draw, and write to its own file.
	{"model", 0},  // The large model reads and writes only through its two pipes.
	{"calculator", R_CLIP},
	{"chat", R_LAUNCH | R_CLIP},
	{"browser", R_NET | R_CLIP}, {"fetch", R_NET}, {"lookup", R_NET},
	{"ls", R_READ}, {"cat", R_READ}, {"grep", R_READ}, {"history", R_READ}, {"find", R_READ}, {"view", R_READ},
	{"write", R_DOCS}, {"append", R_DOCS},  // They reach the documents and nothing else.
	{"index", R_READ | R_SET},  // Reads the documents and writes one file, the index.
	{"moment", R_LAUNCH},  // Holds all files as they are now, and brings them back.
	{"ghost", R_LAUNCH},  // Starts a program that leaves no trace.
	{"try", R_LAUNCH},  // Runs a program in a layer over the files.
	{"tell", R_LAUNCH},  // The assistant looks with the commands above, and each has its own rights.
	{"rm", ANY_FILE}, {"mv", ANY_FILE}, {"cp", ANY_FILE}, {"mkdir", ANY_FILE}, {"restore", ANY_FILE},
	{"ps", R_PROCS}, {"events", R_PROCS}, {"trail", R_PROCS},
	{"kill", R_PROCS | R_KILL},
	{"off", R_POWER},
	{"lock", R_LOCK},
	{"home", R_HOME | R_DOCS},  // Keeps the documents the same on the machines at home.
	{"play", R_READ | R_LAUNCH},  // It starts only itself, to go on when the assistant is done.
	{"volume", R_SET},
	{"rights", R_LIMIT},  // Takes something away from a program.
	{"install", R_LIMIT | R_FILE},  // Puts the program into the system that is in the file it is opened with.
	{"rule", R_PROCS | R_RULE}, {"kernel", R_READ | R_PROCS | R_RULE},
	{"lang", R_SET}, {"habits", R_SET}, {"remind", R_SET},
	{"ask", R_LAUNCH | R_READ | R_DOCS | R_SET},
	{"selftest", ANY_FILE | R_FILE | R_PROCS}, {"broken", ANY_FILE | R_FILE},
	// These need nothing of the kind, and are here so that one can see it.
	{"calendar", 0}, {"complete", 0}, {"suggest", 0}, {"echo", 0}, {"status", 0}, {"date", 0},
	{"help", 0}, {"net", 0},
};

// How much memory each program may hold, in megabytes. Built-in programs get 128
// MB: the desktop was measured at 33 MB, the chat at 37 MB, the editor grew to 30 MB
// with a model's answer in it, and the small programs stayed at 2 to 14 MB. The
// assistant's app gets 96 MB, because its script may use 48 and a window over the whole
// screen takes 16, twice while its size changes. A program from the disk gets 48 MB. The
// model was measured at 610 MB, without its weights, which are read from the device.
#define LIMIT_BUILTIN 128
#define LIMIT_APP 96
#define LIMIT_DISK 48
#define PAGES_PER_MB 256
static const struct { const char *name; u32 mb; } LIMITS[] = {
	{"model", 1024}, {"app", LIMIT_APP},
};

// The most pages a program may hold. A small machine gives no program more than a
// quarter of its memory, and the model three quarters.
u32 limit_of(const struct program *g, const char *name)
{
	u32 mb = g ? LIMIT_BUILTIN : LIMIT_DISK;
	for (u64 i = 0; g && i < sizeof LIMITS / sizeof *LIMITS; i++)
		if (!strcmp(LIMITS[i].name, name))
			mb = LIMITS[i].mb;
	u64 most = mem_total() / 4 * (strcmp(name, "model") ? 1 : 3) / PAGE;
	return (u32)MIN((u64)mb * PAGES_PER_MB, most);
}

u32 rights_of(const struct program *g)
{
	if (!g)
		return R_FILE;
	for (u64 i = 0; i < sizeof T / sizeof *T; i++)
		if (!strcmp(T[i].name, g->name))
			return T[i].rights;
	return 0;
}

static int under(const char *path, const char *dir, u64 n) { return !strncmp(path, dir, n) && path[n] == '/'; }

// May this process read or change the file or folder? The path is a full one.
int may(const struct proc *p, const char *path, int write)
{
	if ((write && limits_file(path)) || (p->off & OFF_WRITE && write))
		return 0;
	if (p->off & OFF_DOCS && (!strcmp(path, "/documents") || under(path, "/documents", 10)))
		return 0;
	// The limit only takes away: a program that may change everything still may not
	// change a file outside the documents once it was started with SPAWN_DOCS.
	if (p->docs_only && write && !under(path, "/documents", 10))
		return 0;
	u32 r = p->rights;
	// The key of this machine and of the others at home. Not even a program that may read everything gets them.
	if (!strcmp(path, "/settings/home") || under(path, "/settings/home", 14))
		return !!(r & R_HOME);
	if (r & R_WRITE || (!write && r & R_READ))
		return 1;
	if (p->grant[0] && !strcmp(path, p->grant))
		return 1;
	if (r & R_DOCS && (under(path, "/documents", 10) || (!write && !strcmp(path, "/documents"))))
		return 1;
	if (r & R_SET && (under(path, "/settings", 9) || (!write && !strcmp(path, "/settings"))))
		return 1;
	// Every program has to know the language and the colours.
	return !write && !strcmp(path, "/settings/settings.txt");
}
