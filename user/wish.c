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
const char *wish_files(const char *q, char *out, u64 max)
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
