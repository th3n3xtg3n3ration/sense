#include "ask.h"

const struct appinfo APPS[6] = {
	{"dosyalar", "Dosyalar", 1}, {"not", "Not Defteri", 2}, {"terminal", "Terminal", 0},
	{"gorevler", "Görevler", 3}, {"hesap", "Hesap Makinesi", 4}, {"yilan", "Yılan", 5},
};

static struct item *items;
static int count, room;

static struct item *add(int kind, int value, const char *arg)
{
	static struct item spare;
	struct item *i = count < room ? &items[count++] : &spare;
	memset(i, 0, sizeof *i);
	i->kind = kind, i->value = value;
	strlcpy(i->arg, arg, sizeof i->arg);
	return i;
}

static void add_app(const char *name)
{
	for (int i = 0; i < count; i++)
		if (items[i].kind == ASK_APP && !strcmp(items[i].arg, name))
			return;
	for (int i = 0; i < LEN(APPS); i++)
		if (!strcmp(APPS[i].name, name))
			fmt(add(ASK_APP, i, name)->label, 192, "%s uygulamasını aç", APPS[i].title);
}

static void find_files(const char *dir, const char *want, int depth)
{
	struct sz_stat st;
	char path[PATH_MAX], f[NAME_MAX];
	for (int i = 0; SYS(SYS_LIST, dir, i, &st) >= 0; i++) {
		if (!strcmp(dir, "/") && !strcmp(st.name, "program"))
			continue;
		if (fmt(path, sizeof path, "%s/%s", strcmp(dir, "/") ? dir : "", st.name) >= PATH_MAX)
			continue;
		mind_fold(st.name, f, sizeof f);
		if (st.kind == KIND_FILE && strstr(f, want))
			fmt(add(ASK_OPEN, 0, path)->label, 192, "%s dosyasını aç", path);
		if (st.kind == KIND_DIR && depth < 8)
			find_files(path, want, depth + 1);
	}
}

static void info(enum intent g)
{
	struct sz_info s;
	struct date d = today();
	char a[32], b[32], *l = add(ASK_INFO, 0, "")->label;
	SYS(SYS_INFO, &s);
	if (g == IN_saat) {
		fmt(l, 192, "Saat %02d:%02d", d.hour, d.minute);
	} else if (g == IN_tarih) {
		fmt(l, 192, "Bugün %d %s %d, %s", d.day, MONTHS[d.month - 1], d.year, DAYS[d.weekday]);
	} else if (g == IN_bellek) {
		size_text(a, sizeof a, s.mem_free), size_text(b, sizeof b, s.mem_total);
		fmt(l, 192, "%s bellek boş, toplam %s", a, b);
	} else if (g == IN_disk) {
		size_text(a, sizeof a, s.disk_total - s.disk_used), size_text(b, sizeof b, s.disk_total);
		fmt(l, 192, s.has_disk ? "Diskte %s yer var, toplam %s" : "Disk takılı değil", a, b);
	} else if (g == IN_sure) {
		u64 m = s.uptime_us / 60000000;
		fmt(l, 192, "%lu saat %lu dakikadır açık", m / 60, m % 60);
	} else {
		fmt(l, 192, "Uygulama açar, not alır, dosya bulur, hesap yapar, saati ve sistemin durumunu söylerim");
	}
}

static int has_letter(const char *s)
{
	for (; *s; s++)
		if ((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9'))
			return 1;
	return 0;
}

int ask(const char *q, struct item *out, int max)
{
	char f[256], sub[PATH_MAX], num[48];
	float p[IN_COUNT];
	double v;
	items = out, count = 0, room = max;
	while (*q == ' ')
		q++;
	mind_fold(q, f, sizeof f);
	if (!*q)
		return 0;
	int digits_only = 1;
	for (const char *c = q; *c; c++)
		digits_only &= (*c >= '0' && *c <= '9') || *c == ' ';
	if (!digits_only && calc(q, &v)) {
		number_text(num, sizeof num, v);
		fmt(add(ASK_CALC, 0, num)->label, 192, "= %s", num);
		return count;
	}
	enum intent g = mind_guess(q, p);
	switch (g) {
	case IN_hesap: case IN_terminal: case IN_dosyalar: case IN_not: case IN_gorevler: case IN_yilan:
		add_app(INTENT_NAMES[g]);
		break;
	case IN_notal:
		mind_subject(g, q, sub, sizeof sub);
		if (sub[0])
			fmt(add(ASK_NOTE, 0, sub)->label, 192, "Not al: %s", sub);
		break;
	case IN_bul:
		mind_subject(g, q, sub, sizeof sub);
		mind_fold(sub, f, sizeof f);
		if (has_letter(f))
			find_files("/", f, 0);
		if (!count)
			fmt(add(ASK_INFO, 0, "")->label, 192, "\"%s\" adında bir dosya bulamadım", sub);
		return count;
	case IN_koyu: case IN_acik:
		strlcpy(add(ASK_THEME, g == IN_koyu, "")->label, g == IN_koyu ? "Koyu temaya geç" : "Açık temaya geç", 192);
		break;
	case IN_kapat:
		strlcpy(add(ASK_POWER, POWER_OFF, "")->label, "Bilgisayarı kapat", 192);
		break;
	case IN_yeniden:
		strlcpy(add(ASK_POWER, POWER_REBOOT, "")->label, "Bilgisayarı yeniden başlat", 192);
		break;
	case IN_pencere:
		strlcpy(add(ASK_CLOSE, 0, "")->label, "Öndeki pencereyi kapat", 192);
		break;
	case IN_bilinmeyen: case IN_COUNT:
		break;
	default:
		info(g);
	}
	// The names of applications and files are found without the network too.
	for (int i = 0; i < LEN(APPS); i++) {
		char t[64];
		mind_fold(APPS[i].title, t, sizeof t);
		if (strlen(f) >= 2 && !strncmp(t, f, strlen(f)))
			add_app(APPS[i].name);
	}
	if (g == IN_bilinmeyen && strlen(f) >= 2 && has_letter(f))
		find_files("/", f, 0);
	return count;
}

int add_note(const char *s)
{
	int fd = open(NOTES, O_WRITE | O_APPEND);
	if (fd < 0)
		return fd;
	char b[300];
	struct date d = today();
	int n = fmt(b, sizeof b, "- %s  (%d %s %02d:%02d)\n", s, d.day, MONTHS[d.month - 1], d.hour, d.minute);
	i64 r = write(fd, b, (u64)MIN(n, (int)sizeof b - 1));
	int c = close(fd);
	return r < 0 ? (int)r : c;
}
