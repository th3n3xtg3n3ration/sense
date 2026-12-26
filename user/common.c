// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The language of the texts, the settings that programs share, and reminders.
#include "sense.h"

#define FILE_SETTINGS "/settings/settings.txt"
#define FILE_REMIND "/settings/reminders.txt"

static const char *const EN[][2] = {
#include "en.h"
};
static int lang = -1;

void lang_set(int l) { lang = l; }

int lang_get(void)
{
	if (lang < 0)
		lang = settings_load().lang;
	return lang;
}

static u32 hash(const char *s)
{
	u32 h = 2166136261u;
	while (*s)
		h = (h ^ (u8)*s++) * 16777619u;
	return h ^ h >> 15;
}

const char *L(const char *tr)
{
	static short slot[1024];
	if (!lang_get())
		return tr;
	if (!slot[hash(EN[0][0]) % 1024])
		for (int i = 0; i < LEN(EN); i++) {
			u32 h = hash(EN[i][0]);
			while (slot[h % 1024])
				h++;
			slot[h % 1024] = (short)(i + 1);
		}
	for (u32 h = hash(tr); slot[h % 1024]; h++)
		if (!strcmp(EN[slot[h % 1024] - 1][0], tr))
			return EN[slot[h % 1024] - 1][1];
	return tr;
}

const char *opener(const char *path)
{
	static const struct { const char *end, *with; } T[] = {{".bmp", "paint"}, {".js", "app"}, {".wav", "play"}, {".png", "picture"}, {".jpg", "picture"}, {".jpeg", "picture"}};
	u64 n = strlen(path);
	for (int i = 0; i < LEN(T); i++) {
		u64 k = strlen(T[i].end), same = 0;
		while (n > k && same < k && (path[n - k + same] | 32) == (T[i].end[same] | 32))
			same++;
		if (same == k)
			return T[i].with;
	}
	return "editor";
}

// The kinds of fault, as the events and the desktop's notice tell them.
static const char *const FAULTS[] = {N("olmayan kodu çalıştırdı"), N("kendisine ait olmayan belleğe dokundu"),
	N("hizasız bir adres kullandı"), N("kendini durdurdu"), N("bilinmeyen bir komut çalıştırdı"), N("yasak bir şey yaptı")};

const char *fault_text(u32 sub) { return L(FAULTS[MIN(sub, LEN(FAULTS) - 1)]); }

static const char *const KEYS[] = {"english", "dark", "us_keyboard", "wallpaper", "suggest", "sound"};

struct settings settings_load(void)
{
	struct settings s = {1, 1, 0, 0, 1, 6};
	int *v[] = {&s.lang, &s.dark, &s.us_keys, &s.wall, &s.suggest, &s.sound}, max[] = {1, 1, 1, 3, 1, SOUND_STEPS};
	char *t = read_file(FILE_SETTINGS, NULL);
	for (int i = 0; t && i < LEN(KEYS); i++) {
		char *p = strstr(t, KEYS[i]);
		int c = p ? p[strlen(KEYS[i])] == ' ' ? p[strlen(KEYS[i]) + 1] - '0' : -1 : -1;
		if (c >= 0 && c <= max[i])
			*v[i] = c;
	}
	free(t);
	return s;
}

int settings_save(struct settings s)
{
	char b[120];
	int n = fmt(b, sizeof b, "english %d\ndark %d\nus_keyboard %d\nwallpaper %d\nsuggest %d\nsound %d\n", s.lang, s.dark, s.us_keys, s.wall, s.suggest, s.sound);
	return write_file(FILE_SETTINGS, b, (u64)n);
}

void rights_text(char *out, u64 n, u32 r)
{
	static const struct { u32 bit; const char *text; } T[] = {
		{R_WRITE, N("bütün dosyalar")}, {R_READ, N("bütün dosyaları okuma")}, {R_DOCS, N("Belgeler")}, {R_SET, N("ayarlar")},
		{R_FILE, N("birlikte açılan dosya")}, {R_CLIP, N("pano")}, {R_PROCS, N("süreç listesi")}, {R_KILL, N("program durdurma")},
		{R_POWER, N("bilgisayarı kapatma")}, {R_DESK, N("bütün ekran")}, {R_LAUNCH, N("program açma")},
		{R_NET, N("internet")}, {R_RULE, N("çekirdeğe kural verme")}, {R_LOCK, N("kilit ekranını gösterme")},
		{R_HOME, N("evdeki bilgisayarlar")},
	};
	if (r & R_WRITE)  // The others are in it.
		r &= ~(u32)(R_READ | R_DOCS | R_SET | R_FILE);
	int k = 0;
	fmt(out, n, "%s", L("özel izni yok"));
	for (int i = 0; i < LEN(T); i++)
		if (r & T[i].bit)
			k += fmt(out + k, n - (u64)k, "%s%s", k ? ", " : "", L(T[i].text));
}

