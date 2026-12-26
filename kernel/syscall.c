// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// What programs may ask of the kernel. Every pointer and length that comes from
// a program is checked before it is used.
#include "kernel.h"

#define FILE_MAX (24ull << 20)
#define MEM_MAX (512ull << 20)

static struct { u8 *b; u64 len; } clips[LAYERS + 1];  // Every ghost has one of its own, and all others share the first.

// The bytes that came from the serial port and that nobody has read yet.
static u8 con[256];
static u32 con_head, con_tail;

void console_input(void)
{
	for (int c; con_head - con_tail < sizeof con && (c = uart_getc()) >= 0;)
		con[con_head++ % sizeof con] = (u8)c;
	if (con_head != con_tail)
		wake(con);
}

// Makes a full path without "." and ".." from a path that may be relative.
static int clean_path(const char *s, char *out)
{
	char t[PATH_MAX * 2 + 2];
	t[0] = 0;
	if (s[0] != '/')
		strlcpy(t, cur->cwd, PATH_MAX);
	u64 n = strlen(t);
	t[n++] = '/';
	strlcpy(t + n, s, PATH_MAX);
	n = 0;
	for (const char *p = t; *p;) {
		while (*p == '/')
			p++;
		u64 len = 0;
		while (p[len] && p[len] != '/')
			len++;
		if (len == 2 && p[0] == '.' && p[1] == '.') {
			while (n && out[--n] != '/')
				;
		} else if (len && !(len == 1 && p[0] == '.')) {
			if (len >= NAME_MAX || n + len + 2 > PATH_MAX)
				return E_INVAL;
			out[n++] = '/';
			memcpy(out + n, p, len);
			n += len;
		}
		p += len;
	}
	if (!n)
		out[n++] = '/';
	out[n] = 0;
	return 0;
}

static int full_path(u64 uva, char *out)
{
	char s[PATH_MAX];
	int e = copy_str(cur, s, uva, PATH_MAX);
	return e ? e : clean_path(s, out);
}

// Records that a right was refused, and gives the refusal.
i64 refused(u32 right, const char *path)
{
	event_here(EVT_REFUSED, 0, right, path);
	return E_PERM;
}

static int in_programs(const char *path) { return !strncmp(path, "/programs", 9) && (!path[9] || path[9] == '/'); }

static int put_fd(struct file *f)
{
	if (!f)
		return E_NOMEM;
	for (int i = 0; i < NFD; i++)
		if (!cur->fd[i]) {
			cur->fd[i] = f;
			return i;
		}
	return E_AGAIN;
}

static struct file *get_fd(u64 i) { return i < NFD ? cur->fd[i] : NULL; }

static i64 sys_open(u64 uva, u32 flags)
{
	char path[PATH_MAX];
	int e = full_path(uva, path);
	if (e)
		return e;
	int write = !!(flags & O_WRITE), kind = fs_kind(path);
	const struct program *g = program_find(path);
	if (in_programs(path) ? write : !may(cur, path, write))
		return refused(write ? R_WRITE : R_READ, path);
	if (in_programs(path) && !path[9])
		return E_ISDIR;
	if (kind == KIND_DIR)
		return E_ISDIR;
	struct file *f = file_new(F_FILE);
	if (!f)
		return E_NOMEM;
	strlcpy(f->path, path, PATH_MAX);
	f->layer = cur->layer;
	if (g) {
		f->data = (u8 *)g->start, f->size = (u64)(g->end - g->start), f->borrowed = 1;
	} else if (!write || (flags & O_APPEND)) {
		void *d = NULL;
		e = fs_read(path, 0, &d, &f->size);
		f->data = d, f->cap = f->size;
		if (e == E_NOENT && write)
			e = 0;
	}
	if (!e && write && !g) {
		// Learn now, not at the end, that the folder is missing.
		char dir[PATH_MAX];
		strlcpy(dir, path, PATH_MAX);
		u64 n = strlen(dir);
		while (dir[n - 1] != '/')
			n--;
		dir[n > 1 ? n - 1 : 1] = 0;
		if (fs_kind(dir) != KIND_DIR)
			e = E_NOENT;
	}
	int fd = e ? e : put_fd(f);
	if (fd < 0) {
		file_put(f);
		return fd;
	}
	f->pos = flags & O_APPEND ? f->size : 0;
	f->flags = (int)flags;
	// Every program reads the settings at its start, which tells nothing.
	if (!write && !g && strcmp(path, "/settings/settings.txt"))
		trail_note(TRAIL_READ, path);
	return fd;
}

static i64 file_write(struct file *f, u64 uva, u64 n)
{
	if (!(f->flags & O_WRITE))
		return E_BADF;
	if (n > FILE_MAX || f->pos + n > FILE_MAX)
		return E_NOSPC;
	if (f->pos + n > f->cap) {
		u64 cap = MAX(f->cap * 2, MAX(f->pos + n, 4096));
		u8 *d = kmalloc(cap);
		if (!d)
			return E_NOMEM;
		memcpy(d, f->data, f->size);
		kfree(f->data);
		f->data = d, f->cap = cap;
	}
	if (copy_in(cur, f->data + f->pos, uva, n))
		return E_FAULT;
	f->pos += n;
	f->size = MAX(f->size, f->pos);
	return (i64)n;
}

