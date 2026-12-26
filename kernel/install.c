// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Programs that a person has put into the system. Such a file says in its first lines, in fixed
// words, what the program wants, and behind the line "---" comes the program itself:
//
//	sense program 1
//	name weather
//	net wttr.in
//	documents read
//	memory 64
//	---
//
// The kernel reads the lines itself and keeps the whole file where only it can write. The program
// gets just what the lines say, so a person who has read them has read everything. There are few words
// on purpose: one host and not the whole internet, the documents and not all files, and never the
// rights to start, stop or see other programs.
#include "kernel.h"

#define DIR "/settings/programs"
#define HEAD_MAX 1024
#define FILE_MAX (8u << 20)
#define MB_MIN 8
#define MB_MAX 128
static struct sz_install installed[INSTALL_MAX];  // Without a name, the place is free.

static int word(const char **p, char *out, u64 max)
{
	u64 n = 0;
	for (; **p && **p != ' ' && **p != '\n'; (*p)++) {
		if (n + 1 >= max)
			return 0;
		out[n++] = **p;
	}
	out[n] = 0;
	return n > 0;
}

static int plain(const char *s, const char *more)
{
	for (; *s; s++) {
		int ok = (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9');
		for (const char *m = more; *m; m++)
			ok |= *s == *m;
		if (!ok)
			return 0;
	}
	return 1;
}

// One line of the head. A line that is not understood is an error: what the person would
// not be told about must not be there.
static int line(const char *p, struct sz_install *o)
{
	char what[16], how[64];
	if (!word(&p, what, sizeof what) || *p++ != ' ' || !word(&p, how, sizeof how) || *p != '\n')
		return 0;
	if (!strcmp(what, "name") && !o->name[0])
		return strlen(how) > 1 && strlen(how) < 24 && plain(how, "-") && how[0] != '-' ? strlcpy(o->name, how, sizeof o->name), 1 : 0;
	if (!strcmp(what, "net") && !o->host[0]) {
		int dot = 0;
		for (const char *s = how; *s; s++)
			dot |= s != how && *s == '.' && s[1];
		if (!dot || !plain(how, ".-"))
			return 0;
		strlcpy(o->host, how, sizeof o->host), o->rights |= R_NET;
		return 1;
	}
	if (!strcmp(what, "documents") && !(o->rights & R_DOCS)) {
		int write = !strcmp(how, "write");
		o->rights |= R_DOCS, o->off |= write ? 0 : OFF_WRITE;
		return write || !strcmp(how, "read");
	}
	if (!strcmp(what, "clipboard")) {
		o->rights |= R_CLIP;
		return !strcmp(how, "yes");
	}
	if (!strcmp(what, "memory") && !o->mb) {
		for (const char *s = how; *s; s++) {
			if (*s < '0' || *s > '9' || o->mb > MB_MAX)
				return 0;
			o->mb = o->mb * 10 + (u32)(*s - '0');
		}
		return o->mb >= MB_MIN && o->mb <= MB_MAX;
	}
	return 0;
}

// Reads the head. The program begins at the place that is returned, or it is an error.
static i64 head(const char *d, u64 size, struct sz_install *o)
{
	static const char FIRST[] = "sense program 1\n";
	u64 at = sizeof FIRST - 1;
	memset(o, 0, sizeof *o);
	if (size < at || memcmp(d, FIRST, at))
		return E_NOEXEC;
	while (at < size && at < HEAD_MAX) {
		char l[96];
		u64 n = 0;
		while (at < size && n < sizeof l - 2 && d[at] != '\n')
			l[n++] = d[at++];
		if (at >= size || d[at++] != '\n')
			return E_INVAL;
		l[n] = '\n', l[n + 1] = 0;
		if (!strcmp(l, "---\n")) {
			o->mb = o->mb ? o->mb : 48;
			o->rights |= R_FILE;
			o->size = (u32)(size - at);
			return o->name[0] && size - at > 64 && !memcmp(d + at, "\177ELF", 4) ? (i64)at : E_NOEXEC;
		}
		if (!line(l, o))
			return E_INVAL;
	}
	return E_INVAL;
}

const struct sz_install *install_find(const char *path)
{
	if (strncmp(path, "/programs/", 10))
		return NULL;
	for (int i = 0; i < INSTALL_MAX; i++)
		if (installed[i].name[0] && !strcmp(installed[i].name, path + 10))
			return &installed[i];
	return NULL;
}

int install_get(int i, struct sz_install *out)
{
	for (int k = 0; k < INSTALL_MAX; k++)
		if (installed[k].name[0] && !i--) {
			*out = installed[k];
			return 0;
		}
	return E_NOENT;
}

static void place(const char *name, char *out)
{
	strlcpy(out, DIR "/", PATH_MAX);
	strlcpy(out + strlen(out), name, PATH_MAX - strlen(out));
}

// The program of an installed file, moved to the front of what was read.
int install_read(const struct sz_install *in, void **data, u64 *size)
{
	char path[PATH_MAX];
	struct sz_install now;
	place(in->name, path);
	int e = fs_read(path, 0, data, size);
	if (e)
		return e;
	u8 *d = *data;
	i64 at = head(*data, *size, &now);
	if (at < 0 || memcmp(&now, in, sizeof now)) {  // The disk no longer says what the person agreed to.
		kfree(*data);
		*data = NULL;
		return E_NOEXEC;
	}
	*size -= (u64)at;
	for (u64 i = 0; i < *size; i++)
		d[i] = d[i + (u64)at];
	return 0;
}

int install_look(const char *path, struct sz_install *out)
{
	void *d = NULL;
	u64 n = 0;
	int e = fs_read(path, 0, &d, &n);
	if (e)
		return e;
	i64 at = n > FILE_MAX ? E_NOSPC : head(d, n, out);
	kfree(d);
	return at < 0 ? (int)at : 0;
}

// Installs the file, if it still wants just what the person was shown.
int install_add(const char *path, const struct sz_install *shown)
{
	struct sz_install in;
	char to[PATH_MAX] = "/programs/";
	void *d = NULL;
	u64 n = 0;
	int e = fs_read(path, 0, &d, &n), i = 0;
	if (e)
		return e;
	i64 at = n > FILE_MAX ? E_NOSPC : head(d, n, &in);
	if (at < 0)
		e = (int)at;
	else if (memcmp(&in, shown, sizeof in))
		e = E_AGAIN;
	strlcpy(to + 10, in.name, sizeof to - 10);
	if (!e && program_find(to))
		e = E_EXIST;  // Nothing takes the name of a part of the system.
	while (!e && i < INSTALL_MAX && installed[i].name[0] && strcmp(installed[i].name, in.name))
		i++;
	for (int k = i; !e && k < INSTALL_MAX; k++)  // A new version takes the place of the old one.
		if (!strcmp(installed[k].name, in.name))
			i = k;
	if (!e && i == INSTALL_MAX)
		e = E_NOSPC;
	place(in.name, to);
	if (!e && fs_kind(DIR) != KIND_DIR)
		e = fs_mkdir(DIR);
	if (!e)
		e = fs_write(to, d, n);
	if (!e)
		installed[i] = in;
	kfree(d);
	return e;
}

int install_drop(const char *name)
{
	char path[PATH_MAX];
	for (int i = 0; i < INSTALL_MAX; i++) {
		if (!installed[i].name[0] || strcmp(installed[i].name, name))
			continue;
		place(name, path);
		int e = fs_remove(path);
		if (e)
			return e;
		memset(&installed[i], 0, sizeof *installed);
		limits_forget(name);
		return 0;
	}
	return E_NOENT;
}

void install_load(void)
{
	struct sz_stat st;
	char path[PATH_MAX];
	int k = 0;
	for (int i = 0; k < INSTALL_MAX && !fs_list(DIR, i, &st); i++) {
		place(st.name, path);
		if (!install_look(path, &installed[k]) && !strcmp(installed[k].name, st.name))
			k++;
		else
			memset(&installed[k], 0, sizeof *installed);
	}
}
