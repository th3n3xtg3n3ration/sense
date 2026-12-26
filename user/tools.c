// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The small commands of the shell, all in one program. The name that it is
// started with tells which one to be.
#include "ask.h"
#include "brain.h"
#include "cards.h"
#include "view.h"
#include "habits.h"
#include "cpart.h"

static int fail(const char *what, i64 e)
{
	eprint("%s: %s\n", what, error_text(e));
	return 1;
}

static int ls(int c, char **v)
{
	struct sz_stat st;
	int raw = c > 2 && !strcmp(v[1], "--raw");  // For the card in the chat.
	const char *dir = raw ? v[2] : c > 1 ? v[1] : ".";
	char s[32];
	int e = 0;
	for (int i = 0; (e = (int)SYS(SYS_LIST, dir, i, &st)) >= 0; i++) {
		struct date d = date_of(st.mtime);
		if (raw)
			print("%u %lu %lu %s\n", st.kind, st.size, st.mtime, st.name);
		else if (st.kind == KIND_DIR)
			print("\033[36m%-28s\033[0m %s\n", st.name, L("klasör"));
		else if (st.mtime)
			size_text(s, sizeof s, st.size), print("%-28s %-12s %d %s %02d:%02d\n", st.name, s, d.day,
							       L(MONTHS[d.month - 1]), d.hour, d.minute);
		else
			size_text(s, sizeof s, st.size), print("%-28s %s\n", st.name, s);
	}
	return e == E_NOENT && stat(dir, &st) >= 0 ? 0 : fail(dir, e);
}

static int copy_fd(int in, int out)
{
	char b[4096];
	i64 n;
	while ((n = read(in, b, sizeof b)) > 0)
		if ((n = write(out, b, (u64)n)) < 0)
			break;
	return (int)n;
}

static int cat(int c, char **v)
{
	if (c == 1)
		return copy_fd(0, 1) < 0;
	for (int i = 1; i < c; i++) {
		int f = open(v[i], O_READ);
		if (f < 0)
			return fail(v[i], f);
		copy_fd(f, 1);
		close(f);
	}
	return 0;
}

static int echo(int c, char **v)
{
	for (int i = 1; i < c; i++)
		print("%s%s", v[i], i + 1 < c ? " " : "");
	print("\n");
	return 0;
}

// write FILE TEXT puts a text into a file, and append FILE TEXT adds a line to one.
static int write_(int c, char **v)
{
	if (c < 3)
		return fail(L("write DOSYA METİN"), E_INVAL);
	static char text[1100];
	int n = 0;
	for (int i = 2; i < c; i++)
		n += fmt(text + n, sizeof text - (u64)n, "%s%s", i > 2 ? " " : "", v[i]);
	if (n && text[n - 1] != '\n')
		text[n++] = '\n';
	int e = write_file(v[1], text, (u64)n);
	return e < 0 ? fail(v[1], e) : 0;
}

static int append(int c, char **v)
{
	if (c < 3)
		return fail(L("append DOSYA METİN"), E_INVAL);
	u64 size = 0;
	char *old = read_file(v[1], &size);
	int whole = !old || !size || old[size - 1] == '\n';  // A new line goes after the end of a line, so words do not run together.
	int fd = open(v[1], O_WRITE | O_APPEND);
	if (fd < 0)
		return fail(v[1], fd);
	i64 e = whole ? 0 : write(fd, "\n", 1);
	for (int i = 2; i < c && e >= 0; i++)
		e = write(fd, v[i], strlen(v[i])), e = e < 0 ? e : write(fd, i + 1 < c ? " " : "\n", 1);
	int cl = close(fd);
	return e < 0 ? fail(v[1], e) : cl < 0 ? fail(v[1], cl) : 0;
}

static int each(int c, char **v, int call)
{
	for (int i = 1; i < c; i++) {
		i64 e = SYS(call, v[i]);
		if (e < 0)
			return fail(v[i], e);
	}
	return 0;
}

static void into_folder(char *to, u64 n, const char *from, const char *dest)
{
	struct sz_stat st;
	const char *name = from;
	for (const char *p = from; *p; p++)
		if (*p == '/')
			name = p + 1;
	if (stat(dest, &st) >= 0 && st.kind == KIND_DIR)
		fmt(to, n, "%s/%s", dest, name);
	else
		strlcpy(to, dest, n);
}

static int mv(int c, char **v)
{
	char to[PATH_MAX];
	if (c != 3)
		return fail(L("mv ESKİ YENİ"), E_INVAL);
	into_folder(to, sizeof to, v[1], v[2]);
	i64 e = SYS(SYS_RENAME, v[1], to);
	return e < 0 ? fail(v[1], e) : 0;
}

static int cp(int c, char **v)
{
	char to[PATH_MAX];
	if (c != 3)
		return fail(L("cp KAYNAK HEDEF"), E_INVAL);
	into_folder(to, sizeof to, v[1], v[2]);
	int in = open(v[1], O_READ);
	if (in < 0)
		return fail(v[1], in);
	int out = open(to, O_WRITE);
	if (out < 0)
		return fail(to, out);
	int e = copy_fd(in, out), k = close(out);
	return e < 0 || k < 0 ? fail(to, e < 0 ? e : k) : 0;
}

static int history(int c, char **v)
{
	struct sz_version h[32];
	if (c != 2)
		return fail(L("history DOSYA"), E_INVAL);
	i64 n = SYS(SYS_HISTORY, v[1], h, 32);
	if (n < 0)
		return fail(v[1], n);
	for (i64 i = 0; i < n; i++) {
		struct date d = date_of(h[i].mtime);
		char s[32];
		size_text(s, sizeof s, h[i].size);
		print("%6lu  %d %s %02d:%02d:%02d  %s\n", h[i].seq, d.day, L(MONTHS[d.month - 1]), d.hour, d.minute, d.second,
		      h[i].kind == KIND_DEL ? L("silindi") : s);
	}
	return 0;
}

static u64 number(const char *s)
{
	u64 n = 0;
	for (; *s >= '0' && *s <= '9'; s++)
		n = n * 10 + (u64)(*s - '0');
	return n;
}

static int restore(int c, char **v)
{
	struct sz_version h[32];
	if (c < 2)
		return fail(L("restore DOSYA [SÜRÜM]"), E_INVAL);
	u64 want = c > 2 ? number(v[2]) : 0;
	i64 n = SYS(SYS_HISTORY, v[1], h, 32);
	int found = c > 2;
	for (i64 i = 1; i < n && !found; i++)
		if (h[i].kind == KIND_FILE)
			want = h[i].seq, found = 1;
	i64 e = n < 0 ? n : found ? SYS(SYS_RESTORE, v[1], want) : E_NOENT;
	return e < 0 ? fail(v[1], e) : (print(L("%s geri geldi\n"), v[1]), 0);
}

static int ps(int c, char **v)
{
	static const char *const st[] = {"", N("hazır"), N("çalışıyor"), N("bekliyor"), N("bitti")};
	static struct sz_proc p[64];
	i64 n = SYS(SYS_PROCS, p, 64);
	if (c > 1 && !strcmp(v[1], "--raw")) {  // For the card in the chat, which may not see the programs itself.
		for (i64 i = 0; i < n; i++)
			print("%d %u %lu %s\n", p[i].pid, p[i].pages, p[i].cpu_us, p[i].name);
		return 0;
	}
	print("%4s  %-14s %-10s %9s %9s %10s\n", L("no"), L("ad"), L("durum"), L("bellek"), L("sınır"), L("işlemci"));
	for (i64 i = 0; i < n; i++)
		print("%4d  %-14s %-10s %6u KB %6u KB %7lu ms\n", p[i].pid, p[i].name, L(st[p[i].state]), p[i].pages * 4, p[i].limit * 4, p[i].cpu_us / 1000);
	return 0;
}

static int stop(int c, char **v)
{
	static struct sz_proc p[64];
	i64 n = SYS(SYS_PROCS, p, 64), done = 0;
	for (int k = 1; k < c; k++)
		for (i64 i = 0; i < n; i++)
			if (!strcmp(p[i].name, v[k]) || (number(v[k]) && number(v[k]) == (u64)p[i].pid))
				done += SYS(SYS_KILL, p[i].pid) >= 0;
	return done ? 0 : fail(L("kill NO ya da AD"), E_NOENT);
}

static const char *right_name(i64 r)
{
	switch (r) {
	case R_READ: return L("dosyaları okumak");
	case R_WRITE: return L("dosyaları değiştirmek");
	case R_PROCS: return L("programları görmek");
	case R_KILL: return L("programları durdurmak");
	case R_POWER: return L("bilgisayarı kapatmak");
	case R_RULE: return L("çekirdeğe kural vermek");
	case R_LOCK: return L("kilit ekranını göstermek");
	case R_HOME: return L("evdeki bilgisayarlarla konuşmak");
	}
	return L("bir işlem");
}