static i64 sock_write(struct sock *s, u64 uva, u64 n)
{
	u8 b[1472];
	u32 ip, port;
	sock_peer(s, &ip, &port);
	if (!limits_host(cur, ip, port))  // It was taken away after the connection was made.
		return refused(R_NET, cur->host);
	int udp = sock_is_udp(s);  // Small questions such as those for names are not held back.
	for (u64 done = 0; done < n;) {
		u32 m = (u32)MIN(n - done, sizeof b);
		int wait = udp ? 0 : pace_wait();
		if (wait)
			return wait;
		if (copy_in(cur, b, uva + done, m))
			return E_FAULT;
		if (cur->host[0] && ip == net.dns && port == 53 && !trail_is(ip, cur->host) && (!sock_is_udp(s) || !limits_ask(cur, b, m)))
			return refused(R_NET, cur->host);
		i64 k = sock_give(s, b, m);
		if (k < 0)
			return k;
		done += (u64)k;
		pace_moved((u64)k);
		int e = k ? 0 : sleep_on(s, 0);
		if (e)
			return e;
	}
	trail_net(ip, port, n, 0);
	return (i64)n;
}

static i64 sock_read(struct sock *s, u64 uva, u64 n)
{
	u8 b[1472];
	i64 k = sock_is_udp(s) ? 0 : pace_wait();
	if (k)
		return k;
	if (pace_held() && !sock_is_udp(s))
		n = MIN(n, PACE_PIECE);
	while (!(k = sock_poll(s))) {
		int e = sleep_on(s, 0);
		if (e)
			return e;
	}
	if (k < 0)
		return k == E_PIPE ? 0 : k;
	u64 done = 0;
	do {
		u32 m = sock_take(s, b, (u32)MIN(n - done, sizeof b));
		if (copy_out(cur, uva + done, b, m))
			return E_FAULT;
		done += m;
		if (!m)
			break;
	} while (done < n && !sock_is_udp(s));
	pace_moved(done);
	u32 ip, port;
	sock_peer(s, &ip, &port);
	if (sock_is_udp(s) && port == 53 && ip == net.dns)
		trail_names(b, (u32)done);
	trail_net(ip, port, 0, done);
	return (i64)done;
}

static i64 sys_connect(u64 kind, u64 ip, u64 port, i64 ms)
{
	int e = 0;
	if (!(cur->rights & R_NET) && (!(cur->rights & R_HOME) || kind != NET_TCP || !net_home((u32)ip)))
		return E_PERM;
	if (kind > NET_UDP)
		return E_INVAL;
	if (!limits_host(cur, (u32)ip, (u32)port))
		return refused(R_NET, cur->off & OFF_NET ? "" : cur->host);
	u64 until = now_us() + (u64)MIN(MAX(ms, 1), 120000) * 1000;
	while (!net.ip && net.up && now_us() < until)  // The machine may have just started.
		if ((e = sleep_on(&net, until)))
			return e;
	struct file *f = file_new(F_SOCK);
	if (!f)
		return E_NOMEM;
	f->sock = sock_open(kind == NET_UDP, (u32)ip, (u32)port, &e);
	while (!e && !(e = sock_ready(f->sock)))
		if (now_us() >= until)
			e = E_TIMEOUT;
		else
			e = sleep_on(f->sock, until);
	e = e < 0 ? e : put_fd(f);
	if (e < 0)
		file_put(f);
	return e;
}

// The other direction: a machine of the home network calls this one.
static i64 sys_answer(u64 port, i64 ms)
{
	int e = 0;
	if (!(cur->rights & R_HOME) || cur->off & OFF_NET || cur->docs_only || cur->layer)
		return refused(R_HOME, "");
	u64 until = now_us() + (u64)MIN(MAX(ms, 1), 120000) * 1000;
	struct file *f = file_new(F_SOCK);
	if (!f)
		return E_NOMEM;
	f->sock = sock_wait((u32)MIN(port, 65536), &e);
	while (!e && !(e = sock_ready(f->sock)))
		if (now_us() >= until)
			e = E_TIMEOUT;
		else
			e = sleep_on(f->sock, until);
	e = e < 0 ? e : put_fd(f);
	if (e < 0)
		file_put(f);
	return e;
}

static i64 sys_random(u64 uva, u64 n)
{
	u8 b[256];
	if (n > sizeof b)
		return E_INVAL;
	int e = rng(b, (u32)n);
	return e ? e : copy_out(cur, uva, b, n);
}

static i64 sys_write(u64 fd, u64 uva, u64 n)
{
	struct file *f = get_fd(fd);
	if (!f)
		return E_BADF;
	if (f->type == F_FILE)
		return file_write(f, uva, n);
	if (f->type == F_PIPE_R)
		return E_BADF;
	if (f->type == F_SOCK)
		return sock_write(f->sock, uva, n);
	for (u64 done = 0; done < n;) {
		u8 b[256];
		u64 m = MIN(n - done, sizeof b);
		if (f->type == F_PIPE_W) {
			struct pipe *p = f->pipe;
			while (p->readers && p->head - p->tail == sizeof p->buf) {
				int e = sleep_on(p, 0);
				if (e)
					return e;
			}
			if (!p->readers)
				return E_PIPE;
			m = MIN(m, sizeof p->buf - (p->head - p->tail));
		}
		if (copy_in(cur, b, uva + done, m))
			return E_FAULT;
		for (u64 i = 0; i < m; i++) {
			if (f->type == F_PIPE_W)
				f->pipe->buf[f->pipe->head++ % sizeof f->pipe->buf] = b[i];
			else
				uart_putc((char)b[i]);
		}
		if (f->type == F_PIPE_W)
			wake(f->pipe);
		done += m;
	}
	return (i64)n;
}