static u64 newest(const char *path)
{
	struct sz_version v;
	return SYS(SYS_HISTORY, path, &v, 1) > 0 ? v.seq : 0;
}

u64 settings_version(void) { return newest(FILE_SETTINGS); }
u64 reminders_version(void) { return newest(FILE_REMIND); }

int reminder_add(u64 when, const char *text)
{
	char b[200];
	int n = fmt(b, sizeof b, "%lu %s\n", when, text), fd = open(FILE_REMIND, O_WRITE | O_APPEND);
	if (fd < 0)
		return fd;
	i64 r = write(fd, b, (u64)MIN(n, (int)sizeof b - 1));
	int c = close(fd);
	return r < 0 ? (int)r : c;
}

// Takes one reminder whose time has come out of the file. `next` gets the time
// of the nearest one that is still to come, or zero.
int reminder_due(u64 now, char *text, u64 n, u64 *next)
{
	char *t = read_file(FILE_REMIND, NULL);
	int found = 0;
	*next = 0;
	for (char *p = t; p && *p;) {
		char *line = p;
		u64 when = 0;
		while (*p >= '0' && *p <= '9')
			when = when * 10 + (u64)(*p++ - '0');
		char *e = strchr(p, '\n');
		e = e ? e : p + strlen(p);
		if (when <= now && !found) {
			u64 k = (u64)(e - p);
			p += k > 0, k -= k > 0;
			strlcpy(text, p, MIN(n, k + 1));
			memmove(line, *e ? e + 1 : e, strlen(*e ? e + 1 : e) + 1);
			p = line, found = 1;
			continue;
		}
		if (!*next || when < *next)
			*next = when;
		p = *e ? e + 1 : e;
	}
	if (found)
		write_file(FILE_REMIND, t, strlen(t));
	free(t);
	return found;
}

// Prints what a layer would change. The number of changes.
int layer_print(int layer)
{
	struct sz_change ch;
	char a[32], b[32];
	int n = 0;
	for (; SYS(SYS_LAYER, LAYER_LIST, layer, n, &ch) >= 0; n++) {
		size_text(a, sizeof a, ch.old_size), size_text(b, sizeof b, ch.size);
		if (ch.after == KIND_NONE)
			print(L("  silinir   %s\n"), ch.path);
		else if (ch.after == KIND_DIR)
			print(L("  yeni      %s, klasör\n"), ch.path);
		else if (ch.before == KIND_NONE)
			print(L("  yeni      %s, %s\n"), ch.path, b);
		else
			print(L("  değişir   %s, %s yerine %s\n"), ch.path, a, b);
	}
	if (!n)
		print("%s", L("Hiçbir dosya değişmez.\n"));
	return n;
}

void because(const char *sentence)
{
	char t[500];
	strlcpy(t, sentence, sizeof t);
	SYS(SYS_CAUSE, t);
}

void trail_words(const struct sz_trace *t, char *where, char *what, int max)
{
	char out[24], in[24];
	if (t->text[0])
		strlcpy(where, t->text, PATH_MAX);
	else
		fmt(where, PATH_MAX, "%u.%u.%u.%u", t->ip >> 24, t->ip >> 16 & 255, t->ip >> 8 & 255, t->ip & 255);
	if (t->kind == TRAIL_NET) {
		size_text(out, sizeof out, t->out), size_text(in, sizeof in, t->in);
		fmt(what, (u64)max, L("%s adresine %s gönderdi, %s aldı"), where, out, in);
		return;
	}
	const char *how = t->kind == TRAIL_READ ? L("okudu: %s") : t->kind == TRAIL_WRITE ? L("yazdı: %s") : t->kind == TRAIL_REMOVE ? L("kaldırdı: %s") : L("buraya taşıdı: %s");
	fmt(what, (u64)max, how, where);
}