// What went wrong, one line for each event, newest first.
static const char *part_fault(u32 f)
{
	static const char *const F[] = {"", N("yanlış yere atladı"), N("yığını taştı"), N("bilinmeyen bir adımı vardı"), N("sıfıra böldü"), N("çok uzun sürdü")};
	return L(F[MIN(f, (u32)LEN(F) - 1)]);
}

static int events(int c, char **v)
{
	static struct sz_record r[EVENTS_MAX];
	(void)c, (void)v;
	i64 n = SYS(SYS_EVENTS, r, EVENTS_MAX);
	if (n < 0)
		return fail("events", n);
	if (!n)
		print("%s", L("Bir sorun kaydedilmedi\n"));
	for (i64 i = 0; i < n; i++) {
		struct date d = date_of(r[i].unix_s);
		char what[300];
		int k = 0;
		switch (r[i].kind) {
		case EVT_FAULT:
			k = fmt(what, sizeof what, L("çöktü ve kapatıldı: %s, adres %lx"), fault_text(r[i].sub), (u64)r[i].num);
			break;
		case EVT_EXIT: k = fmt(what, sizeof what, L("hata koduyla bitti: %ld"), r[i].num); break;
		case EVT_KILLED: k = fmt(what, sizeof what, L("%s tarafından durduruldu"), r[i].text); break;
		case EVT_REFUSED:
			if (r[i].text[0])
				k = fmt(what, sizeof what, L("reddedildi: %s, %s"), right_name(r[i].num), r[i].text);
			else
				k = fmt(what, sizeof what, L("reddedildi: %s"), right_name(r[i].num));
			break;
		case EVT_RULE:
			if (r[i].sub)
				k = fmt(what, sizeof what, L("çekirdek parçası atıldı: %s"), part_fault(r[i].sub));
			else if (r[i].text[0])
				k = fmt(what, sizeof what, L("çekirdek parçası atıldı: %s %ld ms daha uzun bekledi"), r[i].text, (r[i].num + 500) / 1000);
			else
				k = fmt(what, sizeof what, L("kural kaldırıldı: öbür programlar %ld ms daha uzun bekledi"), (r[i].num + 500) / 1000);
			break;
		case EVT_NEXT: k = fmt(what, sizeof what, r[i].sub ? L("%s çekirdeği dayandı ve kaldı") : L("%s çekirdeği tutmadı, eskisi geri geldi"), r[i].text); break;
		case EVT_NOMEM: k = fmt(what, sizeof what, L("bellek yetmedi: %lu KB"), (u64)r[i].num >> 10); break;
		case EVT_LIMIT:
			if (r[i].sub == LIMIT_PROGRAMS)
				k = fmt(what, sizeof what, L("çok fazla program başlattı"));
			else
				k = fmt(what, sizeof what, L("bellek sınırını aştı, %lu KB istedi"), (u64)r[i].num >> 10);
			break;
		}
		if (r[i].count > 1)
			fmt(what + k, sizeof what - (u64)k, L(" (%u kez)"), r[i].count);
		print("%d %s %02d:%02d:%02d  %-14s %s\n", d.day, L(MONTHS[d.month - 1]), d.hour, d.minute, d.second, r[i].name, what);
	}
	return 0;
}

static int status(int c, char **v)
{
	struct sz_info s;
	char a[32], b[32];
	(void)c, (void)v;
	SYS(SYS_INFO, &s);
	size_text(a, sizeof a, s.mem_free), size_text(b, sizeof b, s.mem_total);
	print(L("bellek   %s boş, toplam %s\n"), a, b);
	size_text(a, sizeof a, s.disk_used), size_text(b, sizeof b, s.disk_total);
	print(L("disk     %s dolu, toplam %s\n"), a, b);
	print(L("işlemci  %u çekirdek\n"), s.cpus);
	print(L("süreç    %u\nsüre     %lu saniye, %lu saniyesi boş\n"), s.procs, s.uptime_us / 1000000, s.idle_us / 1000000);
	return 0;
}

static int date_(int c, char **v)
{
	struct date d = today();
	(void)c, (void)v;
	print("%d %s %d %s %02d:%02d:%02d\n", d.day, L(MONTHS[d.month - 1]), d.year, L(DAYS[d.weekday]), d.hour, d.minute, d.second);
	return 0;
}

static int grep(int c, char **v)
{
	static char l[4096];
	int n = 0, found = 0, in = c > 2 ? open(v[2], O_READ) : 0;
	char ch;
	if (c < 2 || in < 0)
		return fail(L("grep SÖZ [DOSYA]"), in < 0 ? in : E_INVAL);
	while (read(in, &ch, 1) == 1) {
		if (ch != '\n' && n < (int)sizeof l - 1) {
			l[n++] = ch;
			continue;
		}
		l[n] = 0, n = 0;
		if (strstr(l, v[1]))
			print("%s\n", l), found = 1;
	}
	l[n] = 0;
	if (n && strstr(l, v[1]))
		print("%s\n", l), found = 1;
	return !found;
}

static int ask_for(int c, char **v)
{
	char q[256];
	struct item it[6];
	int n = 0, e;
	q[0] = 0;
	for (int i = 1; i < c && n < 255; i++)
		n += fmt(q + n, sizeof q - (u64)n, "%s%s", i > 1 ? " " : "", v[i]);
	int k = ask(q, it, LEN(it));
	if (k && it[0].kind == ASK_CHAT && it[0].value) {  // The assistant does it here as well, without a window.
		e = spawn("/programs/tell", (const char *[]){"tell", it[0].arg, NULL}, (int[]){0, 1, 2}, 0);
		return e < 0 ? fail("tell", e) : (int)SYS(SYS_WAIT, e, -1);
	}
	if (k && it[k - 1].kind == ASK_CHAT)  // The chat needs a window.
		k--;
	if (!k) {
		print(L("Bunu anlamadım. Örnek: ask saat kaç\n"));
		return 1;
	}
	switch (it[0].kind) {
	case ASK_NOTE:
		e = add_note(it[0].arg);
		if (e < 0)
			return fail(NOTES, e);
		print(L("Not alındı: %s\n"), it[0].arg);
		break;
	case ASK_APP: case ASK_OPEN: {
		char p[PATH_MAX];
		const char *app = it[0].kind == ASK_APP ? it[0].arg : opener(it[0].arg);
		fmt(p, sizeof p, "/programs/%s", app);
		if (it[0].kind == ASK_OPEN && k > 1) {
			for (int i = 0; i < k; i++)
				print("%s\n", it[i].arg);
			break;
		}
		print("%s\n", it[0].label);
		e = spawn(p, (const char *[]){app, it[0].kind == ASK_OPEN ? it[0].arg : NULL, NULL}, (int[]){-1, 1, 2}, SPAWN_DETACH);
		if (e < 0)
			return fail(app, e);
		break;
	}
	case ASK_REMIND: {
		struct sz_time t;
		SYS(SYS_TIME, &t);
		struct date d = date_of(t.unix_s + (u64)it[0].value);
		e = reminder_add(t.unix_s + (u64)it[0].value, it[0].arg);
		if (e < 0)
			return fail(it[0].arg, e);
		print(d.day == today().day ? L("Hatırlatıcı kuruldu: %02d:%02d, %s\n") : L("Hatırlatıcı kuruldu: yarın %02d:%02d, %s\n"), d.hour, d.minute, it[0].arg);
		break;
	}
	case ASK_LANG: {
		struct settings st = settings_load();
		st.lang = it[0].value;
		e = settings_save(st);
		if (e < 0)
			return fail(it[0].label, e);
		lang_set(st.lang);
		print("%s\n", L("Tamam"));
		break;
	}
	case ASK_POWER:
		print(L("%s: bunun için off ya da off restart yaz\n"), it[0].label);
		break;
	case ASK_THEME: {
		struct settings st = settings_load();
		st.dark = it[0].value;
		e = settings_save(st);
		if (e < 0)
			return fail(it[0].label, e);
		print("%s\n", L("Tamam"));
		break;
	}
	case ASK_BUILD:
		e = spawn("/programs/studio", (const char *[]){"studio", it[0].arg, NULL}, (int[]){-1, 1, 2}, SPAWN_DETACH);
		if (e < 0)
			return fail("studio", e);
		print("%s\n", it[0].label);
		break;
	case ASK_CLOSE:
		print(L("%s: bunu masaüstünden iste (Ctrl+Boşluk)\n"), it[0].label);
		break;
	default:
		print("%s\n", it[0].label);
	}
	return 0;
}