static i64 sys_read(u64 fd, u64 uva, u64 n)
{
	struct file *f = get_fd(fd);
	if (!f)
		return E_BADF;
	if (f->type == F_FILE) {
		n = MIN(n, f->size - MIN(f->pos, f->size));
		if (copy_out(cur, uva, f->data + f->pos, n))
			return E_FAULT;
		f->pos += n;
		return (i64)n;
	}
	if (f->type == F_PIPE_W)
		return E_BADF;
	if (f->type == F_SOCK)
		return sock_read(f->sock, uva, n);
	struct pipe *p = f->pipe;
	u8 *buf = p ? p->buf : con;
	u32 *head = p ? &p->head : &con_head, *tail = p ? &p->tail : &con_tail;
	u32 size = p ? sizeof p->buf : sizeof con;
	while (*head == *tail) {
		if (p && !p->writers)
			return 0;
		int e = sleep_on(p ? (void *)p : con, 0);
		if (e)
			return e;
	}
	u64 done = 0;
	for (; done < n && *head != *tail; done++)
		if (copy_out(cur, uva + done, &buf[(*tail)++ % size], 1))
			return E_FAULT;
	if (p)
		wake(p);
	return (i64)done;
}

static i64 poll_now(struct file *f)
{
	if (f->type == F_CONSOLE)
		return con_head - con_tail;
	if (f->type == F_SOCK)
		return sock_poll(f->sock);
	if (f->type != F_PIPE_R)
		return (i64)(f->size - MIN(f->pos, f->size));
	if (f->pipe->head == f->pipe->tail && !f->pipe->writers)
		return E_PIPE;
	return f->pipe->head - f->pipe->tail;
}

// How many bytes can be read without waiting, or E_PIPE at the end of a pipe or
// a connection. Waits for some, but not longer than it is told to.
static i64 sys_poll(u64 fd, u64 ms)
{
	struct file *f = get_fd(fd);
	if (!f)
		return E_BADF;
	u64 until = now_us() + MIN(ms, 3600000) * 1000;
	for (;;) {
		i64 k = poll_now(f);
		if (k || f->type == F_FILE || f->type == F_PIPE_W || now_us() >= until)
			return k;
		int e = sleep_on(f->type == F_CONSOLE ? (void *)con : f->type == F_SOCK ? (void *)f->sock : f->pipe, until);
		if (e)
			return e;
	}
}

static i64 sys_pipe(u64 out)
{
	struct pipe *p = kmalloc(sizeof *p);
	struct file *r = file_new(F_PIPE_R), *w = file_new(F_PIPE_W);
	if (!p || !r || !w) {
		kfree(p), kfree(r), kfree(w);
		return E_NOMEM;
	}
	r->pipe = w->pipe = p;
	p->readers = p->writers = 1;
	int fd[2] = {put_fd(r), put_fd(w)};
	if (fd[0] >= 0 && fd[1] >= 0 && !copy_out(cur, out, fd, sizeof fd))
		return 0;
	for (int i = 0; i < 2; i++)
		if (fd[i] >= 0)
			cur->fd[fd[i]] = NULL;
	file_put(r);
	file_put(w);
	return E_AGAIN;
}

// The large language model is one service for the whole system, because its memory is
// enough for one. Whoever dials gets two pipes to it, and the kernel starts it when it
// is not there. Nothing else comes with the pipes, so the model still has no rights.
static struct file *knocks[8][2];
static int nknocks;

static int model_ghost;  // Did a ghost ask the model something?

// Without a model in this machine, one on another machine at home may answer (user/home.c). It tells
// here how large that is. The question leaves the machine then, so a ghost and a program that is kept
// from the network get no line.
static u32 model_away;
static int away(void) { return !model_mb && model_away && !cur->ghost && !(cur->off & OFF_NET) && !cur->host[0]; }

static void model_start(void)
{
	if (model_mb)
		proc_spawn("/programs/model", "model", 6, (struct file *[3]){NULL, NULL, NULL}, 0, "/", NULL, 0, 0);
	else
		proc_spawn("/programs/home", "home\0think", 11, (struct file *[3]){NULL, NULL, NULL}, 0, "/", NULL, 0, 0);
}

// What a ghost talked about is in the memory of the model. So the model stops, its memory is wiped,
// and it starts again with the next question, or at once if one waits.
void model_forget(void)
{
	if (!model_ghost)
		return;
	model_ghost = 0;
	for (int i = 0; i < NPROC; i++) {
		struct proc *p = &procs[i];
		if (p->state == PROC_FREE || p->state == PROC_ZOMBIE || p->team || strcmp(p->name, "model"))
			continue;
		ghost_mark(p);
		proc_stop(p);
	}
	if (nknocks)
		model_start();
}

