// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// What has to happen so that all machines at home have the same documents. Only comparing: the
// files themselves are read and written in home.c.
//
// Each machine keeps a list of its files. With a file stands which change of which machine is in
// it. So of two different files one can tell whether one of them came out of the other, on any
// number of machines and in whatever order they meet. A deleted file stays in the list, as a change
// like any other. When both sides changed a file without knowing of each other, the newer one keeps
// the name and the other is kept beside it, so nothing that a person wrote is lost.
#pragma once
#include "sense.h"

#define SYNC_FILES 4096
#define SYNC_SEEN 16
struct sync_seen { u64 id, n; };  // Change number n of this machine is in it. Zero: a free place.
struct sync_file { u8 hash[32]; u64 mtime; struct sync_seen seen[SYNC_SEEN]; char path[PATH_MAX]; };  // Zeros: it was deleted.
struct sync_list { struct sync_file *f; int n; };
#define SYNC_LINE (64 + 2 * 24 + SYNC_SEEN * 40 + PATH_MAX)

enum { SYNC_SAME, SYNC_THEIRS, SYNC_MINE, SYNC_JOIN, SYNC_MINE_WINS, SYNC_THEIRS_WIN };

int sync_there(const struct sync_file *f);  // Is it a file that exists?
struct sync_file *sync_find(const struct sync_list *l, const char *path);
struct sync_file *sync_add(struct sync_list *l, const char *path);  // Finds it, or makes an empty one. NULL when the list is full.
// Marks a change by this machine. False when there is no room to note it.
int sync_touch(struct sync_file *f, u64 id, u64 now);
// Compares the list with the files as they are, and marks what changed since.
int sync_update(struct sync_list *l, const struct sync_list *files, u64 id, u64 now);
int sync_covers(const struct sync_file *a, const struct sync_file *b);  // Is every change of b in a?
// What to do about one path, of which either side may know nothing. `out` is what both have then.
// Of two that were changed apart, the one that loses the name has to be kept beside it first.
int sync_what(const struct sync_file *mine, const struct sync_file *theirs, u64 id, u64 now, struct sync_file *out);
int sync_path(const char *path);  // Is it a path of a file in the documents, and nothing else?
void sync_other_name(char *out, const char *path, const char *from, int number);  // "plan.txt" becomes "plan (salon).txt".
// The list as text, a line for each file: hash, time, changes, path. Reading gives false when any line is wrong.
int sync_line(const struct sync_file *f, char *out);  // SYNC_LINE of room. The length.
char *sync_write(const struct sync_list *l, u32 *size);
int sync_read(struct sync_list *l, int max, const char *text, u64 n);
void sync_sort(struct sync_list *l);