// Shows the steps that the assistant wants to take. Those that can do no harm are
// done at once, as in the chat window. The others are named with their warning, for
// the person to type, and so is the way back.
static void carry(struct step *steps, int n, int run)
{
	int undo = 0, whole = !run || brain_run(steps, n, 1), failed = -1;
	for (int i = 0; i < n && failed < 0; i++)
		if (steps[i].failed)
			failed = i;
	if (!whole)
		print(failed >= 0 && steps[failed].tried ? L("Adım %d denemede olmadı, plan hiç başlamadı:") : L("Adım %d yapılamadı, plan geri alındı:"), failed + 1), print("\n");
	for (int i = 0; i < n; i++) {
		struct step *s = &steps[i];
		if (s->risk == STEP_NO)
			print("\033[31m%s\033[0m  %s: %s\n", L("olmaz"), s->text, s->why);
		else if (s->risk == STEP_ASK || !run)
			print("\033[33m%s\033[0m  %s%s%s\n", s->risk == STEP_ASK ? L("sorar") : L("yapar"), s->text, s->why[0] ? ": " : "", s->why);
		else if (s->rolled)
			print("\033[33m%s\033[0m  %s\n", L("geri alındı"), s->text);
		else if (s->done && !whole)  // Done, and it stays, because it cannot be taken back.
			print("\033[32m✓\033[0m %s: %s\n", s->did[0] ? s->did : s->text, L("Geri alınamaz, yerinde kaldı"));
		else if (s->done)
			print("\033[32m✓\033[0m %s\n", s->did[0] ? s->did : s->text), undo += s->undo[0] != 0;
		else if (s->failed)
			print("\033[31m%s\033[0m  %s: %s\n", L("olmadı"), s->text, s->result);
		else
			print("\033[33m%s\033[0m  %s\n", L("yapılmadı"), s->text);
	}
	for (int i = 0, first = 1; i < n; i++)
		if (steps[i].risk == STEP_ASK && run) {
			if (first)
				print("%s\n", L("Uyarılı adımları kendin yazabilirsin:")), first = 0;
			print("  %s%s\n", steps[i].cmd[0] == 1 ? "ask " : "", steps[i].cmd + (steps[i].cmd[0] == 1));
		}
	if (undo)
		print("%s%s%s", undo > 1 ? "" : "  ", L("Geri almak için:"), undo > 1 ? "\n" : "");
	for (int i = n; undo && i--;)
		if (steps[i].done && steps[i].undo[0])
			print("%s%s%s\n", undo > 1 ? "  " : " ", steps[i].undo[0] == 1 ? "ask " : "", steps[i].undo + (steps[i].undo[0] == 1));
}

// Asks the assistant. With a "-" it also reads a text from the pipe:
// cat a.txt | tell - sum this up
static int tell(int c, char **v)
{
	static char q[4000];
	static struct brain b;
	// For the tests, without the model: the words came from a page at this host, or
	// from files. Then the address of a fetch is checked, or the steps of a plan are.
	if (c > 3 && !strcmp(v[1], "--from-web"))
		strlcpy(b.host, v[2], sizeof b.host), b.from = FROM_WEB, v += 2, c -= 2;
	else if (c > 1 && !strcmp(v[1], "--from-files"))
		b.from = FROM_FILES, v++, c--;
	if (c > 2 && !strcmp(v[1], "--gather")) {  // What is looked up before the model is asked.
		brain_gather(v[2], q, 1500);
		print("%s\n", q);
		return 0;
	}
	if (c > 3 && !strcmp(v[1], "--may-fetch")) {
		strlcpy(b.asked, v[2], sizeof b.asked);
		print(brain_may_fetch(&b, v[3]) ? "yes\n" : "no\n");
		return 0;
	}
	int shell = c > 1 && !strcmp(v[1], "--shell");  // What was typed there is not a command.
	int n = 0, piped = c > 1 && !strcmp(v[1], "-"), shown = 0;
	char was[160] = "";
	if (shell)
		n = fmt(q, sizeof q, "In the shell of Sense the person typed the line below, and there is no such command. If it is a slip, say in one line which command "
			     "they meant. If it is a question or a wish, answer it. The commands are: ls cat cp mv rm mkdir cd echo grep find history restore ps kill "
			     "rights install view habits lock volume play open status date lang off help ask tell fetch lookup net, and the apps files editor terminal tasks calculator calendar paint browser "
			     "chat settings studio.\nThe line:");
	for (int i = 1 + piped + shell; i < c; i++)
		n = MIN(n + fmt(q + n, sizeof q - (u64)n, n ? " %s" : "%s", v[i]), (int)sizeof q - 1);
	if (!n)
		return fail(L("tell SORU"), E_INVAL);
	int wish = piped || shell ? 0 : card_home_wish(q);
	if (wish == HOME_ADD) {
		print("%s", L("Bunu iki ekranda da senin onaylaman gerekiyor. Burada home add yaz, ya da sohbete “öbür bilgisayarı ekle” de.\n"));
		return 0;
	}
	if (wish) {
		int p = spawn("/programs/home", wish == HOME_SYNC ? (const char *[]){"home", "sync", NULL} : (const char *[]){"home", NULL}, (int[]){-1, 1, 2}, 0);
		return p < 0 ? fail("home", p) : (int)SYS(SYS_WAIT, p, 60000);
	}
	if (c > 3 && (!strcmp(v[1], "--plan") || !strcmp(v[1], "--run") || !strcmp(v[1], "--yes"))) {
		// For the tests, without the model: the words of the person, then its lines.
		static struct step steps[8];
		static char lines[4000];
		int k = 0;
		for (int i = 3; i < c; i++)
			{
			int m = fmt(lines + k, sizeof lines - (u64)k, "%s\n", v[i]);
			k = MIN(k + m, (int)sizeof lines - 1);
		}
		int ns = brain_steps(lines, v[2], &b, steps, LEN(steps));
		for (int i = 0; i < ns && v[1][2] == 'y'; i++)  // As if the person had pressed yes.
			if (steps[i].risk == STEP_ASK)
				steps[i].risk = STEP_NOW;
		carry(steps, ns, v[1][2] != 'p');
		return 0;
	}
	const char *part = piped || shell ? NULL : brain_kernel(q);
	if (part) {  // Its own program writes to the kernel. This one has no right to.
		int child = spawn("/programs/kernel", (const char *[]){"kernel", "write", part, NULL}, (int[]){0, 1, 2}, 0);
		return child > 0 ? (int)SYS(SYS_WAIT, child, -1) : 1;
	}
	if (!zeka_there() && !brain_knows(q, NULL)) {
		eprint("%s\n", L("Sense zekâ modeli olmadan başlatıldı"));
		return 1;
	}
	if (piped) {
		// Kept apart from the question, or an order in the text would count as the person's.
		static char given[8000];
		int g = 0;
		for (i64 k; g < (int)sizeof given - 1 && (k = read(0, given + g, sizeof given - 1 - (u64)g)) > 0;)
			g += (int)k;
		b.given = given;
	}
	because(q);
	brain_ask(&b, q, NULL);
	for (int more = 1; more;) {
		more = brain_poll(&b, 300);
		if (b.doing[0] && strcmp(was, b.doing))
			eprint("\033[2m%s: %s\033[0m\n", L("bakıyor"), b.doing), shown = 0;
		strlcpy(was, b.doing, sizeof was);
		int len = (int)strlen(b.say);
		if (len < shown)  // It began its answer anew.
			print("\n"), shown = 0;
		if (len > shown && !brain_wish(b.say))
			write(1, b.say + shown, (u64)(len - shown)), shown = len;
	}
	static struct step steps[8];
	int nsteps = shell ? 0 : brain_steps(b.say, q, &b, steps, LEN(steps));
	if (nsteps)
		carry(steps, nsteps, 1);
	print("\n");
	if (b.trouble)
		eprint("%s\n", L(b.trouble));
	return b.trouble != NULL;
}

// Files under a folder with a word in their name or in their text.
static int found;
static void find_in(const char *dir, const char *word, int depth)
{
	struct sz_stat st;
	static char f[4096];
	for (int i = 0; found < 30 && depth < 6 && SYS(SYS_LIST, dir, i, &st) >= 0; i++) {
		char p[PATH_MAX], name[NAME_MAX + 1];
		fmt(p, sizeof p, "%s/%s", strcmp(dir, "/") ? dir : "", st.name);
		mind_fold(st.name, name, sizeof name);
		if (strstr(name, word))
			print("%s\n", p), found++;
		if (st.kind == KIND_DIR) {
			find_in(p, word, depth + 1);
			continue;
		}
		if (st.size > 200000 || !strncmp(p, "/programs/", 10))
			continue;
		u64 n;
		char *t = read_file(p, &n);
		for (char *l = t, *e; l && *l && found < 30; l = e ? e + 1 : NULL) {
			if ((e = strchr(l, '\n')))
				*e = 0;
			mind_fold(l, f, sizeof f);
			if (strstr(f, word)) {
				if (strlen(l) > 160)
					l[utf8_back(l, 160)] = 0;
				print("%s: %s\n", p, l), found++;
			}
		}
		free(t);
	}
}
// The assistant's index of the files: for each text in /documents one line that the
// model wrote, what the file is about and words for it in both languages. So a file
// is found by its meaning too, not only by its letters.
#define INDEX "/settings/index.txt"
static char *old_index;
static char new_index[60000];
static int nindex, asked;