static i64 sys_dial(u64 out)
{
	if (!model_mb && !away())
		return E_NOENT;
	if (nknocks == 8)
		return E_AGAIN;
	struct pipe *up = kmalloc(sizeof *up), *down = kmalloc(sizeof *down);
	struct file *f[4] = {file_new(F_PIPE_W), file_new(F_PIPE_R), file_new(F_PIPE_R), file_new(F_PIPE_W)};
	int fd[2] = {E_NOMEM, E_NOMEM}, alive = 0;
	if (up && down && f[0] && f[1] && f[2] && f[3]) {
		memset(up, 0, sizeof *up), memset(down, 0, sizeof *down);
		f[0]->pipe = f[2]->pipe = up, f[1]->pipe = f[3]->pipe = down;
		up->readers = up->writers = down->readers = down->writers = 1;
		fd[0] = put_fd(f[0]), fd[1] = put_fd(f[1]);
		if (fd[0] >= 0 && fd[1] >= 0 && !copy_out(cur, out, fd, sizeof fd)) {
			knocks[nknocks][0] = f[2], knocks[nknocks++][1] = f[3];
			for (int i = 0; model_mb && i < NPROC; i++)  // At home each line has a program of its own.
				alive |= procs[i].state != PROC_FREE && procs[i].state != PROC_ZOMBIE && !procs[i].killed && !strcmp(procs[i].name, "model");
			if (!alive)
				model_start();
			model_ghost |= cur->ghost;
			wake(knocks);
			return 0;
		}
		for (int i = 0; i < 2; i++)
			if (fd[i] >= 0)
				cur->fd[fd[i]] = NULL;
		for (int i = 0; i < 4; i++)
			file_put(f[i]);
		return E_AGAIN;
	}
	kfree(up), kfree(down);
	for (int i = 0; i < 4; i++)
		kfree(f[i]);
	return E_NOMEM;
}

static i64 sys_serve(u64 out, u64 ms)
{
	int far = !model_mb && cur->rights & R_HOME;
	if (!far && strcmp(cur->name, "model"))
		return E_PERM;
	if (far && !out) {
		model_away = (u32)ms;
		return 0;
	}
	u64 until = now_us() + MIN(ms, 3600000) * 1000;
	while (!nknocks) {
		if (now_us() >= until)
			return E_TIMEOUT;
		int e = sleep_on(knocks, until);
		if (e && e != E_TIMEOUT)
			return e;
	}
	struct file *r = knocks[0][0], *w = knocks[0][1];
	memmove(knocks, knocks + 1, sizeof knocks - sizeof *knocks);
	nknocks--;
	int fd[2] = {put_fd(r), put_fd(w)};
	if (fd[0] >= 0 && fd[1] >= 0 && !copy_out(cur, out, fd, sizeof fd))
		return 0;
	for (int i = 0; i < 2; i++)
		if (fd[i] >= 0)
			cur->fd[fd[i]] = NULL;
	file_put(r), file_put(w);
	return E_AGAIN;
}

static i64 sys_spawn(u64 upath, u64 uargs, u64 len, u64 ufds, u64 flags)
{
	char path[PATH_MAX], args[1024];
	int fds[3], e = full_path(upath, path);
	struct file *f[3];
	if (e)
		return e;
	if (!len || len > sizeof args)
		return E_INVAL;
	if (copy_in(cur, args, uargs, len) || copy_in(cur, fds, ufds, sizeof fds))
		return E_FAULT;
	args[len - 1] = 0;
	for (int i = 0; i < 3; i++)
		f[i] = fds[i] < 0 ? NULL : get_fd((u64)fds[i]);
	if (!in_programs(path) && !may(cur, path, 0))
		return refused(R_READ, path);
	// A writable file would be written through whatever its path is, so a child that may
	// change files only in the documents gets none of those.
	int docs = !!(flags & SPAWN_DOCS) || cur->docs_only, layer = (int)(flags >> 8 & 0xFF);
	if (layer && (cur->layer || !layer_mine(layer)))
		return E_PERM;
	layer = layer ? layer : cur->layer;  // There is no way out of a layer.
	int ghost = !!(flags & SPAWN_GHOST) && !cur->ghost;  // What a ghost starts is in the same one anyway.
	if (ghost && (layer || !(cur->rights & R_LAUNCH)))
		return E_PERM;
	for (int i = 0; (layer || ghost) && i < 3; i++)
		if (f[i] && f[i]->type == F_FILE && f[i]->flags & O_WRITE && (ghost || f[i]->layer != layer))
			return refused(R_WRITE, path);
	for (int i = 0; docs && i < 3; i++)
		if (f[i] && f[i]->type == F_FILE && f[i]->flags & O_WRITE)
			return refused(R_WRITE, path);
	// The first argument may be a file that the program is opened with.
	char grant[PATH_MAX];
	u64 first = strlen(args) + 1;
	int file = first < len && args[first] && strlen(args + first) < PATH_MAX && !clean_path(args + first, grant);
	if (ghost && (layer = layer_ghost()) < 0)
		return layer;
	int pid = proc_spawn(path, args, (int)len, f, flags & SPAWN_DETACH ? 0 : cur->pid, cur->cwd, file ? grant : NULL, docs, layer);
	if (ghost && pid < 0)
		layer_done(layer);
	return pid;
}

