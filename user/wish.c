// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "wish.h"
#include "gfx.h"

// Does the person want something done, and not only to know something?
// Small letters, and the Turkish ones without their marks, so one list fits all spellings.
void plain(const char *q, char *out, int max)
{
	static const struct { const char *from; char to; } T[] = {{"ç", 'c'}, {"Ç", 'c'}, {"ğ", 'g'}, {"Ğ", 'g'}, {"ı", 'i'}, {"İ", 'i'},
								  {"ö", 'o'}, {"Ö", 'o'}, {"ş", 's'}, {"Ş", 's'}, {"ü", 'u'}, {"Ü", 'u'}};
	int k = 0;
	out[k++] = ' ';
	while (*q && k < max - 2) {
		char c = *q >= 'A' && *q <= 'Z' ? (char)(*q + 32) : *q;
		int skip = 1;
		for (int i = 0; i < LEN(T); i++)
			if (!strncmp(q, T[i].from, 2))
				c = T[i].to, skip = 2;
		out[k++] = c, q += skip;
	}
	out[k++] = ' ', out[k] = 0;
}

const struct program PROGRAMS[17] = {
	{"hesap mak", "calculator", N("Hesap Makinesi")}, {"calculator", "calculator", N("Hesap Makinesi")}, {"takvim", "calendar", N("Takvim")}, {"calendar", "calendar", N("Takvim")},
	{"cizim", "paint", N("Çizim")}, {"paint", "paint", N("Çizim")}, {"dosyalar", "files", N("Dosyalar")}, {" files ", "files", N("Dosyalar")},
	{"not defteri", "editor", N("Not Defteri")}, {"editor", "editor", N("Not Defteri")}, {"terminal", "terminal", N("Terminal")}, {"gezgin", "browser", N("Gezgin")},
	{"browser", "browser", N("Gezgin")}, {"gorevler", "tasks", N("Görevler")}, {" tasks ", "tasks", N("Görevler")}, {"ayarlar", "settings", N("Ayarlar")},
	{" settings ", "settings", N("Ayarlar")},
};

static int one_of(const char *w, const char *const *list, int n)
{
	for (int i = 0; i < n; i++)
		if (!strcmp(w, list[i]))
			return 1;
	return 0;
}
#define ONE_OF(w, list) one_of(w, list, LEN(list))

// What stat says. The chat has no right to look at files itself, so there it is E_PERM,
// and the step says later whether there is such a file.
static int look_at(const char *name)
{
	char path[PATH_MAX];
	struct sz_stat st;
	return fmt(path, sizeof path, "/documents/%s", name) < (int)sizeof path ? (int)stat(path, &st) : E_NOENT;
}