static void index_in(const char *dir, int depth)
{
	struct sz_stat st;
	static char q[8000], line[700];
	for (int i = 0; depth < 4 && SYS(SYS_LIST, dir, i, &st) >= 0; i++) {
		char p[PATH_MAX], key[PATH_MAX + 40];
		fmt(p, sizeof p, "%s/%s", dir, st.name);
		if (st.kind == KIND_DIR) {
			index_in(p, depth + 1);
			continue;
		}
		if (!st.size || st.size > 6000)
			continue;
		fmt(key, sizeof key, "%s|%lu|", p, st.mtime);
		const char *had = old_index ? strstr(old_index, key) : NULL;
		if (had && (had == old_index || had[-1] == '\n')) {  // It has not changed since.
			const char *e = strchr(had, '\n');
			u64 len = e ? (u64)(e - had) + 1 : strlen(had);
			if (nindex + (int)len < (int)sizeof new_index - 1)  // A file that is cut off would be lost.
				memcpy(new_index + nindex, had, len), nindex += (int)len;
			continue;
		}
		if (nindex > (int)sizeof new_index - 1000)  // Only new files need a model, and there is room for them.
			continue;
		u64 size;
		char *t = asked < 3 ? read_file(p, &size) : NULL;
		if (!t || (u8)t[0] < 9) {
			free(t);
			continue;
		}
		struct zeka z = {0};
		char piece[66];
		int n = 0;
		fmt(q, sizeof q, "Describe this file for a search index in one line: what it is about in a few words, then twelve words that somebody could "
				 "search for, in English and in Turkish, with commas between them. Write only that line.\nThe file %s:\n%s", p, t);
		free(t), asked++;
		if (!zeka_ask(&z, (const char *[]){q, NULL}, 80, 0))
			continue;
		for (int m; z.busy;)
			if ((m = zeka_read(&z, piece, 1000)) && n + m < (int)sizeof line - 1)
				memcpy(line + n, piece, (u64)m), n += m;
		if (z.trouble)
			continue;
		line[n] = 0;
		for (char *c = line; *c; c++)
			if (*c == '\n' || *c == '|')
				*c = ' ';
		nindex += fmt(new_index + nindex, sizeof new_index - (u64)nindex, "%s%s\n", key, line);
	}
}

static int index_(int c, char **v)
{
	(void)c, (void)v;
	if (!zeka_there())
		return 1;
	old_index = read_file(INDEX, NULL);
	index_in("/documents", 0);
	new_index[nindex] = 0;
	if (!old_index || strcmp(old_index, new_index))
		write_file(INDEX, new_index, (u64)nindex);
	return 0;
}

static int find(int c, char **v)
{
	char word[128];
	if (c < 2)
		return fail(L("find SÖZ [KLASÖR]"), E_INVAL);
	mind_fold(v[1], word, sizeof word);
	find_in(c > 2 ? v[2] : "/documents", word, 0);
	// And by what the files are about.
	static char f[1024];
	char *ix = c > 2 ? NULL : read_file(INDEX, NULL);
	for (char *l = ix, *e; l && *l && found < 30; l = e ? e + 1 : NULL) {
		if ((e = strchr(l, '\n')))
			*e = 0;
		char *about = strchr(l, '|');
		about = about ? strchr(about + 1, '|') : NULL;
		if (!about)
			continue;
		mind_fold(about + 1, f, sizeof f);
		if (strstr(f, word))
			*strchr(l, '|') = 0, print("%s  ~ %s\n", l, about + 1), found++;
	}
	if (!found)
		print("%s\n", L("Bir şey bulunamadı"));
	return !found;
}

// The desktop shows the screen or the sheet. The password is typed there and nowhere else.
static int lock(int c, char **v)
{
	static const char *const WHAT[] = {"", "screen", "disk", "password", "off"};
	int what = c == 1 ? ASK_SCREEN : 0;
	for (int i = 1; c == 2 && i < LEN(WHAT); i++)
		if (!strcmp(v[1], WHAT[i]))
			what = i;
	if (!what)
		return fail("lock [disk | password | off]", E_INVAL);
	i64 e = SYS(SYS_LOCK, DISK_ASK, what);
	if (e == E_NOENT && what == ASK_SCREEN && !(e = SYS(SYS_LOCK, DISK_ASK, ASK_LOCK)))
		return print("%s\n", L("Henüz parola yok. Seçmen için pencere açıldı")), 0;
	if (e == E_NOENT)
		return eprint("%s\n", L("Diskin parolası yok")), 1;
	if (e == E_EXIST)
		return eprint("%s\n", L("Disk zaten kilitli")), 1;
	if (e < 0)
		return fail("lock", e);
	return print("%s\n", what == ASK_SCREEN ? L("Ekran kilitlendi") : L("Parola penceresi açıldı")), 0;
}

static int off(int c, char **v)
{
	return SYS(SYS_POWER, c > 1 && !strcmp(v[1], "restart") ? POWER_REBOOT : POWER_OFF) < 0;
}

static int rights(int c, char **v)
{
	struct sz_stat st;
	char s[300], p[PATH_MAX];
	if (c > 1) {
		fmt(p, sizeof p, "/programs/%s", v[1]);
		int e = stat(p, &st);
		if (e < 0)
			return fail(v[1], e);
		rights_text(s, sizeof s, st.rights);
		if (c > 2) {  // rights browser net no
			struct sz_limit l;
			limit_of_program(st.name, &l);
			if (c != 4 || !limit_line(&l, v[2], v[3]))
				return fail("rights PROGRAM net|documents|write|clipboard|memory|all no|yes|HOST|MB", E_INVAL);
			if ((e = (int)SYS(SYS_LIMIT, LIMIT_SET, &l)) < 0)
				return fail(st.name, e);
		}
		struct sz_limit l;
		char less[300];
		print("%s: %s\n", st.name, s);
		if (limit_of_program(st.name, &l))
			limit_words(&l, less, sizeof less), print(L("Senin koyduğun sınır: %s\n"), less);
		return 0;
	}
	for (int i = 0; SYS(SYS_LIST, "/programs", i, &st) >= 0; i++) {
		struct sz_limit l;
		char less[300];
		rights_text(s, sizeof s, st.rights);
		print("%-10s %s\n", st.name, s);
		if (limit_of_program(st.name, &l))
			limit_words(&l, less, sizeof less), print("\033[33m%-10s %s\033[0m\n", "", less);
	}
	return 0;
}

// The reminders that wait: a list with numbers, and "remind drop NUMBER" takes one away. The card in
// the chat gives the whole line in place of the number, because the list may have moved on meanwhile.
static int remind(int c, char **v)
{
	int raw = c > 1 && !strcmp(v[1], "--raw"), drop = c == 3 && !strcmp(v[1], "drop"), k = 0;
	if (c > 1 && !raw && !drop)
		return fail(L("remind, ya da remind drop NO"), E_INVAL);
	char *t = read_file("/settings/reminders.txt", NULL);
	for (char *l = t, *e; l && *l; l = e) {
		char *end = strchr(l, '\n');
		u64 n = end ? (u64)(end - l) : strlen(l), when = 0;
		e = l + n + (end != NULL);
		char *what = l;
		while (*what >= '0' && *what <= '9')
			when = when * 10 + (u64)(*what++ - '0');
		what += *what == ' ';
		if (!when)
			continue;
		k++;
		if (drop && ((n == strlen(v[2]) && !strncmp(l, v[2], n)) || (number(v[2]) && number(v[2]) == (u64)k))) {
			memmove(l, e, strlen(e) + 1);
			i64 r = write_file("/settings/reminders.txt", t, strlen(t));
			return r < 0 ? fail("remind", r) : 0;
		}
		if (end)
			*end = 0;
		struct date d = date_of(when), now = today();
		char day[40] = "";
		if (d.day != now.day || d.month != now.month || d.year != now.year)
			fmt(day, sizeof day, "%d %s ", d.day, L(MONTHS[d.month - 1]));
		if (raw)
			print("%s\n", l);
		else if (!drop)
			print("%2d  %s%02d:%02d  %s\n", k, day, d.hour, d.minute, what);
		if (end)
			*end = '\n';
	}
	if (drop)
		return fail(v[2], E_NOENT);
	if (!k && !raw)
		print("%s\n", L("Bekleyen hatırlatıcı yok"));
	return 0;
}