static i64 sys_mem(u64 len)
{
	len = ROUND_UP(len, PAGE);
	if (cur->team)
		return E_PERM;  // Only the process itself has a heap.
	if (len <= MEM_MAX && len > mem_free())
		event_here(EVT_NOMEM, 0, (i64)len, "");
	if (!len || len > MEM_MAX || len > mem_free())
		return E_NOMEM;
	if (charge(cur, len / PAGE))
		return E_NOMEM;
	u64 va = cur->brk;
	for (u64 o = 0; o < len; o += PAGE) {
		void *pg = page_alloc(0);
		if (!pg || map_page(cur->l1, va + o, v2p(pg), MAP_W)) {
			if (pg)
				page_free(pg);
			for (u64 b = 0; b < o; b += PAGE)
				page_free(p2v(*walk(cur->l1, va + b, 0) & 0x0000FFFFFFFFF000ull));
			unmap_range(cur->l1, va, o);
			uncharge(cur, len / PAGE);
			return E_NOMEM;
		}
	}
	asm volatile("dsb ishst" : : : "memory");  // The new pages can be found from here on.
	cur->brk += len;
	return (i64)va;
}

static i64 list(const char *path, int i, struct sz_stat *st)
{
	if (in_programs(path)) {
		if (path[9])
			return E_NOTDIR;
		for (const struct program *g = programs; g->name; g++)
			if (!i--) {
				*st = (struct sz_stat){.kind = KIND_FILE, .size = (u64)(g->end - g->start), .rights = rights_of(g)};
				strlcpy(st->name, g->name, NAME_MAX);
				return 0;
			}
		struct sz_install in;
		if (install_get(i, &in))
			return E_NOENT;
		*st = (struct sz_stat){.kind = KIND_FILE, .size = in.size, .rights = in.rights};
		strlcpy(st->name, in.name, NAME_MAX);
		return 0;
	}
	int k = fs_kind(path);
	if (k != KIND_DIR)
		return k ? E_NOTDIR : E_NOENT;
	if (!strcmp(path, "/") && !i--) {
		*st = (struct sz_stat){.kind = KIND_DIR, .name = "programs"};
		return 0;
	}
	return fs_list(path, i, st);
}

static i64 stat(const char *path, struct sz_stat *st)
{
	if (!in_programs(path))
		return fs_stat(path, st);
	const struct program *g = program_find(path);
	const struct sz_install *in = g ? NULL : install_find(path);
	if (in) {
		*st = (struct sz_stat){.kind = KIND_FILE, .size = in->size, .rights = in->rights};
		strlcpy(st->name, in->name, NAME_MAX);
		return 0;
	}
	if (path[9] && !g)
		return E_NOENT;
	*st = (struct sz_stat){.kind = g ? KIND_FILE : KIND_DIR, .size = g ? (u64)(g->end - g->start) : 0,
			       .rights = g ? rights_of(g) : 0};
	strlcpy(st->name, g ? g->name : "programs", NAME_MAX);
	return 0;
}

// A change that worked is noted. In a layer nothing has changed yet.
static i64 changed(u32 kind, const char *path, i64 e)
{
	if (!e && !cur->layer)
		trail_note(kind, path);
	return e;
}

static i64 sys_file(int nr, u64 a, u64 b, u64 c)
{
	char path[PATH_MAX], to[PATH_MAX];
	struct sz_stat st;
	struct sz_version v[32];
	i64 e = full_path(a, path);
	if (e)
		return e;
	int look = nr == SYS_STAT || nr == SYS_LIST || nr == SYS_CHDIR, write = !look && nr != SYS_HISTORY;
	if (in_programs(path) ? !look : !may(cur, path, write))
		return refused(write ? R_WRITE : R_READ, path);
	switch (nr) {
	case SYS_STAT:
		e = stat(path, &st);
		return e ? e : copy_out(cur, b, &st, sizeof st);
	case SYS_LIST:
		e = list(path, (int)b, &st);
		return e ? e : copy_out(cur, c, &st, sizeof st);
	case SYS_MKDIR:
		return changed(TRAIL_WRITE, path, fs_mkdir(path));
	case SYS_REMOVE:
		return changed(TRAIL_REMOVE, path, fs_remove(path));
	case SYS_RENAME:
		e = full_path(b, to);
		return e ? e : in_programs(to) || !may(cur, to, 1) ? refused(R_WRITE, to) : changed(TRAIL_MOVE, to, changed(TRAIL_REMOVE, path, fs_rename(path, to)));
	case SYS_HISTORY:
		e = fs_history(path, v, (int)MIN(c, 32));
		return e < 0 ? e : copy_out(cur, b, v, (u64)e * sizeof *v) ? E_FAULT : e;
	case SYS_RESTORE:
		return changed(TRAIL_WRITE, path, fs_restore(path, b));
	case SYS_CHDIR:
		e = stat(path, &st);
		if (e)
			return e;
		if (st.kind != KIND_DIR)
			return E_NOTDIR;
		strlcpy(cur->cwd, path, PATH_MAX);
		return 0;
	}
	return E_NOSYS;
}

static i64 sys_procs(u64 out, u64 max)
{
	u64 n = 0;
	for (int i = 0; i < NPROC && n < max; i++) {
		struct proc *p = &procs[i];
		if (p->state == PROC_FREE || p->team || !(cur->rights & R_PROCS || p == cur || p->parent == cur->pid))
			continue;
		struct sz_proc s = {p->pid, p->parent, (u32)p->state, p->pages, p->cpu_us, p->rights, p->limit, {0}};
		for (int k = 0; k < NPROC && p->threads; k++)
			if (procs[k].state != PROC_FREE && procs[k].team == p)
				s.cpu_us += procs[k].cpu_us;
		strlcpy(s.name, p->name, sizeof s.name);
		if (copy_out(cur, out + n++ * sizeof s, &s, sizeof s))
			return E_FAULT;
	}
	return (i64)n;
}