// To make a folder, to delete a file that is named with its ending, and to close a program.
// Only short sentences in which every word is understood. All others are for the model.
static const char *one_wish(const char *q, char *out, u64 max)
{
	static const char *const FILLER[] = {"bir", "yeni", "adinda", "adli", "isimli", "isminde", "a", "an", "the", "new", "called", "named", "please", "lutfen", "bana", "hemen"};
	static const char *const FOLDER[] = {"klasor", "klasoru", "folder"}, *const MAKE[] = {"ac", "olustur", "yarat", "ekle", "make", "create", "add"};
	static const char *const FILE_[] = {"dosyasini", "dosyayi", "dosyasi", "file"}, *const DEL[] = {"sil", "delete", "remove", "erase"};
	static const char *const CLOSE[] = {"kapat", "durdur", "close", "quit", "stop"}, *const PROGRAM[] = {"programini", "uygulamasini", "penceresini", "program", "app", "window"};
	char word[7][64], low[7][66], name[64] = "";
	int n = 0, folder = 0, make = 0, file = 0, del = 0, close_ = 0;
	for (const char *p = q; *p;) {
		while (*p == ' ')
			p++;
		const char *s = p;
		while (*p && *p != ' ')
			p++;
		u64 l = (u64)(p - s);
		while (l && strchr("!,\"", s[l - 1]))
			l--;
		if (l && s[0] == '"')
			s++, l--;
		if (!l)
			continue;
		if (n == LEN(word) || l >= sizeof word[0])
			return NULL;
		memcpy(word[n], s, l), word[n][l] = 0;
		char f[70];
		plain(word[n], f, sizeof f);
		strlcpy(low[n], f + 1, sizeof low[0]), low[n][strlen(low[n]) - 1] = 0;
		n++;
	}
	if (n < 2)
		return NULL;
	for (int i = 0; i < n; i++) {
		int first = i == 0, last = i == n - 1;
		if (ONE_OF(low[i], FILLER) || ONE_OF(low[i], PROGRAM))
			continue;
		if (!folder && ONE_OF(low[i], FOLDER))
			folder = 1;
		else if ((first || last) && ONE_OF(low[i], MAKE))
			make = 1;
		else if ((first || last) && ONE_OF(low[i], DEL))
			del = 1;
		else if ((first || last) && ONE_OF(low[i], CLOSE))
			close_ = 1;
		else if (!file && ONE_OF(low[i], FILE_))
			file = 1;
		else if (!name[0])
			strlcpy(name, word[i], sizeof name);
		else if (close_ || !strcmp(low[n - 1], "kapat") || !strcmp(low[n - 1], "durdur"))  // "hesap makinesini kapat"
			fmt(name + strlen(name), sizeof name - strlen(name), " %s", word[i]);
		else
			return NULL;
	}
	if (!name[0] || make + del + close_ != 1)
		return NULL;
	if (close_ && !folder && !file) {
		char f[70];
		plain(name, f, sizeof f);
		for (int i = 0; i < LEN(PROGRAMS); i++) {
			char w[24];
			strlcpy(w, PROGRAMS[i].word + (PROGRAMS[i].word[0] == ' '), sizeof w);
			for (char *p = w; *p; p++)
				if (*p == ' ' && !p[1])
					*p = 0;
			if (!strncmp(f + 1, w, strlen(w)) && strlen(f + 1) < strlen(w) + 9)
				return fmt(out, max, "DO: kill %s", PROGRAMS[i].name), out;
		}
		return NULL;
	}
	// "butce.txt'yi" is the file butce.txt.
	for (char *p = name; *p; p++)
		if (*p == '\'' || !strncmp(p, "’", 3)) {
			*p = 0;
			break;
		}
	if (!name[0] || name[0] == '.' || strchr(name, '/') || strchr(name, '?') || strchr(name, ':'))
		return NULL;
	if (folder && make && !file && look_at(name) < 0)
		return fmt(out, max, "DO: mkdir /documents/%s", name), out;
	if (del && !folder && strchr(name, '.') && look_at(name) != E_NOENT)
		return fmt(out, max, "DO: rm /documents/%s", name), out;
	return NULL;
}

// "ocak.txt ve mart.txt oraya taşı", "move a.txt and b.txt to trips". `made` is the folder that the
// sentence made before, for "oraya" and "there". Each file becomes a line of its own.
static const char *move_wish(const char *q, const char *made, char *out, u64 max)
{
	static const char *const VERB[] = {"tasi", "koy", "gitsin", "tasinsin", "move", "put"}, *const JOIN[] = {"ve", "ile", "and", "the", "files", "file", "dosyasini", "dosyalarini", "dosyalari", "dosyayi"};
	static const char *const THERE[] = {"oraya", "icine", "ona", "there", "it"}, *const FOLDER[] = {"klasorune", "klasorunun", "folder"}, *const TO[] = {"to", "into", "in"};
	char l[300], *w[16], low[16][66], *files[8], *to = NULL;
	int n = 0, nf = 0, verb = 0, k = 0, folder = 0;
	if (strlen(q) >= sizeof l)
		return NULL;
	strlcpy(l, q, sizeof l);
	for (char *p = l; *p;) {
		while (*p == ' ')
			*p++ = 0;
		if (!*p)
			break;
		if (n == LEN(w))
			return NULL;
		w[n] = p;
		while (*p && *p != ' ')
			p++;
		char f[70], c = *p;
		*p = 0;
		if (strlen(w[n]) > 60)
			return NULL;
		plain(w[n], f, sizeof f);
		*p = c;
		strlcpy(low[n], f + 1, sizeof low[0]), low[n][strlen(low[n]) - 1] = 0;
		n++;
	}
	for (int i = 0; i < n; i++) {
		int end = i == 0 || i == n - 1;
		if (strchr(w[i], '/'))
			return NULL;
		if (end && !verb && ONE_OF(low[i], VERB))
			verb = 1;
		else if (ONE_OF(low[i], JOIN) || (i && ONE_OF(low[i], TO)))
			continue;
		else if (ONE_OF(low[i], THERE))
			to = to ? to : (char *)made, folder = 1;
		else if (ONE_OF(low[i], FOLDER))
			folder = 1;
		else if (strchr(w[i], '.') && nf < LEN(files))
			files[nf++] = w[i];
		else if (!to && !strchr(w[i], '.'))
			to = w[i], folder |= i && ONE_OF(low[i - 1], TO);
		else
			return NULL;
	}
	if (!verb || !nf || !folder || !to || !*to || (strcmp(to, made) && look_at(to) == E_NOENT))
		return NULL;
	for (int i = 0; i < nf; i++) {
		if (files[i][0] == '.' || look_at(files[i]) == E_NOENT)
			return NULL;
		k += fmt(out + k, max - (u64)k, "%sDO: mv /documents/%s /documents/%s", i ? "\n" : "", files[i], to);
		if ((u64)k >= max - 1)
			return NULL;
	}
	return out;
}