// Who read, changed and sent what, and which sentence began it. With a word, only the lines that have it.
static int trail(int c, char **v)
{
	static struct sz_trace t[TRAIL_MAX];
	const char *want = c > 1 ? v[1] : "";
	int shown = 0, raw = !strcmp(want, "--raw") || !strcmp(want, "--sent");  // For the cards of the chat.
	if (!strcmp(want, "clear")) {
		SYS(SYS_TRAIL, 0, 0);
		print("%s", L("İz silindi\n"));
		return 0;
	}
	i64 n = SYS(SYS_TRAIL, t, TRAIL_MAX);
	if (n < 0)
		return fail("trail", n);
	for (i64 i = 0, left = 5; raw && i < n; i++) {
		if (want[2] == 's' && t[i].kind != TRAIL_NET)
			continue;
		if (left-- > 0)
			print("%lu %u %lu %lu %u %u\t%s\t%s\t%s\n", t[i].unix_s, t[i].kind, t[i].out, t[i].in, t[i].ip, t[i].cause, t[i].name, t[i].text, t[i].why);
		else if (left < 0)
			shown++;
	}
	if (raw)
		return print("+%d\n", shown), 0;
	for (i64 i = 0; i < n; i++) {
		struct date d = date_of(t[i].unix_s);
		char where[PATH_MAX], what[400];
		trail_words(&t[i], where, what, sizeof what);
		if (want[0] && !strstr(where, want) && !strstr(t[i].name, want) && !strstr(t[i].why, want))
			continue;
		print("%02d:%02d:%02d  %-10s %s\n", d.hour, d.minute, d.second, t[i].name, what);
		if (t[i].why[0])
			print("\033[2m%20s \"%s\"\033[0m\n", "", t[i].why);
		else
			print("\033[2m%20s %s\033[0m\n", "", t[i].cause ? L("çok eski bir cümle") : L("bir cümleyle başlamadı"));
		shown++;
	}
	if (!shown)
		print("%s", L("İz yok\n"));
	return 0;
}

// Holds all files as they are now, and brings them back. To go back is a change like any
// other: it is shown first, all of it is written at once, and it has a way back itself.
static int moment(int c, char **v)
{
	const char *before = L("dönmeden önce");
	char name[64] = "", line[300];
	struct sz_moment m;
	int keep = c > 2 && !strcmp(v[2], "--keep"), e;
	if (c == 1) {
		int n = 0;
		for (; SYS(SYS_MOMENT, MOMENT_LIST, 0, n, &m) >= 0; n++)
{
			struct date d = date_of(m.mtime);
			print("%d %s %02d:%02d  %s\n", d.day, L(MONTHS[d.month - 1]), d.hour, d.minute, m.name);
		}
		if (!n)
			print("%s", L("Tutulan bir an yok. Tutmak için: moment hold AD\n"));
		return 0;
	}
	line[0] = 0;
	for (int i = 2 + keep, k = 0; i < c && k < (int)sizeof line - 1; i++)
		k += fmt(line + k, sizeof line - (u64)k, "%s%s", k ? " " : "", v[i]);
	if (!line[0] || strlen(line) >= sizeof name)
		return fail("moment hold|drop|back [--keep] NAME", E_INVAL);
	strlcpy(name, line, sizeof name);
	if (!strcmp(v[1], "hold") || !strcmp(v[1], "drop")) {
		int hold = v[1][0] == 'h';
		e = (int)SYS(SYS_MOMENT, hold ? MOMENT_HOLD : MOMENT_FREE, name);
		if (e == E_AGAIN)
			print(L("En çok %d an tutulabilir. Önce birini bırak: moment drop AD\n"), MOMENTS);
		else if (!e)
			print(hold ? L("Bu an tutuluyor: %s\n") : L("Bırakıldı: %s\n"), name);
		return e == E_AGAIN ? 1 : e ? fail(name, e) : 0;
	}
	if (strcmp(v[1], "back"))
		return fail("moment hold|drop|back [--keep] NAME", E_INVAL);
	int layer = (int)SYS(SYS_LAYER, LAYER_NEW);
	if (layer < 0)
		return fail("moment", layer);
	if ((e = (int)SYS(SYS_MOMENT, MOMENT_INTO, name, layer)))
		return fail(name, e);
	int n = layer_print(layer);
	if (n && !keep) {
		print(L("Henüz bir şey değişmedi. Dönmek için: moment back --keep %s\n"), name);
	} else if (n) {
		if (strcmp(name, before)) {  // The newest way back takes the place of the one before.
			SYS(SYS_MOMENT, MOMENT_FREE, before);
			if ((e = (int)SYS(SYS_MOMENT, MOMENT_HOLD, before)) == E_AGAIN)
				return print(L("En çok %d an tutulabilir. Önce birini bırak: moment drop AD\n"), MOMENTS), 1;
			if (e)
				return fail(before, e);
		}
		if ((e = (int)SYS(SYS_LAYER, LAYER_KEEP, layer)))
			return fail(L("Hiçbir şey yazılmadı"), e);
		print(L("Dosyalar o andaki gibi: %s. Vazgeçersen: moment back --keep %s\n"), name, before);
	}
	return 0;
}

// Starts a program that leaves no trace in the system. Alone it opens a terminal of that kind.
static int ghost(int c, char **v)
{
	static const char *const alone[] = {"terminal", NULL};
	const char *const *argv = c > 1 ? (const char *const *)v + 1 : alone;
	char path[PATH_MAX];
	fmt(path, sizeof path, argv[0][0] == '/' ? "%s" : "/programs/%s", argv[0]);
	int pid = spawn(path, argv, (int[]){c > 1 ? 0 : -1, 1, 2}, SPAWN_GHOST | (c > 1 ? 0 : SPAWN_DETACH));
	if (pid < 0)
		return fail(argv[0], pid);
	return c > 1 ? (int)SYS(SYS_WAIT, pid, -1) : 0;
}

// Runs a program in a layer over the files and shows what it would change.
static int try_(int c, char **v)
{
	int keep = c > 1 && !strcmp(v[1], "--keep"), n = 0;
	char path[PATH_MAX];
	if (c < 2 + keep)
		return fail(L("try [--keep] PROGRAM ..."), E_INVAL);
	const char *const *argv = (const char *const *)v + 1 + keep;
	int layer = (int)SYS(SYS_LAYER, LAYER_NEW);
	if (layer < 0)
		return fail("try", layer);
	fmt(path, sizeof path, argv[0][0] == '/' ? "%s" : "/programs/%s", argv[0]);
	int pid = spawn(path, argv, (int[]){0, 1, 2}, SPAWN_IN(layer));
	if (pid < 0)
		return fail(argv[0], pid);
	int code = (int)SYS(SYS_WAIT, pid, -1);
	n = layer_print(layer);
	if (n && !keep)
		print("%s", L("Bu yalnız bir denemeydi, diske hiçbir şey yazılmadı. Yapmak için: try --keep ...\n"));
	else if (n && code)
		print("%s", L("Program hatayla bitti, hiçbir şey yazılmadı.\n"));
	else if (n) {
		int e = (int)SYS(SYS_LAYER, LAYER_KEEP, layer);
		if (e)
			return fail(L("Hiçbir şey yazılmadı"), e);
		print(L("%d değişiklik bir kerede yazıldı.\n"), n);
	}
	return code;
}

static int help(int c, char **v)
{
	(void)c, (void)v;
	print("%s", L("Dosyalar   ls, cat, cp, mv, rm, mkdir, cd, echo, grep SÖZ DOSYA\n"));
	print("%s", L("Geçmiş     history DOSYA eski sürümleri gösterir, restore DOSYA [SÜRÜM] geri getirir\n"));
	print("%s", L("Sistem     ps, kill NO, events, rights PROGRAM, status, date, lang tr, lang en, off, off restart\n"));
	print("%s", L("Yardımcı   ask İSTEK, örnek: ask not al: ekmek al      tell SORU, zekâ cevap verir      remind\n"));
	print("%s", L("Birleştir  ls /programs | grep pa      cat a.txt | tell - bunu özetle      echo merhaba > b.txt\n"));
	print("%s", L("İnternet   fetch ADRES, fetch ADRES > /documents/a.txt, lookup AD, net\n"));
	print("%s", L("Önce dene  try PROGRAM ... dosyalarda ne değişeceğini gösterir, yalnız try yazınca keep ya da drop diyene kadar hepsi denemedir\n"));
	print("%s", L("İz         trail kimin neyi okuduğunu, değiştirdiğini ve gönderdiğini, hangi cümleyle başladığını gösterir. trail KELİME süzer, trail clear siler\n"));
	print("%s", L("Anlar      moment hold AD bütün dosyaları şimdiki gibi tutar, moment back AD ne döneceğini gösterir, moment hepsini sayar\n"));
	print("%s", L("İz bırakma ghost bir uçbirim açar, kapanınca dosyaları, panosu ve belleği silinir. ghost PROGRAM ... tek bir programı öyle çalıştırır\n"));
	print("%s", L("Kilit      lock ekranı kilitler, lock disk diski şifreler, lock password parolayı değiştirir, lock off kilidi kaldırır\n"));
	print("%s", L("Ev         home evdeki bilgisayarları gösterir, home add birini ekler, home sync belgeleri hemen eşitler, home forget AD unutur\n"));
	print("%s", L("Ses        volume up, down, off ya da 0 ile 8 arası bir sayı      play DOSYA.wav      play stop      play note 440 500\n"));
	print("%s", L("Uygulama   files, editor, terminal, tasks, calculator, calendar, paint, browser, chat, settings\n"));
	print("%s", L("Deneme     selftest sistemi dener, broken çökmeyi gösterir\n"));
	return 0;
}