int limit_of_program(const char *name, struct sz_limit *out)
{
	for (int i = 0; SYS(SYS_LIMIT, LIMIT_LIST, out, i) >= 0; i++)
		if (!strcmp(out->name, name))
			return 1;
	memset(out, 0, sizeof *out);
	strlcpy(out->name, name, sizeof out->name);
	return 0;
}

int limit_line(struct sz_limit *l, const char *what, const char *how)
{
	static const struct { const char *word; u32 off; } W[] = {{"net", OFF_NET}, {"documents", OFF_DOCS}, {"write", OFF_WRITE}, {"clipboard", OFF_CLIP}};
	int no = !strcmp(how, "no"), yes = !strcmp(how, "yes");
	if (!strcmp(what, "all") && yes) {
		l->off = l->mb = 0, l->host[0] = 0;
		return 1;
	}
	if (!strcmp(what, "memory")) {
		u32 mb = 0;
		for (const char *p = how; !yes && *p; p++) {
			if (*p < '0' || *p > '9' || mb > 9999)
				return 0;
			mb = mb * 10 + (u32)(*p - '0');
		}
		if (!yes && mb < 8)  // With less than that no window opens.
			return 0;
		l->mb = mb;
		return 1;
	}
	for (int i = 0; i < LEN(W); i++) {
		if (strcmp(what, W[i].word))
			continue;
		if (yes || no) {
			l->off = no ? l->off | W[i].off : l->off & ~W[i].off;
			if (W[i].off == OFF_NET && yes)
				l->host[0] = 0;
			return 1;
		}
		if (W[i].off != OFF_NET || !strchr(how, '.') || strlen(how) >= sizeof l->host)
			return 0;
		for (const char *p = how; *p; p++)
			if (!(*p == '.' || *p == '-' || (*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z')))
				return 0;
		strlcpy(l->host, how, sizeof l->host), l->off &= ~(u32)OFF_NET;
		return 1;
	}
	return 0;
}

void limit_words(const struct sz_limit *l, char *out, int max)
{
	int k = 0;
	char s[128];
	out[0] = 0;
#define ADD(...) (fmt(s, sizeof s, __VA_ARGS__), k += fmt(out + MIN(k, max - 1), (u64)(max - MIN(k, max - 1)), "%s%s", k ? ", " : "", s))
	if (l->off & OFF_NET)
		ADD("%s", L("internete çıkamaz"));
	else if (l->host[0])
		ADD(L("internette yalnız %s ile konuşur"), l->host);
	if (l->off & OFF_DOCS)
		ADD("%s", L("belgelerine dokunamaz"));
	if (l->off & OFF_WRITE)
		ADD("%s", L("dosya değiştiremez"));
	if (l->off & OFF_CLIP)
		ADD("%s", L("panoyu kullanamaz"));
	if (l->mb)
		ADD(L("en çok %u MB bellek kullanır"), l->mb);
#undef ADD
}

int installed_program(const char *name, struct sz_install *out)
{
	for (int i = 0; SYS(SYS_INSTALL, INSTALL_LIST, 0, out, i) >= 0; i++)
		if (!strcmp(out->name, name))
			return 1;
	return 0;
}

void install_words(const struct sz_install *in, char *out, int max)
{
	int k = 0;
	char s[128];
#define ADD(...) (fmt(s, sizeof s, __VA_ARGS__), k += fmt(out + MIN(k, max - 1), (u64)(max - MIN(k, max - 1)), "%s%s", k ? ", " : "", s))
	if (in->host[0])
		ADD(L("internette yalnız %s ile konuşur"), in->host);
	else
		ADD("%s", L("internete çıkamaz"));
	if (!(in->rights & R_DOCS))
		ADD("%s", L("yalnız senin açtığın dosyayı görür"));
	else
		ADD("%s", in->off & OFF_WRITE ? L("belgelerini okur") : L("belgelerini okur ve değiştirir"));
	if (in->rights & R_CLIP)
		ADD("%s", L("panoyu kullanır"));
	ADD(L("en çok %u MB bellek kullanır"), in->mb);
#undef ADD
}