// "eski klasörünü sil", "delete the folder old".
static const char *folder_wish(const char *q, char *out, u64 max)
{
	char f[200], name[64];
	plain(q, f, sizeof f);
	const char *at = strstr(f, " klasorunu sil "), *en = strstr(f, " delete the folder ");
	if (at && !at[15]) {  // The name is the one word before.
		const char *e = strchr(q, ' ');
		if (!e || strchr(f + 1, ' ') != at || (u64)(e - q) >= sizeof name)
			return NULL;
		memcpy(name, q, (u64)(e - q)), name[e - q] = 0;
	} else if (en == f && strlen(q) > 18 && !strchr(q + 18, ' ')) {
		strlcpy(name, q + 18, sizeof name);
	} else {
		return NULL;
	}
	if (!name[0] || name[0] == '.' || strchr(name, '/') || look_at(name) == E_NOENT)
		return NULL;
	return fmt(out, max, "DO: rm /documents/%s", name), out;
}

// "bu anı iş öncesi olarak tut", "hold this moment as before work", "iş öncesi anına dön", "go back to
// before work". Without a name a moment is called by its time. One that is not held is not understood.
static const char *moment_wish(const char *q, char *out, u64 max)
{
	static const char *const AS[] = {"olarak", "diye", "adiyla"}, *const HOLD[] = {"tut", "sakla"}, *const LAST[] = {"son", "tutulan", "the last moment", "the held moment", "last moment"};
	char l[200], low[12][66], name[64] = "", want[80], *w[12];
	int n = 0, from = 0, to = 0, hold = 0;
	if (strlen(q) >= sizeof l || strchr(q, '"') || strchr(q, '(') || strchr(q, '\'') || strchr(q, '?') || strchr(q, '\n'))
		return NULL;
	strlcpy(l, q, sizeof l);
	for (char *p = l; *p;) {
		while (*p == ' ')
			*p++ = 0;
		if (!*p)
			break;
		if (n == LEN(w))
			return NULL;
		w[n] = p;
		while (*p && *p != ' ')
			p++;
		char f[70], c = *p;
		*p = 0;
		if (strlen(w[n]) > 60)
			return NULL;
		plain(w[n], f, sizeof f);
		*p = c;
		strlcpy(low[n], f + 1, sizeof low[0]), low[n][strlen(low[n]) - 1] = 0;
		n++;
	}
#define IS(i, word) ((i) < n && !strcmp(low[i], word))
	if (n >= 3 && IS(0, "bu") && IS(1, "ani") && ONE_OF(low[n - 1], HOLD))
		hold = 1, from = 2, to = n - 1;
	else if (n >= 3 && (IS(0, "hold") || IS(0, "keep")) && IS(1, "this") && IS(2, "moment"))
		hold = 1, from = 3, to = n;
	else if (n >= 3 && (IS(n - 2, "anina") || IS(n - 2, "ana")) && IS(n - 1, "don"))
		to = n - 2;
	else if (n >= 4 && IS(0, "go") && IS(1, "back") && IS(2, "to"))
		from = 3, to = n;
	else
		return NULL;
	if (hold && from < to) {  // The name has its word: "as NAME", "NAME olarak".
		if (IS(from, "as") || IS(from, "called"))
			from++;
		else if (ONE_OF(low[to - 1], AS))
			to--;
		else
			return NULL;
		if (from == to)
			return NULL;
	}
#undef IS
	for (int i = from; i < to; i++) {
		if (strlen(name) + strlen(w[i]) + 2 > sizeof name)
			return NULL;
		fmt(name + strlen(name), sizeof name - strlen(name), "%s%s", i > from ? " " : "", w[i]);
	}
	if (hold) {
		if (name[0] == '-')
			return NULL;
		if (!name[0]) {
			struct date d = today();
			fmt(name, sizeof name, "%d %s %02d:%02d:%02d", d.day, L(MONTHS[d.month - 1]), d.hour, d.minute, d.second);
		}
		return fmt(out, max, "DO: moment hold %s", name), out;
	}
	plain(name, want, sizeof want);
	want[strlen(want) - 1] = 0;  // Without the blanks at both ends.
	struct sz_moment m, last = {0};
	int newest = ONE_OF(want + 1, LAST);
	for (int i = 0; SYS(SYS_MOMENT, MOMENT_LIST, 0, i, &m) >= 0; i++) {
		char f[80];
		plain(m.name, f, sizeof f);
		f[strlen(f) - 1] = 0;
		if (!strcmp(f, want))
			return fmt(out, max, "DO: moment back --keep %s", m.name), out;
		if (strcmp(m.name, L("dönmeden önce")))
			last = m;
	}
	return newest && last.name[0] ? fmt(out, max, "DO: moment back --keep %s", last.name), out : NULL;
}

