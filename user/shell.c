// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The shell. It reads one line at a time and runs programs, joined by "|" and
// sent to files by ">" and ">>".
#include "sense.h"

#define LINE 512
static char hist[32][LINE], ahead[256];
static int nhist, nahead;

static int next_byte(void)
{
	if (!nahead) {
		i64 n = read(0, ahead, sizeof ahead);
		if (n <= 0)
			exit(0);
		nahead = (int)n;
	}
	int c = (u8)ahead[0];
	memmove(ahead, ahead + 1, (u64)--nahead);
	return c;
}

static int trial;  // The layer over the files in which everything happens, or 0.

static void prompt(void)
{
	char d[PATH_MAX];
	SYS(SYS_CWD, d, sizeof d);
	print("%s\033[36m%s\033[0m > ", trial ? L("\033[33mdeneme\033[0m ") : "", d);
}

static void redraw(const char *s)
{
	print("\r\033[K");
	prompt();
	print("%s", s);
}

static void read_line(char *s)
{
	int n = 0, h = nhist;
	s[0] = 0;
	prompt();
	for (;;) {
		int c = next_byte();
		if (c == '\r' || c == '\n') {
			print("\n");
			return;
		} else if (c == 3) {
			print("^C\n");
			s[n = 0] = 0;
			prompt();
		} else if (c == 12) {
			print("\033[2J\033[H");
			redraw(s);
		} else if (c == 127 || c == 8) {
			n = utf8_back(s, n);
			s[n] = 0;
			redraw(s);
		} else if (c == 27) {
			if (next_byte() != '[')
				continue;
			c = next_byte();
			if (c == 'A' && h > 0 && nhist - h < 31)
				h--;
			else if (c == 'B' && h < nhist)
				h++;
			else
				continue;
			strlcpy(s, h == nhist ? "" : hist[h % 32], LINE);
			n = (int)strlen(s);
			redraw(s);
		} else if (c >= 32 && n + 1 < LINE) {
			s[n++] = (char)c, s[n] = 0;
			write(1, &s[n - 1], 1);
		}
	}
}

// Cuts a line into words. Quotes keep spaces, and the signs | > >> stand alone.
static int split(char *s, char *store, char **w, int max)
{
	int n = 0;
	while (*s) {
		while (*s == ' ')
			s++;
		if (!*s || n == max - 1)
			break;
		w[n++] = store;
		if (*s == '|' || *s == '>') {
			*store++ = 1;  // Marks a sign, so that a quoted "|" stays a word.
			*store++ = *s++;
			if (store[-1] == '>' && *s == '>')
				*store++ = *s++;
		} else {
			char q = 0;
			for (; *s && (q || (*s != ' ' && *s != '|' && *s != '>')); s++) {
				if (q ? *s == q : *s == '"' || *s == '\'')
					q = q ? 0 : *s;
				else
					*store++ = *s;
			}
		}
		*store++ = 0;
	}
	w[n] = NULL;
	return n;
}

// How many letters are different: one that is missing, too many, wrong, or two in the wrong order.
static int apart(const char *a, const char *b)
{
	static int d[34][34];
	int n = (int)strlen(a), m = (int)strlen(b);
	if (n > 32 || m > 32)
		return 99;
	for (int i = 0; i <= n; i++)
		for (int j = 0; j <= m; j++) {
			if (!i || !j) {
				d[i][j] = i + j;
				continue;
			}
			int same = a[i - 1] == b[j - 1], k = MIN(MIN(d[i - 1][j], d[i][j - 1]) + 1, d[i - 1][j - 1] + !same);
			if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1])
				k = MIN(k, d[i - 2][j - 2] + 1);
			d[i][j] = k;
		}
	return d[n][m];
}

// The name in a folder that is most like this one, or false when none is like it.
static int nearest(const char *dir, const char *name, char *out)
{
	struct sz_stat st;
	int best = strlen(name) < 5 ? 2 : 3, found = 0;  // Fewer than this many letters apart.
	for (int i = 0; SYS(SYS_LIST, dir, i, &st) >= 0; i++) {
		int k = apart(name, st.name);
		if (k < best)
			best = k, found = 1, strlcpy(out, st.name, NAME_MAX);
	}
	return found;
}