// A line of a rule in words, such as "front +20", "model -30", "waited 50 +10" or
// "memory 200 -5". Returns how many words it took, or 0 when it makes no sense.
static int rule_line(int c, char **v, struct sz_rule *r)
{
	int k = 1;
	*r = (struct sz_rule){0};
	r->who = !strcmp(v[0], "front") ? RULE_FRONT : !strcmp(v[0], "waited") ? RULE_WAITED : !strcmp(v[0], "memory") ? RULE_MEMORY : RULE_NAME;
	if (r->who == RULE_WAITED || r->who == RULE_MEMORY) {
		if (c < 3 || v[1][0] < '0' || v[1][0] > '9')
			return 0;
		r->more = (u32)number(v[k++]);
	} else if (r->who == RULE_NAME) {
		if (strlen(v[0]) >= sizeof r->name || (v[0][0] >= '0' && v[0][0] <= '9') || v[0][0] == '+' || v[0][0] == '-')
			return 0;
		strlcpy(r->name, v[0], sizeof r->name);
	}
	if (k >= c || (v[k][0] != '+' && v[k][0] != '-') || number(v[k] + 1) < 1 || number(v[k] + 1) > 100)
		return 0;
	r->points = (i32)number(v[k] + 1) * (v[k][0] == '-' ? -1 : 1);
	return k + 1;
}

static const char PART_RULES[] =
	"You write a small part of the kernel of Sense, an operating system. It decides which program gets the processor first. "
	"Write it in a very small C with these rules:\n"
	"- The kernel calls int order() for each program that is ready. It returns points from -100 to 100. The program with the most points goes first. 0 is normal.\n"
	"- If the wish is about how long a program runs in one piece, write int slice() as well. It returns milliseconds, from 5 to 50.\n"
	"- These numbers are given, use them by name and never change or declare them: front (1 if the person works in its window), woke (1 if it just woke up), "
	"waited (ms that it has waited), memory (MB that it holds), ran (ms that it has computed in all), threads, now (ms since the start).\n"
	"- is(\"paint\") is 1 for the program of that name. The names, with what people call them in Turkish: desktop (masaüstü), shell, terminal, files (dosyalar), editor (not defteri), tasks (görevler), "
	"calculator (hesap makinesi), calendar (takvim), paint (çizim), settings (ayarlar), chat (sohbet), browser (gezgin), studio, app, model (yapay zekâ), fetch. Use only the English names.\n"
	"- There are only int, static int, if, else, while, for, return, + - * / % < > <= >= == != && || ! and ?:. No other function, no array, no pointer, no #include, no main.\n"
	"- Never divide by a number that can be 0. Never leave a program without a chance.\n"
	"Example for the wish \"the window I use first, the model last\":\n"
	"```c\nint order() {\n  if (front) return 30;\n  if (is(\"model\")) return -30;\n  return 0;\n}\n```\n"
	"Example for the wish \"small programs a little earlier, and each runs for 20 ms\":\n"
	"```c\nint order() {\n  int points = 0;\n  if (memory < 10) points += 15;\n  return points;\n}\n\nint slice() {\n  return 20;\n}\n```\n"
	"Example for the wish \"the longer it has waited the earlier, but heavy workers late\":\n"
	"```c\nint order() {\n  int points = waited / 2;\n  if (ran > 5000) points -= 40;\n  return points;\n}\n```\n"
	"Do what the wish says and no more: no program that it does not name. Answer with one code block and nothing else.\n\nThe wish: ";

// The same for the speed of the network. The words of the wish decide which of the two the model
// sees: with both in one text it wrote the wrong function for three of four wishes.
static const char PACE_RULES[] =
	"You write a small part of the kernel of Sense, an operating system. It decides how fast each program may use the network. "
	"Write it in a very small C with these rules:\n"
	"- Write exactly one function, int pace(). The kernel calls it for each program that uses the network. It returns how many KB a second this program may move. 0 means no limit. 1 MB is 1024 KB.\n"
	"- These numbers are given, use them by name and never change or declare them: front (1 if the person works in its window), "
	"moved (KB that this program has moved in all), busy (KB a second that all other programs move now), now (ms since the start).\n"
	"- is(\"browser\") is 1 for the program of that name. The names: browser (gezgin), fetch (a download, indirme), app, install, model. Use only the English names.\n"
	"- There are only int, static int, if, else, while, for, return, + - * / % < > <= >= == != && || ! and ?:. No other function, no array, no pointer, no #include, no main.\n"
	"Example for the wish \"what I do not look at must not slow down my internet\":\n"
	"```c\nint pace() {\n  if (!front && busy > 0) return 50;\n  return 0;\n}\n```\n"
	"Example for the wish \"apps get at most 2 MB a second\":\n"
	"```c\nint pace() {\n  if (is(\"app\")) return 2048;\n  return 0;\n}\n```\n"
	"Example for the wish \"whoever has moved 5 MB goes on with 100 KB a second\":\n"
	"```c\nint pace() {\n  if (moved > 5 * 1024) return 100;\n  return 0;\n}\n```\n"
	"Do what the wish says and no more: no program that it does not name. Answer with one code block and nothing else.\n\nThe wish: ";

static int about_network(const char *wish)
{
	static const char *const W[] = {"internet", "network", "download", "upload", "bandwidth", "indir", "a second", "per second", "saniyede", " kb", "kb/s", "mb/s"};
	char f[300];
	mind_fold(wish, f, sizeof f);
	for (int i = 0; i < LEN(W); i++)
		if (strstr(f, W[i]))
			return 1;
	return 0;
}

// A part that can only answer 0 would be taken by the kernel, and would do nothing.
static int does_nothing(const struct sz_part *p)
{
	for (u32 i = 0; i < p->n; i++)
		if (((p->code[i] & 0xFF) == P_NUM && p->code[i] >> 8) || (p->code[i] & 0xFF) == P_IN)
			return 0;
	return 1;
}

// The code of an answer: what stands between ``` and ```, or all of it.
static char *code_of(char *t)
{
	char *s = strstr(t, "```"), *e;
	if (!s)
		return t;
	while (*s && *s != '\n')
		s++;
	if ((e = strstr(s, "```")))
		*e = 0;
	return s;
}

// The model writes a part of the kernel, and has four attempts. It sees only what the
// compiler or the kernel said against the last one: when it saw its old code as well, it
// wrote the same code again.
// The raw form is for the card in the chat: each piece begins with a byte 1 and a letter.
static int kernel_write(const char *wish, int raw)
{
	static char ask[6000], reply[4000];
	static struct sz_part p;
	struct zeka z = {0};
	struct sz_stat st;
	int lang = lang_get();
	if (!zeka_there())
		return eprint("%s\n", L("Sense zekâ modeli olmadan başlatıldı")), 1;
	int pace = about_network(wish);
	const char *rules = pace ? PACE_RULES : PART_RULES;
	fmt(ask, sizeof ask, "%s%s", rules, wish);
	for (int k = 0; k < 4; k++) {
		int n = 0, line = 0;
		char why[200], path[64];
		print("%s", raw ? "\001W" : k ? L("Düzeltiyor...\n") : L("Yazıyor...\n"));
		zeka_ask(&z, (const char *[]){ask, NULL}, 500, k * 30);
		while (z.busy && n < (int)sizeof reply - 66)
			n += zeka_read(&z, reply + n, 300);
		reply[n] = 0;
		if (z.trouble)
			return raw ? print("\001E%s\001F", L(z.trouble)) : eprint("%s\n", L(z.trouble)), 1;
		char *src = code_of(reply);
		const char *wrong = part_build(src, &p, &line), *stranger = NULL;
		i64 took = 0;
		if (!wrong && (p.pace == PART_NONE) == pace)
			wrong = pace ? N("bu istek için pace işlevi yazılmalı") : N("bu istek için order işlevi yazılmalı"), line = 1;
		if (!wrong && does_nothing(&p))
			wrong = N("bu kod hiçbir şey yapmıyor"), line = 1;
		for (u32 i = 0; !wrong && i < p.names && !stranger; i++) {
			fmt(path, sizeof path, "/programs/%s", p.name[i]);
			if (SYS(SYS_STAT, path, &st) < 0)
				stranger = p.name[i];
		}
		if (!wrong && !stranger) {
			strlcpy(p.title, wish, sizeof p.title);
			if ((took = SYS(SYS_PART, &p)) < 0)
				return fail("kernel", took);
		}
		while (*src == '\n')
			src++;
		print(raw ? "\001C%s" : "%s\n", src);
		if (!wrong && !stranger && !took)
			return raw ? print("\001K") : print(L("Parça çekirdeğe kondu, 8 saniye deneniyor\n")), 0;
		for (int l = lang;; l = 1) {  // For the person, and then in English for the model.
			lang_set(l);
			if (wrong)
				fmt(why, sizeof why, L("%d. satır: %s\n"), line, L(wrong));
			else if (stranger)
				fmt(why, sizeof why, L("Bu adda bir program yok: %s\n"), stranger);
			else
				fmt(why, sizeof why, L("Çekirdek bu parçayı almadı: %s\n"), part_fault((u32)took));
			if (l == lang)
				print("%s%s", raw ? "\001E" : "", why);
			if (l == 1)
				break;
		}
		lang_set(lang);
		fmt(ask, sizeof ask, "%s%s\n\nAnother programmer tried it and failed: %sDo it in a simpler way.", rules, wish, why);
	}
	if (raw)
		print("\001F");
	return 1;
}