// Copies the events, newest first, as many as the program has room for.
// Sets the rule from n lines, or with out copies the one that is there. Anybody who may
// see the programs may read it.
static i64 sys_moment(int what, u64 uname, int index, u64 out)
{
	struct sz_moment m;
	char name[sizeof m.name];
	if (!(cur->rights & R_LAUNCH))
		return refused(R_LAUNCH, "");
	if (cur->layer)
		return E_PERM;  // What is done in a layer leaves the disk alone.
	if (what != MOMENT_LIST && cur->docs_only)
		return E_PERM;  // A moment has the settings as well.
	if (what == MOMENT_LIST) {
		int e = fs_moment(index, &m);
		return e ? e : copy_out(cur, out, &m, sizeof m);
	}
	int e = copy_str(cur, name, uname, sizeof name);
	if (e)
		return e;
	for (const char *p = name; *p; p++)
		if ((u8)*p < ' ')
			return E_INVAL;
	if (what == MOMENT_INTO) {
		if (!layer_mine(index))
			return E_INVAL;
		fs_layer = index;
		e = fs_moment_into(name);
		fs_layer = 0;
		return e;
	}
	return what == MOMENT_HOLD ? fs_hold(name) : what == MOMENT_FREE ? fs_free(name) : E_INVAL;
}

static i64 sys_layer(int what, int layer, int index, u64 out)
{
	struct sz_change c;
	if (!(cur->rights & (R_LAUNCH | R_WRITE)))
		return refused(R_LAUNCH, "");
	if (cur->layer && !layer_mine(cur->layer))
		return E_PERM;  // Who was put into a layer does not come out, and makes no other one.
	if (what == LAYER_NEW)
		return cur->layer ? E_PERM : layer_new();
	if (!layer_mine(layer))
		return E_INVAL;
	if (what == LAYER_ENTER || what == LAYER_LEAVE)
		return cur->layer = what == LAYER_ENTER ? layer : 0, 0;
	if (cur->layer)
		return E_AGAIN;
	if (what == LAYER_LIST) {
		int e = fs_layer_change(layer, index, &c);
		return e ? e : copy_out(cur, out, &c, sizeof c);
	}
	if (what == LAYER_DROP)
		return layer_end(layer, 0);
	if (what != LAYER_KEEP)
		return E_INVAL;
	int n = 0;  // The changes are gone from the layer once they are on the disk, so they are listed before.
	while (!fs_layer_change(layer, n, &c))
		n++;
	struct sz_change *all = n ? kmalloc((u64)n * sizeof *all) : NULL;
	for (int i = 0; all && i < n; i++)
		fs_layer_change(layer, i, &all[i]);
	i64 e = layer_end(layer, 1);
	for (int i = 0; all && !e && i < n; i++)
		trail_note(all[i].after == KIND_NONE ? TRAIL_REMOVE : TRAIL_WRITE, all[i].path);
	kfree(all);
	return e;
}

static i64 sys_part(u64 in)
{
	static struct sz_part p;  // Too large for the stack. One processor at a time is in the kernel.
	if (!(cur->rights & R_RULE))
		return refused(R_RULE, "");
	return copy_in(cur, &p, in, sizeof p) ? E_FAULT : rule_part(&p);
}
static i64 sys_rule(u64 in, u64 n, u64 out)
{
	struct sz_rule r[RULE_LINES];
	if (out)
		return cur->rights & R_PROCS ? copy_out(cur, out, rule_now(), sizeof(struct sz_rules)) : E_PERM;
	if (!(cur->rights & R_RULE))
		return refused(R_RULE, "");
	if (n > RULE_LINES)
		return E_INVAL;
	if (copy_in(cur, r, in, n * sizeof *r))
		return E_FAULT;
	return rule_set(r, n);
}

static i64 sys_events(u64 out, u64 max)
{
	struct sz_record r;
	u64 before = ~0ull;
	if (!(cur->rights & R_PROCS))
		return E_PERM;
	if (max > EVENTS_MAX)
		return E_INVAL;
	u64 n = 0;
	for (; n < max && event_next(&before, &r); n++)
		if (copy_out(cur, out + n * sizeof r, &r, sizeof r))
			return E_FAULT;
	return (i64)n;
}

static i64 sys_limit(int what, u64 at, int index)
{
	struct sz_limit l;
	if (what == LIMIT_LIST) {
		int e = limits_get(index, &l);
		return e ? e : copy_out(cur, at, &l, sizeof l);
	}
	// The looks of the assistant run with SPAWN_DOCS, so none of them can do this.
	if (!(cur->rights & R_LIMIT) || cur->docs_only || cur->layer)
		return refused(R_LIMIT, "");
	if (what != LIMIT_SET)
		return E_INVAL;
	return copy_in(cur, &l, at, sizeof l) ? E_FAULT : limits_set(&l);
}