// A command could not find a file. Says what was probably meant, or how to look for it.
static void guide(char **w)
{
	static const char *const FILES[] = {"cat", "cp", "mv", "rm", "ls", "cd", "grep", "history", "editor", "paint"};
	int one = 0, first = !strcmp(w[0], "grep") ? 2 : 1;
	for (int i = 0; i < LEN(FILES); i++)
		one |= !strcmp(w[0], FILES[i]);
	for (int i = 1; one && w[i] && i <= first; i++) {
		char dir[PATH_MAX], name[NAME_MAX], like[PATH_MAX], line[LINE] = "";
		struct sz_stat st;
		if (i < first || strlen(w[i]) >= NAME_MAX || stat(w[i], &st) >= 0)
			continue;
		const char *last = w[i];
		for (const char *p = w[i]; *p; p++)
			if (*p == '/')
				last = p + 1;
		strlcpy(dir, w[i], MIN((u64)(last - w[i]) + 1, sizeof dir));
		fmt(like, sizeof like, "/documents/%s", last);
		if (last != w[i] || stat(like, &st) < 0) {
			char here[PATH_MAX];
			SYS(SYS_CWD, here, sizeof here);
			if (nearest(dir[0] ? dir : here, last, name))
				fmt(like, sizeof like, "%s%s", dir, name);
			else if (last == w[i] && nearest("/documents", last, name))
				fmt(like, sizeof like, "/documents/%s", name);
			else {
				eprint(L("Dosyayı aramak için: find %s\n"), last);
				return;
			}
		}
		for (int k = 0, n = 0; w[k] && n < LINE - 1; k++)
			n += fmt(line + n, sizeof line - (u64)n, "%s%s", k ? " " : "", k == i ? like : w[k]);
		eprint(L("Bunu mu demek istedin: %s\n"), line);
	}
}

static int run_one(char **w, int in, int out)
{
	char path[PATH_MAX];
	if (strchr(w[0], '/'))
		strlcpy(path, w[0], sizeof path);
	else
		fmt(path, sizeof path, "/programs/%s", w[0]);
	int p = spawn(path, (const char *const *)w, (int[]){in, out, 2}, 0);
	struct sz_info si;
	// A slip in a command is seen without the model. Words that follow make it a sentence.
	char like[NAME_MAX];
	int plain = !w[1] || strchr(w[1], '/') || strchr(w[1], '.');
	if (p == E_NOENT && !strchr(w[0], '/') && plain && nearest("/programs", w[0], like)) {
		char line[LINE];
		int n = fmt(line, sizeof line, "%s", like);
		for (int i = 1; w[i] && n < LINE - 1; i++)
			n += fmt(line + n, sizeof line - (u64)n, " %s", w[i]);
		eprint(L("%s: böyle bir komut yok. Komutları görmek için: help\n"), w[0]);
		eprint(L("Bunu mu demek istedin: %s\n"), line);
		return p;
	}
	if (p == E_NOENT && in < 0 && out == 1 && SYS(SYS_INFO, &si) >= 0 && si.model_mb) {
		// Not a command, so perhaps a question, a wish or a slip. The assistant reads it.
		const char *v[40] = {"tell", "--shell"};
		int n = 2;
		for (int i = 0; w[i] && n < 39; i++)
			v[n++] = w[i];
		v[n] = NULL;
		return spawn("/programs/tell", v, (int[]){-1, 1, 2}, 0);
	}
	if (p == E_NOENT)
		eprint(L("%s: böyle bir komut yok. Komutları görmek için: help\n"), w[0]);
	else if (p < 0)
		eprint("%s: %s\n", w[0], error_text(p));
	return p;
}

// "try" begins a trial, in which nothing reaches the disk. "keep" writes all of it at once, "drop" forgets it.
static void try_out(const char *what)
{
	int e = 0;
	if (*what == 't' && !trial) {
		int l = (int)SYS(SYS_LAYER, LAYER_NEW);
		if (l < 0 || (e = (int)SYS(SYS_LAYER, LAYER_ENTER, l)) < 0)
			eprint("try: %s\n", error_text(l < 0 ? l : e));
		else
			trial = l, print("%s", L("Bundan sonrası deneme: dosyalar değişmiş görünür, diske yazılmaz. try neyin değiştiğini gösterir, keep hepsini yazar, drop hepsini unutur.\n"));
		return;
	}
	SYS(SYS_LAYER, LAYER_LEAVE, trial);
	if (*what == 'd') {
		SYS(SYS_LAYER, LAYER_DROP, trial), trial = 0;
		print("%s", L("Hiçbiri olmadı.\n"));
		return;
	}
	int n = layer_print(trial);
	if (*what == 'k' && !(e = (int)SYS(SYS_LAYER, LAYER_KEEP, trial))) {
		trial = 0;
		print(L("%d değişiklik bir kerede yazıldı.\n"), n);
		return;
	}
	if (e)
		eprint("%s: %s\n", L("Hiçbir şey yazılmadı"), error_text(e));
	SYS(SYS_LAYER, LAYER_ENTER, trial);
}