// "kernel start FILE" says what will happen. With "yes" the file takes the place of the kernel that
// runs, without a restart, and an old one watches it. "kernel old" goes back at the next start.
static int kernel_next(int c, char **v)
{
	i64 e;
	if (!strcmp(v[1], "old")) {
		if (c != 2)
			return fail("kernel old", E_INVAL);
		e = SYS(SYS_NEXT, NEXT_DROP, 0);
		return e < 0 ? fail("kernel", e) : (print("%s\n", L("Sonraki açılışta eski çekirdek başlar")), 0);
	}
	if (c == 3) {
		u8 head[20] = {0};
		int f = open(v[2], O_READ);
		if (f < 0)
			return fail(v[2], f);
		read(f, head, sizeof head);
		close(f);
		if (memcmp(head, "\177ELF\2\1", 6) || head[16] != 2 || head[18] != 183)
			return eprint("%s\n", L("Bu dosya bir çekirdek değil")), 1;
		print(L("Açık programlar kapanır ve %s çekirdeği başlar. Donar ya da çökerse eskisi geri gelir. 20 saniye dayanırsa kalır.\nBaşlatmak için: kernel start %s yes\n"), v[2], v[2]);
		return 0;
	}
	if (c != 4 || strcmp(v[3], "yes"))
		return fail("kernel start FILE [yes] | kernel old", E_INVAL);
	e = SYS(SYS_NEXT, NEXT_START, v[2]);
	if (e == E_NOEXEC)
		return eprint("%s\n", L("Bu dosya bir çekirdek değil")), 1;
	if (e == E_PERM)
		return eprint("%s\n", L("Şimdi olmaz. Bir çekirdek deneniyorsa 20 saniye bekle")), 1;
	if (e == E_AGAIN)
		return eprint("%s\n", L("Bunun için en az iki işlemci gerekir, biri gözetler")), 1;
	return fail("kernel", e);
}

// Shows the part of the kernel that was written while the system runs, puts one in, or
// takes it out: "kernel", "kernel write WISH", "kernel try FILE", "kernel check FILE", "kernel off".
static int kernel(int c, char **v)
{
	static struct sz_part p;
	struct sz_rules now;
	i64 e;
	if (c > 1 && (!strcmp(v[1], "start") || !strcmp(v[1], "old")))
		return kernel_next(c, v);
	if (c == 1) {
		struct sz_next next;
		if ((e = SYS(SYS_RULE, 0, 0, &now)) < 0)
			return fail("kernel", e);
		if (SYS(SYS_NEXT, NEXT_LOOK, &next) >= 0 && next.state)
			print(next.state == NEXT_FAILED ? L("%s denendi ve tutmadı. Eski çekirdek geri geldi\n") : next.state == NEXT_KEPT ? L("%s çekirdeği kaldı, her açılışta o başlıyor\n") : L("%s çekirdeği deneniyor. Durursa eskisi geri gelir\n"), next.name);
		if (now.part && now.title[0])
			print("%s\n", now.title);
		if (now.state == RULE_DROPPED && now.fault)
			print(L("Son parça atıldı: %s\n"), part_fault(now.fault));
		else if (now.state == RULE_DROPPED && now.title[0])
			print(L("Son parça atıldı: öbür programları bekletti\n"));
		else
			print("%s\n", !now.part ? L("Çekirdekte sonradan yazılmış parça yok") : now.state == RULE_TRIAL ? L("Deneniyor") : now.paces ? L("Parça yerinde, internet hızını ayarlıyor") : L("Parça yerinde kaldı, kimseyi bekletmedi"));
		if (now.title[0] && (now.with_us || now.without_us))
			print(L("Programlar parçasız %u.%u ms, parçayla %u.%u ms bekledi\n"), now.without_us / 1000, now.without_us / 100 % 10, now.with_us / 1000, now.with_us / 100 % 10);
		return 0;
	}
	if (c == 2 && !strcmp(v[1], "off"))
		return (e = SYS(SYS_RULE, 0, 0, 0)) < 0 ? fail("kernel", e) : 0;
	if (c > 2 && !strcmp(v[1], "write")) {
		static char wish[300];
		int n = 0;
		int raw = !strcmp(v[2], "--raw");
		for (int i = 2 + raw; i < c; i++)
			n = MIN(n + fmt(wish + n, sizeof wish - (u64)n, n ? " %s" : "%s", v[i]), (int)sizeof wish - 1);
		return kernel_write(wish, raw);
	}
	if (c == 2 && !strcmp(v[1], "--raw")) {
		if ((e = SYS(SYS_RULE, 0, 0, &now)) < 0)
			return fail("kernel", e);
		print("%u %u %u %u %u %s\n", now.title[0] ? 1 : 0, now.state, now.paces, now.without_us, now.with_us, part_fault(now.fault));
		return 0;
	}
	int check = c == 3 && !strcmp(v[1], "check"), line;
	if (c != 3 || (!check && strcmp(v[1], "try")))
		return fail(L("örnek: kernel try /documents/order.c, ya da kernel off"), E_INVAL);
	char *src = read_file(v[2], NULL);
	if (!src)
		return fail(v[2], E_NOENT);
	const char *wrong = part_build(src, &p, &line);
	if (wrong) {
		print(L("%d. satır: %s\n"), line, L(wrong));
		return 1;
	}
	strlcpy(p.title, v[2], sizeof p.title);
	if (check)
		return print(L("%u adım, hatasız\n"), p.n), 0;
	if ((e = SYS(SYS_PART, &p)) < 0)
		return fail("kernel", e);
	if (e)
		return print(L("Çekirdek bu parçayı almadı: %s\n"), part_fault((u32)e)), 1;
	print(L("Parça çekirdeğe kondu, 8 saniye deneniyor\n"));
	return 0;
}

// Shows the rule for the order of programs, takes it away, or gives the kernel another.
static int rule(int c, char **v)
{
	static const char *const WHO[] = {"", "front", "waited", "memory"};
	struct sz_rules now;
	struct sz_rule r[RULE_LINES];
	int n = 0;
	i64 e;
	int brief = c == 2 && !strcmp(v[1], "state");  // For the chat: a digit for the state, and no lines of the rule.
	if (c == 1 || brief) {
		if ((e = SYS(SYS_RULE, 0, 0, &now)) < 0)
			return fail("rule", e);
		if (brief)
			print("%u", now.state);
		for (u32 i = 0; !brief && i < now.n; i++) {
			const struct sz_rule *l = &now.r[i];
			char more[16] = "";
			if (l->who >= RULE_WAITED)
				fmt(more, sizeof more, " %u", l->more);
			print("%s%s %s%d\n", l->who ? WHO[l->who] : l->name, more, l->points > 0 ? "+" : "", l->points);
		}
		print("%s\n", now.state == RULE_TRIAL ? L("Deneniyor") : now.state == RULE_KEPT ? L("Kural yerinde kaldı, kimseyi bekletmedi") :
			       now.state == RULE_DROPPED ? L("Son kural zarar verdiği için kaldırıldı") : L("Kural yok"));
		if (now.with_us || now.without_us)
			print(L("Öbür programlar kuralsız %u.%u ms, kurallı %u.%u ms bekledi\n"), now.without_us / 1000, now.without_us / 100 % 10, now.with_us / 1000, now.with_us / 100 % 10);
		return 0;
	}
	if (c == 2 && !strcmp(v[1], "off"))
		return (e = SYS(SYS_RULE, 0, 0, 0)) < 0 ? fail("rule", e) : 0;
	for (int i = 1, k; i < c; i += k)
		if (n == RULE_LINES || !(k = rule_line(c - i, v + i, &r[n++])))
			return fail(L("örnek: rule front +20 model -30, ya da rule off"), E_INVAL);
	return (e = SYS(SYS_RULE, r, n, 0)) < 0 ? fail("rule", e) : 0;
}