// A whole kernel. The looks and steps of the assistant run with SPAWN_DOCS, so they cannot do this.
static i64 sys_next(int what, u64 at)
{
	struct sz_next n;
	char path[PATH_MAX];
	int e;
	if (what == NEXT_LOOK) {
		next_now(&n);
		return copy_out(cur, at, &n, sizeof n);
	}
	if (!(cur->rights & R_RULE) || cur->docs_only || cur->layer || cur->ghost)
		return refused(R_RULE, "");
	if (what == NEXT_DROP)
		return next_drop();
	if (what != NEXT_START)
		return E_INVAL;
	if ((e = full_path(at, path)))
		return e;
	return may(cur, path, 0) ? next_start(path) : refused(R_READ, path);
}

// Words are as long as a line. A wrong one costs the time that a right one costs.
static i64 sys_lock(int what, u64 a, u64 b, u64 c)
{
	static int asked;
	char word[128] = "", next[128] = "";
	int e = 0, state = fs_locked();
	if (what == DISK_LOOK) {
		int all = state | fs_hint(-1);
		if (is_desk(cur))
			all |= asked * DISK_ASKED, asked = 0;
		return all;
	}
	if (!(cur->rights & R_LOCK) || cur->docs_only || cur->layer)
		return refused(R_LOCK, "");
	if (what == DISK_ASK) {
		if (a < ASK_SCREEN || a > ASK_FREE)
			return E_INVAL;
		if (a == ASK_LOCK ? state != LOCK_NONE : state != LOCK_OPEN)
			return a == ASK_LOCK ? E_EXIST : E_NOENT;
		asked = (int)a;
		return 0;
	}
	if (what != DISK_OPEN && !is_desk(cur))
		return refused(R_LOCK, "");
	if (what == DISK_HINT)
		return fs_hint((int)a & (DISK_TR | DISK_US | DISK_DARK));
	if (copy_str(cur, word, a, sizeof word) || ((what == DISK_LOCK || what == DISK_WORD) && copy_str(cur, next, b, sizeof next)))
		return E_INVAL;
	if (what == DISK_OPEN) {
		if (!(e = fs_unlock(word)))
			disk_ready();
	} else if (what == DISK_LOCK) {
		if (!(e = fs_lock(word, next)))
			e = fs_hint((int)c & (DISK_TR | DISK_US | DISK_DARK));
	} else if (what == DISK_WORD) {
		e = fs_lock_word(word, next);
	} else if (what == DISK_FREE) {
		e = fs_lock_off(word);
	} else {
		e = what == DISK_CHECK ? fs_check(word) : E_INVAL;
	}
	memset(word, 0, sizeof word), memset(next, 0, sizeof next);
	asm volatile("" : : "r"(word), "r"(next) : "memory");
	return MIN(e, 0);
}

static i64 sys_install(int what, u64 upath, u64 at, int index)
{
	struct sz_install in;
	char path[PATH_MAX];
	int e;
	if (what == INSTALL_LIST) {
		e = install_get(index, &in);
		return e ? e : copy_out(cur, at, &in, sizeof in);
	}
	if (!(cur->rights & R_LIMIT) || cur->docs_only || cur->layer)
		return refused(R_LIMIT, "");
	if ((e = full_path(upath, path)))
		return e;
	if (what == INSTALL_DROP) {
		const struct sz_install *old = install_find(path);  // As /programs/NAME.
		return old ? install_drop(old->name) : E_NOENT;
	}
	if (!may(cur, path, 0))
		return refused(R_READ, path);
	if (what == INSTALL_LOOK) {
		e = install_look(path, &in);
		return e ? e : copy_out(cur, at, &in, sizeof in);
	}
	if (what != INSTALL_ADD)
		return E_INVAL;
	return copy_in(cur, &in, at, sizeof in) ? E_FAULT : install_add(path, &in);
}

static i64 sys_cause(u64 utext)
{
	char text[sizeof ((struct sz_trace *)0)->why * 4];
	if (!(cur->rights & R_LAUNCH))
		return refused(R_LAUNCH, "");  // Else a small program could give itself a sentence.
	int e = copy_str(cur, text, utext, sizeof text);
	if (e)
		return e;
	if (!cur->ghost)
		cur->cause = trail_cause(text);
	return 0;
}

static i64 sys_trail(u64 out, u64 max)
{
	struct sz_trace t;
	u64 before = ~0ull, n = 0;
	if (!(cur->rights & R_PROCS))
		return refused(R_PROCS, "");
	if (!max)
		return trail_clear(), 0;
	for (; n < max && trail_next(&before, &t); n++)
		if (copy_out(cur, out + n * sizeof t, &t, sizeof t))
			return E_FAULT;
	return (i64)n;
}

static i64 sys_info(u64 out)
{
	struct sz_info s = {mem_total(), mem_free(), fs_total(), fs_used(), now_us(), idle_time(), 0,
			    (u32)fb_w, (u32)fb_h, disk_sectors != 0, (u32)ncpus, model_mb, 0, away() ? model_away : 0};
	u64 can;
	asm volatile("mrs %0, id_aa64isar0_el1" : "=r"(can));
	s.cpu = ((can >> 4 & 15) >= 2 ? CPU_AES : 0) | (can >> 44 & 15 ? CPU_DOT : 0);
	for (int i = 0; i < NPROC; i++)
		s.procs += procs[i].state != PROC_FREE;
	return copy_out(cur, out, &s, sizeof s);
}