static void run(char *line)
{
	char store[LINE * 2], *w[34];
	int n = split(line, store, w, LEN(w)), pids[8], np = 0, in = -1, start = 0;
	if (!n)
		return;
	if (!strcmp(w[0], "cd")) {
		int e = (int)SYS(SYS_CHDIR, n > 1 ? w[1] : "/");
		if (e < 0)
			eprint("cd: %s\n", error_text(e)), guide(w);
		return;
	}
	if (!strcmp(w[0], "exit"))
		exit(0);
	if ((n == 1 && !strcmp(w[0], "try")) || (trial && n == 1 && (!strcmp(w[0], "keep") || !strcmp(w[0], "drop")))) {
		try_out(w[0]);
		return;
	}
	if (!strcmp(w[0], "clear")) {
		print("\033[2J\033[H");
		return;
	}
	// This command asks something, so it gets what is typed, a line at a time. The others get none.
	int ask[2] = {-1, -1}, typed = 0;
	char answer[64];
	if (n > 1 && !strcmp(w[0], "home") && !strcmp(w[1], "add") && !SYS(SYS_PIPE, ask))
		in = ask[0];
	for (int i = 0; i <= n && np < 8; i++) {
		int sign = i < n && w[i][0] == 1, to_file = sign && w[i][1] == '>';
		if (i < n && !sign)
			continue;
		int out = 1, pipe[2] = {-1, -1}, end = i;
		if (i == start) {
			eprint(L("komut eksik\n"));
			break;
		}
		if (to_file) {
			if (i + 1 >= n || w[i + 1][0] == 1) {
				eprint(L("dosya adı eksik\n"));
				break;
			}
			out = open(w[i + 1], O_WRITE | (w[i][2] == '>' ? O_APPEND : 0));
			if (out < 0) {
				eprint("%s: %s\n", w[i + 1], error_text(out));
				break;
			}
			i = n;
		} else if (sign) {
			if (SYS(SYS_PIPE, pipe) < 0)
				break;
			out = pipe[1];
		}
		w[end] = NULL;
		int p = run_one(&w[start], in, out);
		if (in >= 0)
			close(in);
		in = pipe[0];
		if (out != 1) {
			int e = close(out);
			if (e < 0)
				eprint(L("yazılamadı: %s\n"), error_text(e));
		}
		if (p >= 0)
			pids[np++] = p;
		start = i + 1;
	}
	if (in >= 0)
		close(in);
	for (int i = 0; i < np; i++) {
		i64 r;
		while ((r = SYS(SYS_WAIT, pids[i], 30)) == E_AGAIN) {
			char b[64];
			if (SYS(SYS_POLL, 0) <= 0)
				continue;
			i64 k = read(0, b, sizeof b);
			for (i64 j = 0; j < k; j++) {
				if (b[j] == 3) {
					nahead = 0;
					for (int q = i; q < np; q++)
						SYS(SYS_KILL, pids[q]);
					print("^C\n");
				} else if (ask[1] >= 0) {
					if (b[j] == '\r' || b[j] == '\n') {
						answer[typed++] = '\n', print("\n");
						write(ask[1], answer, (u64)typed), typed = 0;
					} else if ((b[j] == 127 || b[j] == 8) && typed) {
						typed--, print("\b \b");
					} else if (b[j] > 32 && b[j] < 127 && typed < (int)sizeof answer - 1) {
						answer[typed++] = b[j], print("%c", b[j]);
					}
				} else if (nahead < (int)sizeof ahead) {
					ahead[nahead++] = b[j];
				}
			}
		}
		if (r == 139)
			eprint(L("program beklenmedik şekilde durdu\n"));
		else if (r && np == 1)
			guide(w);
	}
	if (ask[1] >= 0)
		close(ask[1]);
}

// Reads the password of the disk and shows none of it. If somebody has opened the disk on the screen
// by then, the line is a command.
static int ask_word(char *line)
{
	int n = 0;
	print("%s", L("Parola: "));
	for (int c; (c = next_byte()) != '\r' && c != '\n';) {
		if (c == 127 || c == 8)
			n = utf8_back(line, n);
		else if (c >= 32 && n + 1 < LINE)
			line[n++] = (char)c;
	}
	line[n] = 0;
	print("\n");
	if ((SYS(SYS_LOCK, DISK_LOOK) & 3) != LOCK_SHUT)
		return 1;
	i64 e = SYS(SYS_LOCK, DISK_OPEN, line);
	memset(line, 0, LINE);
	asm volatile("" : : "r"(line) : "memory");
	print("%s\n", e < 0 ? e == E_PERM ? L("Bu parola değil") : error_text(e) : L("Disk açıldı"));
	return 0;
}

int main(void)
{
	char line[LINE];
	int first = 0;  // The line is there already.
	print(L("\n\033[1mSense\033[0m kabuğu. Komutları görmek için \033[33mhelp\033[0m, sormak için \033[33mask saat kaç\033[0m yaz.\n"));
	if ((SYS(SYS_LOCK, DISK_LOOK) & 3) == LOCK_SHUT) {
		lang_set(!(SYS(SYS_LOCK, DISK_LOOK) & DISK_TR));
		print("%s\n", L("Disk kilitli. Parolanı ya da kurtarma anahtarını yaz."));
		while ((SYS(SYS_LOCK, DISK_LOOK) & 3) == LOCK_SHUT)
			first = ask_word(line);
	}
	for (;;) {
		lang_set(settings_load().lang);
		if (!first)
			read_line(line);
		first = 0;
		if (line[0] && (!nhist || strcmp(hist[(nhist - 1) % 32], line)))
			strlcpy(hist[nhist++ % 32], line, LINE);
		if (line[0] == '?' && line[1]) {  // A question for the assistant.
			char q[LINE + 8];
			fmt(q, sizeof q, "tell %s", line + 1);
			because(line + 1);
			run(q);
			continue;
		}
		because(line);
		run(line);
	}
}