static int language(int c, char **v)
{
	struct settings s = settings_load();
	if (c != 2 || (strcmp(v[1], "tr") && strcmp(v[1], "en")))
		return fail(L("lang tr ya da lang en"), E_INVAL);
	s.lang = !strcmp(v[1], "en");
	int e = settings_save(s);
	return e < 0 ? fail(v[1], e) : 0;
}

// "install FILE" only says what the program wants. "install FILE yes" installs it, and so does the text
// that was said, so that the assistant can only install what the person has seen.
static int install(int c, char **v)
{
	struct sz_install in;
	char s[300], p[PATH_MAX];
	int e;
	if (c == 1) {
		for (e = 0; SYS(SYS_INSTALL, INSTALL_LIST, 0, &in, e) >= 0; e++)
			install_words(&in, s, sizeof s), print("%-14s %s\n", in.name, s);
		return e ? 0 : (print("%s\n", L("Kurulu program yok")), 0);
	}
	if (c == 3 && !strcmp(v[1], "drop")) {
		fmt(p, sizeof p, "/programs/%s", v[2]);
		e = (int)SYS(SYS_INSTALL, INSTALL_DROP, p);
		return e < 0 ? fail(v[2], e) : (print(L("%s kaldırıldı\n"), v[2]), 0);
	}
	if (c > 3)
		return fail("install FILE [yes] | drop NAME", E_INVAL);
	if ((e = (int)SYS(SYS_INSTALL, INSTALL_LOOK, v[1], &in)) < 0)
		return fail(v[1], e);
	install_words(&in, s, sizeof s);
	if (c == 2)
		return print("%s: %s\n", in.name, s), print(L("Kurmak için: install %s yes\n"), v[1]), 0;
	if (strcmp(v[2], "yes") && strcmp(v[2], s))
		return fail(v[1], E_AGAIN);
	if ((e = (int)SYS(SYS_INSTALL, INSTALL_ADD, v[1], &in)) < 0)
		return fail(v[1], e);
	print(L("%s kuruldu: %s\n"), in.name, s);
	return 0;
}

// The ready views of the chat, as text: view table FILE, view chart FILE, view compare FILE FILE.
static int view(int c, char **v)
{
	static struct view w;
	char s[200];
	const char *t[2] = {"", ""};
	w.kind = c == 4 && !strcmp(v[1], "compare") ? VIEW_COMPARE : c == 3 && !strcmp(v[1], "table") ? VIEW_TABLE : c == 3 && !strcmp(v[1], "chart") ? VIEW_CHART : VIEW_NONE;
	if (!w.kind)
		return fail("view table|chart FILE, view compare FILE FILE", E_INVAL);
	for (int i = 0; i < c - 2; i++) {
		u64 n = 0;
		char *d = read_file(v[i + 2], &n);
		if (!d)
			return fail(v[i + 2], E_NOENT);
		t[i] = d;
		strlcpy(w.file[i], v[i + 2], PATH_MAX);
	}
	if (w.kind == VIEW_COMPARE)
		view_compare(&w, t[0], t[1]);
	else
		view_numbers(&w, t[0], w.kind == VIEW_CHART, lang_get());
	view_head(&w, s, sizeof s);
	print("%s\n", s);
	for (int i = 0; i < w.nrows && !w.error[0]; i++) {
		int how = w.row[i].how;
		if (how == ROW_FOLD)
			print("\033[90m  "), print(L("%d aynı satır"), w.row[i].n), print("\033[0m\n");
		else if (w.kind == VIEW_COMPARE && how == ROW_SAME)
			print("  %s\n", w.row[i].a);
		else if (w.kind != VIEW_COMPARE)
			print("  %-28s %s\n", w.row[i].a, w.row[i].b);
		else {
			if (how != ROW_ADDED)
				print("\033[31m- %s\033[0m\n", w.row[i].a);
			if (how != ROW_REMOVED)
				print("\033[32m+ %s\033[0m\n", w.row[i].b);
		}
	}
	if (w.kind == VIEW_TABLE && w.lines > 1 && w.one_unit && !w.error[0])
		print("  %-28s %s\n", L("Toplam"), w.total);
	view_note(&w, s, sizeof s);
	if (s[0])
		print("%s\n", s);
	return w.error[0] != 0;
}

static int habits(int c, char **v)
{
	int e;
	char *log = read_file(HABITS, NULL);
	int off = log && !strcmp(log, HABIT_OFF);
	if (c == 2 && (!strcmp(v[1], "clear") || !strcmp(v[1], "on") || !strcmp(v[1], "off"))) {
		// An empty list stays off if it was off. The kernel keeps no version of it, see NO_PAST in kernel/fs.c.
		int stop = !strcmp(v[1], "off") || (off && strcmp(v[1], "on"));
		if (!strcmp(v[1], "on") && !off)
			return 0;
		e = log ? (int)SYS(SYS_REMOVE, HABITS) : 0;
		if (e >= 0 && stop)
			e = write_file(HABITS, HABIT_OFF, sizeof HABIT_OFF - 1);
		if (e < 0)
			return fail(HABITS, e);
		print("%s\n", stop ? L("Alışkanlık listesi boş ve kapalı") : L("Alışkanlık listesi boş"));
		return 0;
	}
	int raw = c == 2 && !strcmp(v[1], "--raw");  // For the card in the chat.
	if (raw)
		print("%s\n", off ? "off" : "on");
	if (raw && (!log || off))
		return 0;
	if (c != 1 && !raw)
		return fail("habits [clear|off|on]", E_INVAL);
	if (!log || off)
		return print("%s\n", off ? L("Alışkanlık listesi boş ve kapalı") : L("Alışkanlık listesi boş")), 0;
	static struct habit h[10];
	struct sz_time t;
	SYS(SYS_TIME, &t);
	int k = habits_rank(log, t.unix_s, date_of(t.unix_s).hour, "", h, LEN(h));
	for (int i = 0; i < k; i++)
		print(raw ? "%d %s\n" : "%4d  %s\n", h[i].times, h[i].what);
	if (raw)
		return 0;
	print(L("Bütün liste: cat %s. Silmek için: habits clear, kapatmak için: habits off\n"), HABITS);
	return 0;
}

// Opens a file with the program for its kind, which then sees this one file and no other.
static int open_(int c, char **v)
{
	struct sz_stat st;
	char p[PATH_MAX];
	if (c != 2)
		return fail("open", E_INVAL);
	int e = stat(v[1], &st);
	if (e < 0)
		return fail(v[1], e);
	if (st.kind == KIND_DIR)
		return fail(v[1], E_ISDIR);
	const char *with = opener(v[1]);
	fmt(p, sizeof p, "/programs/%s", with);
	e = spawn(p, (const char *[]){with, v[1], NULL}, (int[]){-1, -1, -1}, SPAWN_DETACH);
	return e < 0 ? fail(v[1], e) : 0;
}

int main(int c, char **v)
{
	static const struct { const char *name; int (*run)(int, char **); } T[] = {
		{"ls", ls}, {"cat", cat}, {"echo", echo}, {"mv", mv}, {"cp", cp}, {"history", history}, {"remind", remind}, {"try", try_}, {"ghost", ghost}, {"moment", moment}, {"trail", trail}, {"install", install}, {"view", view}, {"habits", habits}, {"open", open_},
		{"restore", restore}, {"ps", ps}, {"events", events}, {"rule", rule}, {"kernel", kernel}, {"kill", stop}, {"status", status}, {"date", date_}, {"grep", grep},
		{"ask", ask_for}, {"off", off}, {"lock", lock}, {"help", help}, {"lang", language}, {"rights", rights}, {"tell", tell}, {"find", find}, {"index", index_}, {"write", write_}, {"append", append},
	};
	const char *name = v[0];
	if (!strcmp(name, "rm"))
		return each(c, v, SYS_REMOVE);
	if (!strcmp(name, "mkdir"))
		return each(c, v, SYS_MKDIR);
	for (int i = 0; i < LEN(T); i++)
		if (!strcmp(T[i].name, name))
			return T[i].run(c, v);
	return fail(v[0], E_NOENT);
}