void clip_forget(int layer)
{
	if (!clips[layer].b)
		return;
	memset(clips[layer].b, 0, clips[layer].len);
	kfree(clips[layer].b);
	clips[layer].b = NULL, clips[layer].len = 0;
}

static i64 sys_clip(int set, u64 uva, u64 n)
{
	int own = cur->ghost ? cur->layer : 0;
	if (!(cur->rights & R_CLIP) || cur->off & OFF_CLIP)
		return E_PERM;
	if (!set) {  // A ghost may paste what was copied outside, but not the other way round.
		own = clips[own].b ? own : 0;
		n = MIN(n, clips[own].len);
		return copy_out(cur, uva, clips[own].b, n) ? E_FAULT : (i64)n;
	}
	if (n > 1 << 20)
		return E_NOSPC;
	u8 *b = kmalloc(n + 1);
	if (!b)
		return E_NOMEM;
	if (copy_in(cur, b, uva, n)) {
		kfree(b);
		return E_FAULT;
	}
	clip_forget(own);
	clips[own].b = b, clips[own].len = n;
	return 0;
}

static i64 sys_wait(int pid, i64 ms)
{
	u64 until = ms > 0 ? now_us() + (u64)ms * 1000 : 0;
	for (;;) {
		int r = proc_wait(pid);
		if (r != E_AGAIN || !ms || (until && now_us() >= until))
			return r;
		int e = sleep_on(cur, until);
		if (e)
			return e;
	}
}

static i64 call(int nr, u64 a, u64 b, u64 c, u64 d, u64 e)
{
	struct sz_time t;
	fs_layer = cur->layer;
	switch (nr) {
	case SYS_EXIT:
		if (a & 0xFF && !cur->docs_only)  // A look of the assistant that finds nothing is no trouble.
			event_here(EVT_EXIT, 0, (i64)(a & 0xFF), "");
		proc_exit((int)a & 0xFF);
	case SYS_WRITE: return sys_write(a, b, c);
	case SYS_READ: return sys_read(a, b, c);
	case SYS_OPEN: return sys_open(a, (u32)b);
	case SYS_CLOSE: {
		struct file *f = get_fd(a);
		if (!f)
			return E_BADF;
		cur->fd[a] = NULL;
		return file_put(f);
	}
	case SYS_SPAWN: return sys_spawn(a, b, c, d, e);
	case SYS_WAIT: return sys_wait((int)a, (i64)b);
	case SYS_KILL: return proc_kill((int)a);
	case SYS_SLEEP: return a ? sleep_on(&t, now_us() + a * 1000) : (this_cpu()->resched = 1, 0);
	case SYS_TIME:
		t = (struct sz_time){now_unix(), now_us()};
		return copy_out(cur, a, &t, sizeof t);
	case SYS_PIPE: return sys_pipe(a);
	case SYS_MEM: return sys_mem(a);
	case SYS_PROCS: return sys_procs(a, b);
	case SYS_INFO: return sys_info(a);
	case SYS_CWD: return copy_out(cur, a, cur->cwd, MIN(b, strlen(cur->cwd) + 1));
	case SYS_POWER:
		if (!(cur->rights & R_POWER))
			return refused(R_POWER, "");
		next_off();
		kprintf("Sense is going down.\n");
		power((int)a);
		return 0;
	case SYS_CLIP_SET: return sys_clip(1, a, b);
	case SYS_CLIP_GET: return sys_clip(0, a, b);
	case SYS_POLL: return sys_poll(a, b);
	case SYS_CONNECT: return sys_connect(a, b, c, (i64)d);
	case SYS_ANSWER: return sys_answer(a, (i64)b);
	case SYS_SOUND: return sys_sound((int)a, b, c);
	case SYS_NET: return copy_out(cur, a, &net, sizeof net);
	case SYS_RANDOM: return sys_random(a, b);
	case SYS_SHARED: return sys_shared(a);
	case SYS_THREAD: return sys_thread(a, b, c);
	case SYS_HOLD: return sys_hold(a, (u32)b, c);
	case SYS_RELEASE: return sys_release(a);
	case SYS_DIAL: return sys_dial(a);
	case SYS_SERVE: return sys_serve(a, b);
	case SYS_EVENTS: return sys_events(a, b);
	case SYS_LIMIT: return sys_limit((int)a, b, (int)c);
	case SYS_NEXT: return sys_next((int)a, b);
	case SYS_LOCK: return sys_lock((int)a, b, c, d);
	case SYS_INSTALL: return sys_install((int)a, b, c, (int)d);
	case SYS_CAUSE: return sys_cause(a);
	case SYS_TRAIL: return sys_trail(a, b);
	case SYS_RULE: return sys_rule(a, b, c);
	case SYS_PART: return sys_part(a);
	case SYS_MOMENT: return sys_moment((int)a, b, (int)c, d);
	case SYS_LAYER: return sys_layer((int)a, (int)b, (int)c, d);
	}
	if ((nr >= SYS_WIN_CREATE && nr <= SYS_DESK_INPUT) || nr == SYS_WIN_ABOUT)
		return sys_win(nr, a, b, c, d);
	return sys_file(nr, a, b, c);
}

void sys_dispatch(struct frame *f)
{
	f->x[0] = (u64)call((int)f->x[8], f->x[0], f->x[1], f->x[2], f->x[3], f->x[4]);
}