static int any_in(const char *t, const char *const *list, int n)
{
	for (int i = 0; i < n; i++)
		if (strstr(t, list[i]))
			return 1;
	return 0;
}
#define ANY_IN(t, list) any_in(t, list, LEN(list))

// "hava.sense dosyasını kur", "install weather.sense", "hava programını kaldır", "open weather".
static const char *install_wish(const char *q, char *out, u64 max)
{
	static const char *const PUT[] = {" kur ", " kurar misin", " yukle ", "install"}, *const AWAY[] = {"kaldir", "uninstall", "remove", " sil "}, *const OPEN[] = {" ac ", " acar misin", " open ", " start ", " baslat "};
	char t[200], one[PATH_MAX], file[PATH_MAX] = "";
	struct sz_install in;
	if (strlen(q) > 120 || strchr(q, '?') || strchr(q, '\n'))
		return NULL;
	plain(q, t, sizeof t);
	for (const char *p = q; *p;) {  // The name of the file as it was written.
		u64 n = 0;
		while (*p == ' ')
			p++;
		while (p[n] && p[n] != ' ')
			n++;
		if (n < sizeof one) {
			memcpy(one, p, n), one[n] = 0;
			char *e = strstr(one, ".sense");
			if (e && e != one && (!e[6] || e[6] == '\'' || e[6] == '.' || (u8)e[6] >= 0x80))
				e[6] = 0, strlcpy(file, one, sizeof file);
		}
		p += n;
	}
	if (file[0])
		return ANY_IN(t, PUT) && !strstr(t, "uninstall") ? (fmt(out, max, file[0] == '/' ? "DO: install %s" : "DO: install /documents/%s", file), out) : NULL;
	for (int i = 0; SYS(SYS_INSTALL, INSTALL_LIST, 0, &in, i) >= 0; i++) {
		fmt(one, sizeof one, " %s ", in.name);
		if (!strstr(t, one))
			continue;
		if (strstr(t, " sinir") || strstr(t, " limit"))
			return NULL;
		if (ANY_IN(t, AWAY))
			return fmt(out, max, "DO: install drop %s", in.name), out;
		if (ANY_IN(t, OPEN))
			return fmt(out, max, "DO: open %s", in.name), out;
	}
	return NULL;
}

