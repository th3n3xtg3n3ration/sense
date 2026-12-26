#include "ask.h"
#include "wish.h"
#include "http.h"

const struct appinfo APPS[11] = {
	{"studio", N("Studio"), 11, -1}, 	{"files", N("Dosyalar"), 1, IN_dosyalar}, {"editor", N("Not Defteri"), 2, IN_not}, {"terminal", N("Terminal"), 0, IN_terminal},
	{"tasks", N("Görevler"), 3, IN_gorevler}, {"calculator", N("Hesap Makinesi"), 4, IN_hesap}, {"calendar", N("Takvim"), 7, IN_takvim},
	{"paint", N("Çizim"), 6, IN_cizim},
	{"browser", N("Gezgin"), 10, IN_gezgin}, {"chat", N("Sohbet"), 9, -1}, {"settings", N("Ayarlar"), 8, IN_ayarlar},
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

static void add_app(int i)
{
	for (int k = 0; k < count; k++)
		if (items[k].kind == ASK_APP && items[k].value == i)
			return;
	fmt(add(ASK_APP, i, APPS[i].name)->label, 192, L("%s uygulamasını aç"), L(APPS[i].title));
}

static int number_word(const char *w)
{
	static const struct { const char *w; int n; } T[] = {
		{"bir", 1}, {"iki", 2}, {"uc", 3}, {"dort", 4}, {"bes", 5}, {"alti", 6}, {"yedi", 7}, {"sekiz", 8},
		{"dokuz", 9}, {"on", 10}, {"yirmi", 20}, {"otuz", 30}, {"kirk", 40}, {"elli", 50}, {"a", 1}, {"an", 1},
		{"one", 1}, {"two", 2}, {"three", 3}, {"four", 4}, {"five", 5}, {"six", 6}, {"seven", 7}, {"eight", 8},
		{"nine", 9}, {"ten", 10}, {"fifteen", 15}, {"twenty", 20}, {"thirty", 30}, {"forty", 40}, {"fifty", 50},
		{"half", -1}, {"yarim", -1},
	};
	int v = 0;
	if (*w >= '0' && *w <= '9') {
		for (; *w >= '0' && *w <= '9' && v < 100000; w++)
			v = v * 10 + *w - '0';
		return *w ? 0 : v;
	}
	for (int i = 0; i < LEN(T); i++)
		if (!strcmp(T[i].w, w))
			return T[i].n;
	return 0;
}

static int unit_of(const char *w)
{
	static const struct { const char *w; int s; } T[] = {{"saniye", 1}, {"sn", 1}, {"second", 1}, {"dakika", 60},
		{"dk", 60}, {"minute", 60}, {"min", 60}, {"saat", 3600}, {"hour", 3600}};
	for (int i = 0; i < LEN(T); i++)
		if (!strncmp(w, T[i].w, strlen(T[i].w)))
			return T[i].s;
	return 0;
}

#define MAXW 48
int ask_when(const char *q, int *seconds, char *rest, int max)
{
	const char *w[MAXW];
	int len[MAXW], n = 0, from = -1, to = -1;
	char f[MAXW][24];
	for (const char *p = q; *p && n < MAXW;) {
		while (*p == ' ')
			p++;
		if (!*p)
			break;
		w[n] = p;
		while (*p && *p != ' ')
			p++;
		len[n] = (int)(p - w[n]);
		char raw[24];
		int k = MIN(len[n], 23);
		memcpy(raw, w[n], (u64)k), raw[k] = 0;
		mind_fold(raw, f[n], 24);
		// The folding turns every digit into a zero, so keep plain numbers as they are.
		if (raw[0] >= '0' && raw[0] <= '9')
			strlcpy(f[n], raw, 24);
		n++;
	}
	*seconds = 0;
	// A time of the day: "10:30", "saat 9", "9 da", "at 9", "9 pm", and a word for the day or the part of it.
	int morrow = -1, evening = -1, hour = -1, minute = 0;
	for (int i = 0; i < n; i++) {
		if (!strcmp(f[i], "yarin") || !strcmp(f[i], "tomorrow"))
			morrow = i;
		else if (!strcmp(f[i], "aksam") || !strcmp(f[i], "tonight") || !strcmp(f[i], "pm"))
			evening = i;
	}
	for (int i = 0; i < n && hour < 0; i++) {
		static const char *const LOC[] = {"da", "de", "ta", "te"};
		const char *c = f[i], *next = i + 1 < n ? f[i + 1] : "", *prev = i ? f[i - 1] : "";
		int h = 0, d = 0, loc = 0, after = 0, saat = !strcmp(prev, "saat"), at = !strcmp(prev, "at");
		for (; *c >= '0' && *c <= '9' && d < 2; c++, d++)
			h = h * 10 + *c - '0';
		if (!d || h > 23 || (*c >= '0' && *c <= '9'))
			continue;
		if (*c == ':' && c[1] >= '0' && c[1] <= '5' && c[2] >= '0' && c[2] <= '9') {
			hour = h, minute = (c[1] - '0') * 10 + c[2] - '0', c += 3;
		}
		c += *c == '\'';
		for (int k = 0; k < LEN(LOC); k++)
			loc |= !strcmp(c, LOC[k]), after |= !strcmp(next, LOC[k]);
		int ampm = !strcmp(next, "am") || !strcmp(next, "pm");
		int end = !next[0] || ampm || !strcmp(next, "to") || !strcmp(next, "tomorrow") || !strcmp(next, "tonight");
		if (hour < 0 && ((!*c && !unit_of(next) && (saat || after || ampm || (at && end) || (i && morrow == i - 1) || (i && evening == i - 1))) || loc))
			hour = h;
		if (hour < 0)
			continue;
		from = i - (saat || at), to = i + (after || ampm);
	}
	if (hour < 0 && morrow >= 0) {  // Tomorrow, and no hour: in the morning, unless it is "in 5 minutes".
		int span = 0;
		for (int i = 0; i + 1 < n; i++)
			span |= number_word(f[i]) && unit_of(f[i + 1]);
		if (!span)
			hour = evening >= 0 ? 20 : 9, from = to = morrow;
	}
	if (hour >= 0) {
		struct date t = today();
		if (evening >= 0 && hour < 12 && hour)
			hour += 12;
		*seconds = ((hour * 60 + minute) - (t.hour * 60 + t.minute)) * 60 - t.second;
		if (morrow >= 0 || *seconds <= 0)
			*seconds += 86400;
	}
	for (int i = 0; i + 1 < n && from < 0; i++) {
		int v = number_word(f[i]), at = i + 1;
		if (v >= 10 && at + 1 < n && number_word(f[at]) > 0 && number_word(f[at]) < 10 && v % 10 == 0)
			v += number_word(f[at++]);
		if (v == -1 && at + 1 < n && (!strcmp(f[at], "an") || !strcmp(f[at], "a")))
			at++;
		int u = unit_of(f[at]);
		if (!v || !u || v > 86400 * 7 / u)
			continue;
		*seconds = v == -1 ? u / 2 : v * u;
		from = i, to = at;
	}
	if (from < 0 || *seconds <= 0)
		return 0;
	if (from && (!strcmp(f[from - 1], "in") || !strcmp(f[from - 1], "after")))
		from--;
	if (to + 1 < n && (!strcmp(f[to + 1], "sonra") || !strcmp(f[to + 1], "icinde") || !strcmp(f[to + 1], "later")))
		to++;
	int k = 0;
	for (int i = 0; i < n; i++)
		if ((i < from || i > to) && (hour < 0 || (i != morrow && i != evening)) && k + len[i] + 2 < max) {
			if (k)
				rest[k++] = ' ';
			memcpy(rest + k, w[i], (u64)len[i]);
			k += len[i];
		}
	rest[k] = 0;
	return 1;
}

static int wants_reminder(const char *folded)
{
	static const char *const W[] = {"hatirlat", "haber ver", "uyar", "alarm", "zamanlayici", "sayac", "remind", "timer", "wake me", "tell me"};
	for (int i = 0; i < LEN(W); i++)
		if (strstr(folded, W[i]))
			return 1;
	return 0;
}

static void find_files(const char *dir, const char *want, int depth)
{
	struct sz_stat st;
	char path[PATH_MAX], f[NAME_MAX];
	for (int i = 0; SYS(SYS_LIST, dir, i, &st) >= 0; i++) {
		if (!strcmp(dir, "/") && !strcmp(st.name, "programs"))
			continue;
		if (fmt(path, sizeof path, "%s/%s", strcmp(dir, "/") ? dir : "", st.name) >= PATH_MAX)
			continue;
		mind_fold(st.name, f, sizeof f);
		if (st.kind == KIND_FILE && strstr(f, want))
			fmt(add(ASK_OPEN, 0, path)->label, 192, L("%s dosyasını aç"), path);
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
		fmt(l, 192, L("Saat %02d:%02d"), d.hour, d.minute);
	} else if (g == IN_tarih) {
		fmt(l, 192, L("Bugün %d %s %d, %s"), d.day, L(MONTHS[d.month - 1]), d.year, L(DAYS[d.weekday]));
	} else if (g == IN_bellek) {
		size_text(a, sizeof a, s.mem_free), size_text(b, sizeof b, s.mem_total);
		fmt(l, 192, L("%s bellek boş, toplam %s"), a, b);
	} else if (g == IN_disk) {
		size_text(a, sizeof a, s.disk_total - s.disk_used), size_text(b, sizeof b, s.disk_total);
		fmt(l, 192, s.has_disk ? L("Diskte %s yer var, toplam %s") : L("Disk takılı değil"), a, b);
	} else if (g == IN_sure) {
		u64 m = s.uptime_us / 60000000;
		fmt(l, 192, L("%lu saat %lu dakikadır açık"), m / 60, m % 60);
	} else {
		fmt(l, 192, L("Uygulama açar, not alır, hatırlatır, dosya bulur, hesap yapar, sistemin durumunu söylerim"));
	}
}

static int has_letter(const char *s)
{
	for (; *s; s++)
		if ((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9'))
			return 1;
	return 0;
}

// "Remind me of the meeting" puts an ending on the word in Turkish: "toplantıyı". After a
// vowel it is a y and one more vowel, and it goes. Short words stay as they are, because
// there the y may be their own: "çayı" is "çay".
static void object_only(char *s)
{
	static const char *const END[] = {"yı", "yi", "yu", "yü"};
	u64 n = strlen(s);
	for (int i = 0; i < LEN(END); i++) {
		u64 l = strlen(END[i]);
		int letters = 0;
		if (n <= l || strcmp(s + n - l, END[i]))
			continue;
		for (const char *p = s + n - l; p > s && p[-1] != ' '; p--)
			letters += (p[-1] & 0xC0) != 0x80;
		if (letters >= 5)
			s[n - l] = 0;
		return;
	}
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
	if (!strncmp(f, "sohbet", 6) || !strcmp(f, "chat")) {
		add_app(10);
		return count;
	}
	// What changes files or programs is done in the chat, where its line has the way back.
	if (wish_files(q, sub, sizeof sub)) {
		fmt(add(ASK_CHAT, 0, q)->label, 192, L("Yap: %s"), q);
		return count;
	}
	// A new app is a wish for the studio.
	static const char *const MAKE[] = {"build ", "make me a", "make an app", "create a", "write an app", "uygulama yap", "uygulamasi yap", "oyunu yap", "oyun yap", "uygulama yaz"};
	for (int i = 0; i < LEN(MAKE); i++) {
		const char *at = strstr(f, MAKE[i]);
		if (at && (i > 4 || at == f)) {
			fmt(add(ASK_BUILD, 0, q)->label, 192, L("Studio'da yap: %s"), q);
			return count;
		}
	}
	// An address, unless there is a file of that name.
	struct url u;
	if (!strchr(q, ' ') && !url_parse(q, &u)) {
		find_files("/", f, 0);
		if (count < room)
			fmt(add(ASK_WEB, 0, q)->label, 192, L("Gezgin'de aç: %s"), u.host);
		return count;
	}
	// The first letters of an everyday wish are enough: "bel" and Enter shows the documents.
	static const char *const WISH[] = {N("Belgelerimde ne var?"), N("Koyu temaya geç"), N("Açık temaya geç"), N("Neler çalışıyor?"), N("Hatırlatıcılarım"), N("Bellek ne durumda?"), N("Temayı değiştir")};
	u64 typed = strlen(f);
	while (typed && f[typed - 1] == ' ')
		typed--;
	for (int i = 0; i < LEN(WISH) && typed >= 2; i++) {
		char t[80], tr[80];  // Turkish is understood in the English system as well.
		mind_fold(L(WISH[i]), t, sizeof t), mind_fold(WISH[i], tr, sizeof tr);
		if (((!strncmp(t, f, typed) && typed < strlen(t)) || (!strncmp(tr, f, typed) && typed < strlen(tr))) && count < room)
			strlcpy((i == 1 || i == 2 ? add(ASK_THEME, i == 1, "") : add(ASK_CHAT, 0, L(WISH[i])))->label, L(WISH[i]), 192);
	}
	int begun = count;
	enum intent g = mind_guess(q, p);
	if (begun && g != IN_notal && !strchr(q, ' '))  // Half a word says nothing to the network.
		g = IN_bilinmeyen;
	char rest[256];
	int secs;
	if (ask_when(q, &secs, rest, sizeof rest) && (g == IN_notal || wants_reminder(f))) {
		struct sz_time t;
		SYS(SYS_TIME, &t);
		struct date d = date_of(t.unix_s + (u64)secs);
		mind_subject(IN_notal, rest, sub, sizeof sub);
		object_only(sub);
		const char *what = sub[0] ? sub : L("Süre doldu");
		fmt(add(ASK_REMIND, secs, what)->label, 192, L("%02d:%02d olunca hatırlat: %s"), d.hour, d.minute, what);
		return count;
	}
	switch (g) {
	case IN_hesap: case IN_terminal: case IN_dosyalar: case IN_not: case IN_gorevler:
	case IN_takvim: case IN_cizim: case IN_ayarlar: case IN_gezgin:
		for (int i = 0; i < LEN(APPS); i++)
			if (APPS[i].intent == (int)g)
				add_app(i);
		break;
	case IN_yilan:  // There is no such game here, but the studio can write one.
		fmt(add(ASK_BUILD, 0, "a snake game")->label, 192, L("Studio'da yap: %s"), "a snake game");
		break;
	case IN_notal:
		mind_subject(g, q, sub, sizeof sub);
		if (sub[0])
			fmt(add(ASK_NOTE, 0, sub)->label, 192, L("Not al: %s"), sub);
		break;
	case IN_bul:
		mind_subject(g, q, sub, sizeof sub);
		mind_fold(sub, f, sizeof f);
		if (has_letter(f))
			find_files("/", f, 0);
		if (!count)
			fmt(add(ASK_INFO, 0, "")->label, 192, L("\"%s\" adında bir dosya bulamadım"), sub);
		return count;
	case IN_koyu: case IN_acik:
		strlcpy(add(ASK_THEME, g == IN_koyu, "")->label, g == IN_koyu ? L("Koyu temaya geç") : L("Açık temaya geç"), 192);
		break;
	case IN_turkce: case IN_ingilizce:
		strlcpy(add(ASK_LANG, g == IN_ingilizce, "")->label, g == IN_ingilizce ? "Switch to English" : "Türkçeye geç", 192);
		break;
	case IN_kapat:
		strlcpy(add(ASK_POWER, POWER_OFF, "")->label, L("Bilgisayarı kapat"), 192);
		break;
	case IN_yeniden:
		strlcpy(add(ASK_POWER, POWER_REBOOT, "")->label, L("Bilgisayarı yeniden başlat"), 192);
		break;
	case IN_pencere:
		strlcpy(add(ASK_CLOSE, 0, "")->label, L("Öndeki pencereyi kapat"), 192);
		break;
	case IN_bilinmeyen: case IN_COUNT:
		break;
	default:
		info(g);
	}
	// The names of applications and files are found without the network too.
	for (int i = 0; i < LEN(APPS); i++) {
		char t[64];
		mind_fold(L(APPS[i].title), t, sizeof t);
		if (strlen(f) >= 2 && (!strncmp(t, f, strlen(f)) || !strncmp(APPS[i].name, f, strlen(f))))
			add_app(i);
	}
	if (g == IN_bilinmeyen && strlen(f) >= 2 && has_letter(f)) {
		find_files("/", f, 0);
		if (count < room)
			fmt(add(ASK_CHAT, 0, q)->label, 192, L("Sohbette sor: %s"), q);
	}
	// With the large model the assistant can be asked anything, and it answers right there.
	struct sz_info si;
	if (SYS(SYS_INFO, &si) >= 0 && si.model_mb && strlen(f) >= 3 && has_letter(f)) {
		int there = 0;
		for (int i = 0; i < count; i++)
			if (items[i].kind == ASK_CHAT && !strcmp(items[i].arg, q))
				fmt(items[i].label, 192, L("Sor: %s"), q), there = 1;
		if (!there && count < room)
			fmt(add(ASK_CHAT, 0, q)->label, 192, L("Sor: %s"), q);
	}
	// No line twice.
	for (int i = begun; i < count; i++)
		for (int k = 0; k < begun; k++)
			if (!strcmp(items[i].label, items[k].label)) {
				memmove(&items[i], &items[i + 1], (u64)(count - i - 1) * sizeof items[0]);
				count--, i--;
				break;
			}
	return count;
}

int add_note(const char *s)
{
	int fd = open(NOTES, O_WRITE | O_APPEND);
	if (fd < 0)
		return fd;
	char b[300];
	struct date d = today();
	int n = fmt(b, sizeof b, "- %s  (%d %s %02d:%02d)\n", s, d.day, L(MONTHS[d.month - 1]), d.hour, d.minute);
	i64 r = write(fd, b, (u64)MIN(n, (int)sizeof b - 1));
	int c = close(fd);
	return r < 0 ? (int)r : c;
}
