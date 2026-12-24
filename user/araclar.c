// The small commands of the shell, all in one program. The name that it is
// started with tells which one to be.
#include "ask.h"

static int fail(const char *what, i64 e)
{
	eprint("%s: %s\n", what, error_text(e));
	return 1;
}

static int ls(int c, char **v)
{
	struct sz_stat st;
	const char *dir = c > 1 ? v[1] : ".";
	char s[32];
	int e = 0;
	for (int i = 0; (e = (int)SYS(SYS_LIST, dir, i, &st)) >= 0; i++) {
		struct date d = date_of(st.mtime);
		if (st.kind == KIND_DIR)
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

static int gecmis(int c, char **v)
{
	struct sz_version h[32];
	if (c != 2)
		return fail(L("geçmiş DOSYA"), E_INVAL);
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

static int geri(int c, char **v)
{
	struct sz_version h[32];
	if (c < 2)
		return fail(L("geri DOSYA [SÜRÜM]"), E_INVAL);
	u64 want = c > 2 ? number(v[2]) : 0;
	i64 n = SYS(SYS_HISTORY, v[1], h, 32);
	for (i64 i = 1; i < n && !want; i++)
		if (h[i].kind == KIND_FILE)
			want = h[i].seq;
	i64 e = n < 0 ? n : want ? SYS(SYS_RESTORE, v[1], want) : E_NOENT;
	return e < 0 ? fail(v[1], e) : (print(L("%s geri geldi\n"), v[1]), 0);
}

static int surec(int c, char **v)
{
	static const char *const st[] = {"", N("hazır"), N("çalışıyor"), N("bekliyor"), N("bitti")};
	static struct sz_proc p[64];
	(void)c, (void)v;
	i64 n = SYS(SYS_PROCS, p, 64);
	print("%4s  %-14s %-10s %9s %10s\n", L("no"), L("ad"), L("durum"), L("bellek"), L("işlemci"));
	for (i64 i = 0; i < n; i++)
		print("%4d  %-14s %-10s %6u KB %7lu ms\n", p[i].pid, p[i].name, L(st[p[i].state]), p[i].pages * 4, p[i].cpu_us / 1000);
	return 0;
}

static int oldur(int c, char **v)
{
	static struct sz_proc p[64];
	i64 n = SYS(SYS_PROCS, p, 64), done = 0;
	for (int k = 1; k < c; k++)
		for (i64 i = 0; i < n; i++)
			if (!strcmp(p[i].name, v[k]) || (number(v[k]) && number(v[k]) == (u64)p[i].pid))
				done += SYS(SYS_KILL, p[i].pid) >= 0;
	return done ? 0 : fail(L("öldür NO ya da AD"), E_NOENT);
}

static int durum(int c, char **v)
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

static int tarih(int c, char **v)
{
	struct date d = today();
	(void)c, (void)v;
	print("%d %s %d %s %02d:%02d:%02d\n", d.day, L(MONTHS[d.month - 1]), d.year, L(DAYS[d.weekday]), d.hour, d.minute, d.second);
	return 0;
}

static int ara(int c, char **v)
{
	static char l[4096];
	int n = 0, found = 0, in = c > 2 ? open(v[2], O_READ) : 0;
	char ch;
	if (c < 2 || in < 0)
		return fail(L("ara SÖZ [DOSYA]"), in < 0 ? in : E_INVAL);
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

static int sor(int c, char **v)
{
	char q[256];
	struct item it[6];
	int n = 0, e;
	q[0] = 0;
	for (int i = 1; i < c && n < 255; i++)
		n += fmt(q + n, sizeof q - (u64)n, "%s%s", i > 1 ? " " : "", v[i]);
	int k = ask(q, it, LEN(it));
	if (k && it[k - 1].kind == ASK_CHAT)  // The chat needs a window.
		k--;
	if (!k) {
		print(L("Bunu anlamadım. Örnek: sor saat kaç\n"));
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
		const char *app = it[0].kind == ASK_APP ? it[0].arg : "not";
		fmt(p, sizeof p, "/program/%s", app);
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
		char m[96];
		fmt(m, sizeof m, L("%02d:%02d olunca haber vereceğim"), d.hour, d.minute);
		print("%s\n", m);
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
		print(L("%s: bunun için kapat ya da kapat yeniden yaz\n"), it[0].label);
		break;
	case ASK_THEME: case ASK_CLOSE:
		print(L("%s: bunu masaüstünden iste (Ctrl+Boşluk)\n"), it[0].label);
		break;
	default:
		print("%s\n", it[0].label);
	}
	return 0;
}

static int kapat(int c, char **v)
{
	return SYS(SYS_POWER, c > 1 && (!strcmp(v[1], "yeniden") || !strcmp(v[1], "restart")) ? POWER_REBOOT : POWER_OFF) < 0;
}

static int izin(int c, char **v)
{
	struct sz_stat st;
	char s[300], p[PATH_MAX];
	if (c > 1) {
		fmt(p, sizeof p, "/program/%s", v[1]);
		int e = stat(p, &st);
		if (e < 0)
			return fail(v[1], e);
		rights_text(s, sizeof s, st.rights);
		print("%s: %s\n", st.name, s);
		return 0;
	}
	for (int i = 0; SYS(SYS_LIST, "/program", i, &st) >= 0; i++) {
		rights_text(s, sizeof s, st.rights);
		print("%-10s %s\n", st.name, s);
	}
	return 0;
}

static int yardim(int c, char **v)
{
	(void)c, (void)v;
	print("%s", L("Dosyalar   ls, cat, cp, mv, rm, mkdir, cd, echo, ara SÖZ DOSYA\n"));
	print("%s", L("Geçmiş     geçmiş DOSYA eski sürümleri gösterir, geri DOSYA [SÜRÜM] geri getirir\n"));
	print("%s", L("Sistem     süreç, öldür NO, izin PROGRAM, durum, tarih, dil tr, dil en, kapat, kapat yeniden\n"));
	print("%s", L("Yardımcı   sor SORU, örnek: sor not al: ekmek al\n"));
	print("%s", L("Birleştir  ls /program | ara ka      echo merhaba > /belgeler/a.txt\n"));
	print("%s", L("İnternet   getir ADRES, getir ADRES > /belgeler/a.txt, adres AD, ağ\n"));
	print("%s", L("Uygulama   dosyalar, not, terminal, görevler, hesap, takvim, çizim, yılan, gezgin, sohbet, ayarlar\n"));
	print("%s", L("Deneme     sınama sistemi dener, bozuk çökmeyi gösterir\n"));
	return 0;
}

static int dil(int c, char **v)
{
	struct settings s = settings_load();
	if (c != 2 || (strcmp(v[1], "tr") && strcmp(v[1], "en")))
		return fail(L("dil tr ya da dil en"), E_INVAL);
	s.lang = !strcmp(v[1], "en");
	int e = settings_save(s);
	return e < 0 ? fail(v[1], e) : 0;
}

int main(int c, char **v)
{
	// The Turkish names are written here without their marks, so that both ways
	// of typing them work.
	static const struct { const char *name, *en; int (*run)(int, char **); } T[] = {
		{"ls", "", ls}, {"cat", "", cat}, {"echo", "", echo}, {"mv", "", mv}, {"cp", "", cp},
		{"gecmis", "history", gecmis}, {"geri", "restore", geri}, {"surec", "ps", surec}, {"oldur", "kill", oldur},
		{"durum", "status", durum}, {"tarih", "date", tarih}, {"ara", "grep", ara}, {"sor", "ask", sor},
		{"kapat", "off", kapat}, {"yardim", "help", yardim}, {"dil", "lang", dil},
		{"izin", "rights", izin},
	};
	char name[64];
	mind_fold(v[0], name, sizeof name);
	if (!strcmp(name, "rm"))
		return each(c, v, SYS_REMOVE);
	if (!strcmp(name, "mkdir"))
		return each(c, v, SYS_MKDIR);
	for (int i = 0; i < LEN(T); i++)
		if (!strcmp(T[i].name, name) || !strcmp(T[i].en, name))
			return T[i].run(c, v);
	return fail(v[0], E_NOENT);
}