const char *limit_wish(const char *q, char *out, u64 max)
{
	static const struct { const char *word, *name; } MORE[] = {{"studio", "studio"}, {"sohbet", "chat"}, {" chat ", "chat"}, {"uygulamalar", "app"}, {" apps ", "app"}};
	static const char *const NET[] = {"internet", "online", " web"}, *const DOCS[] = {"belge", "dosyalarim", "documents", "my files"};
	static const char *const NOT[] = {"cikmasin", "girmesin", "baglanmasin", "kullanmasin", "dokunmasin", "okumasin", "gormesin", "acmasin", "erismesin", "gitmesin", "must not", "may not", "should not", "not allowed", "never", " block "};
	static const char *const CHANGE[] = {"degistirmesin", "yazmasin", "silmesin", "not change", "not write", "not delete"}, *const ONLY[] = {"yalniz", "sadece", " only"};
	static const char *const CLIP[] = {"pano", "clipboard"}, *const MOST[] = {"en cok", "en fazla", "at most", "no more than"}, *const LIMIT[] = {" sinir", " kisit", " limit"}, *const AWAY[] = {"kaldir", "remove", "take away", "lift"};
	char t[200], host[64] = "";
	const char *name = NULL;
	if (strlen(q) > 150 || strchr(q, '?') || strchr(q, '\n') || strchr(q, '/'))
		return NULL;
	plain(q, t, sizeof t);
	const char *first = NULL;  // The program that is named first is meant.
	for (int i = 0; i < LEN(PROGRAMS); i++) {
		const char *at = strstr(t, PROGRAMS[i].word);
		if (at && (!first || at < first))
			first = at, name = PROGRAMS[i].name;
	}
	for (int i = 0; i < LEN(MORE); i++) {
		const char *at = strstr(t, MORE[i].word);
		if (at && (!first || at < first))
			first = at, name = MORE[i].name;
	}
	static struct sz_install in;
	for (int i = 0; !name && SYS(SYS_INSTALL, INSTALL_LIST, 0, &in, i) >= 0; i++) {
		char one[40];
		fmt(one, sizeof one, " %s ", in.name);
		name = strstr(t, one) ? in.name : NULL;
	}
	if (!name)
		return NULL;
	for (const char *p = t; *p && !host[0]; p++) {  // A word with a dot inside is a host: "wikipedia.org'a".
		u64 n = 0;
		int dot = 0;
		if (p != t && p[-1] != ' ')
			continue;
		for (; (p[n] >= 'a' && p[n] <= 'z') || (p[n] >= '0' && p[n] <= '9') || p[n] == '-' || (p[n] == '.' && p[n + 1] > ' '); n++)
			dot |= n && p[n] == '.';
		if (dot && n < sizeof host)
			memcpy(host, p, n), host[n] = 0;
	}
	int change = ANY_IN(t, CHANGE), not = ANY_IN(t, NOT);
	if (ANY_IN(t, LIMIT) && ANY_IN(t, AWAY))
		return fmt(out, max, "DO: rights %s all yes", name), out;
	if (host[0])
		return ANY_IN(t, ONLY) ? (fmt(out, max, "DO: rights %s net %s", name, host), out) : NULL;
	if (ANY_IN(t, MOST) && strstr(t, " mb")) {
		const char *p = t;
		int mb = 0;
		while (*p && !(*p >= '0' && *p <= '9'))
			p++;
		for (; *p >= '0' && *p <= '9' && mb < 9999; p++)
			mb = mb * 10 + (*p - '0');
		return mb ? (fmt(out, max, "DO: rights %s memory %d", name, mb), out) : NULL;
	}
	if (ANY_IN(t, ONLY) || (!change && !not))
		return NULL;
	if (ANY_IN(t, NET))
		return fmt(out, max, "DO: rights %s net no", name), out;
	if (ANY_IN(t, CLIP))
		return fmt(out, max, "DO: rights %s clipboard no", name), out;
	if (change)
		return fmt(out, max, "DO: rights %s write no", name), out;
	return ANY_IN(t, DOCS) ? (fmt(out, max, "DO: rights %s documents no", name), out) : NULL;
}

// A sentence may join several such wishes with commas. Then every part has to be clear,
// or none is taken: half of a wish is worse than a question to the model.
const char *wish_files(const char *q, char *out, u64 max)
{
	char part[300], line[700], made[64] = "";
	u64 k = 0;
	const char *less = limit_wish(q, out, max);
	if (!less)
		less = install_wish(q, out, max);
	if (less)
		return less;
	if (!strchr(q, ',')) {
		const char *one = one_wish(q, out, max);
		return one ? one : (one = move_wish(q, "", out, max)) ? one : (one = folder_wish(q, out, max)) ? one : moment_wish(q, out, max);
	}
	for (const char *p = q; *p;) {
		while (*p == ' ' || *p == ',')
			p++;
		static const char *const THEN[] = {"sonra ", "ve ", "then ", "and "};
		for (int i = 0; i < LEN(THEN); i++)
			if (!strncmp(p, THEN[i], strlen(THEN[i])))
				p += strlen(THEN[i]);
		const char *e = strchr(p, ',');
		u64 l = e ? (u64)(e - p) : strlen(p);
		while (l && p[l - 1] == ' ')
			l--;
		if (!l)
			break;
		if (l >= sizeof part)
			return NULL;
		memcpy(part, p, l), part[l] = 0;
		const char *one = one_wish(part, line, sizeof line);
		if (!one && !(one = move_wish(part, made, line, sizeof line)) && !(one = folder_wish(part, line, sizeof line)) && !(one = moment_wish(part, line, sizeof line)))
			return NULL;
		if (!strncmp(one, "DO: mkdir /documents/", 21))
			strlcpy(made, one + 21, sizeof made);
		k += (u64)fmt(out + k, max - k, "%s%s", k ? "\n" : "", one);
		if (k >= max - 1)
			return NULL;
		p = e ? e : p + strlen(p);
	}
	return k ? out : NULL;
}
