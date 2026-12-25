#include "brain.h"

static const char RULES[] =
	"You are Sense, the assistant that is built into the operating system Sense. You run on this computer only, nothing leaves it. "
	"Be right and brief, write plain text without Markdown, and answer in the language of the person.\n"
	"You can look at this computer yourself. To look, answer with one line like these and nothing else:\n"
	"LOOK: find budget   (searches all files for a word; use this when you do not know the file)\nLOOK: ls /documents\nLOOK: cat /documents/notes.txt\n"
	"LOOK: grep milk /documents/notes.txt\nLOOK: history /documents/notes.txt   (older versions of a file)\n"
	"LOOK: ps   (running programs)\nLOOK: status   (memory, disk, processors)\nLOOK: date\n"
	"LOOK: fetch example.com   (a web page, only an address that the person wrote)\n"
	"You get the result and then you answer. For a question about the person's files, notes or this computer always look first and never guess, "
	"unless a result is already there. What the person has to do or remember is in their notes. If nothing is found, say that you found nothing. "
	"The person's files are in /documents, notes in /documents/notes.txt, reminders in /settings/reminders.txt. "
	"For everything else, such as knowledge, advice or talk, answer at once and do not look.\n"
	"To do something on the computer, answer with one line that starts with DO: and nothing else, and the person gets a button for it: "
	"DO: open the calculator (or files, editor, terminal, tasks, calendar, paint, browser, settings), DO: take a note: buy milk, "
	"DO: remind me to call mom in 10 minutes, DO: switch to dark theme, DO: switch to light theme, DO: build a dice roller (this makes a new app).\n\n";

static const char *const MAY[] = {"ls", "cat", "find", "grep", "history", "ps", "status", "date", "fetch"};

static void push(struct brain *b, const char *s)
{
	if (b->n == BRAIN_TURNS) {  // The oldest question and its answer go.
		free(b->turn[0]), free(b->turn[1]);
		memmove(b->turn, b->turn + 2, sizeof b->turn - 2 * sizeof *b->turn);
		b->n -= 2;
	}
	u64 n = strlen(s) + 1;
	if ((b->turn[b->n] = malloc(n)))
		memcpy(b->turn[b->n++], s, n);
}

// Runs a program and gives what it wrote, at most `max` bytes of it.
static int output_of(const char *const *argv, char *out, int max, int ms)
{
	int p[2], n = 0;
	char path[PATH_MAX];
	out[0] = 0;
	if (SYS(SYS_PIPE, p) < 0)
		return 0;
	fmt(path, sizeof path, "/programs/%s", argv[0]);
	int child = spawn(path, argv, (int[]){-1, p[1], p[1]}, 0);
	close(p[1]);
	u64 end = now_us() + (u64)ms * 1000;
	for (i64 k; child > 0 && n < max - 1 && now_us() < end;) {
		k = read_wait(p[0], out + n, (u64)(max - 1 - n), 200);
		if (k == E_TIMEOUT)
			continue;
		if (k <= 0)
			break;
		n += (int)k;
	}
	close(p[0]);
	if (child > 0)
		SYS(SYS_KILL, child), SYS(SYS_WAIT, child, 200);
	out[n] = 0;
	// Without the colors of the terminal, and without half a letter at the end.
	int k = 0;
	for (int i = 0; i < n; i++) {
		if (out[i] == 27 && out[i + 1] == '[') {
			for (i += 2; i < n && !((out[i] | 32) >= 'a' && (out[i] | 32) <= 'z'); i++)
				;
			continue;
		}
		out[k++] = out[i];
	}
	while (k && n == max - 1 && (out[k - 1] & 0x80))
		k--;
	out[k] = 0;
	return child > 0;
}

static int in_words(const char *words, const char *host)  // Without regard to large and small letters.
{
	u64 n = strlen(host);
	for (; n && *words; words++) {
		u64 i = 0;
		while (i < n && (words[i] | 32) == (host[i] | 32))
			i++;
		if (i == n)
			return 1;
	}
	return 0;
}

// Looks at what the model asked for. Only these commands, and none of them changes anything.
static void look(struct brain *b, const char *line, char *out, int max)
{
	char l[200], *v[6];
	int c = 0, known = 0;
	strlcpy(l, line, sizeof l);
	for (char *p = l; *p && c < 5;) {
		while (*p == ' ')
			p++;
		if (*p == '(' || *p == '\n' || !*p)  // A remark, as in the examples.
			break;
		char q = *p == '"' || *p == '\'' ? *p++ : ' ';
		v[c++] = p;
		while (*p && *p != q && *p != '\n')
			p++;
		if (*p)
			*p++ = 0;
	}
	v[c] = NULL;
	for (char *p = c ? v[0] : ""; *p; p++)
		*p = *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p;
	for (int i = 0; c && i < LEN(MAY); i++)
		known |= !strcmp(v[0], MAY[i]);
	if (c == 2 && !strcmp(v[0], "grep"))  // Without a file it means all of them.
		v[0] = "find";
	fmt(b->doing, sizeof b->doing, "%s%s%s", c ? v[0] : "", c > 1 ? " " : "", c > 1 ? v[1] : "");
	if (!known || strchr(line, '|') || strchr(line, '>') || strchr(line, '<')) {
		strlcpy(out, "That is not possible. Only ls, cat, find, grep, history, ps, status, date and fetch can be used to look.", (u64)max);
		return;
	}
	if (!strcmp(v[0], "fetch")) {
		// A page from outside could tell the model to carry something away in an
		// address. So it gets only pages that the person named in their own words.
		char host[128];
		const char *h = c > 1 ? v[1] : "", *s = strstr(h, "://");
		strlcpy(host, s ? s + 3 : h, sizeof host);
		for (char *p = host; *p; p++)
			if (*p == '/' || *p == '?' || *p == ':')
				*p = 0;
		if (!host[0] || !in_words(b->asked, host)) {
			strlcpy(out, "That is not allowed: the person did not write this address.", (u64)max);
			return;
		}
	}
	if (!output_of((const char *const *)v, out, max, !strcmp(v[0], "fetch") ? 20000 : 6000) || !out[0])
		fmt(out, (u64)max, !strcmp(v[0], "grep") && c > 1 ? "(nothing in that file; LOOK: find %s searches all files)" : "(nothing)", c > 1 ? v[1] : "");
}

static int start(struct brain *b)
{
	static char first[12000];
	const char *turns[BRAIN_TURNS + 1];
	int from = b->n - 1, k = 0;
	u64 size = strlen(b->turn[from]);
	while (from >= 2 && (size += strlen(b->turn[from - 1]) + strlen(b->turn[from - 2])) < 6500)
		from -= 2;
	fmt(first, sizeof first, "%s%s", RULES, b->turn[from]);
	for (int i = from; i < b->n; i++)
		turns[k++] = i == from ? first : b->turn[i];
	turns[k] = NULL;
	b->nraw = 0, b->raw[0] = b->say[0] = 0;
	if (!zeka_ask(&b->z, turns, 600, 30)) {
		b->trouble = b->z.trouble, b->busy = 0;
		return 0;
	}
	return b->busy = 1;
}

// A small model answers best when what it needs is already in front of it. So before
// it is asked, the words of the question are looked up in the person's files, the way
// the model would with LOOK, only without a turn of its own. The model can still look.
static int gather(const char *question, char *out, int max)
{
	static const char *const SKIP[] = {"what", "which", "where", "when", "does", "have", "this", "that", "with", "from", "about", "tell", "show",
					   "please", "there", "their", "your", "much", "many", "should", "would", "could", "will", "file", "files",
					   "nedir", "nerede", "hangi", "nasil", "kadar", "bana", "benim", "icin", "için", "olan", "midir", "dosya"};
	static char hits[1200], file[700];
	char word[48], opened[PATH_MAX] = "";
	int n = 0, words = 0;
	out[0] = 0;
	for (const char *p = question; *p && words < 4 && n < max - 200;) {
		int k = 0;
		while (*p && !((u8)*p >= 0x80 || ((*p | 32) >= 'a' && (*p | 32) <= 'z') || (*p >= '0' && *p <= '9')))
			p++;
		for (; (u8)*p >= 0x80 || ((*p | 32) >= 'a' && (*p | 32) <= 'z') || (*p >= '0' && *p <= '9'); p++)
			if (k < (int)sizeof word - 1)
				word[k++] = *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p;
		word[k] = 0;
		int skip = k < 4;
		for (int i = 0; i < LEN(SKIP) && !skip; i++)
			skip = !strcmp(word, SKIP[i]);
		if (skip)
			continue;
		words++;
		output_of((const char *[]){"find", word, NULL}, hits, sizeof hits, 2000);
		for (char *l = hits, *e; l && *l == '/' && n < max - 200; l = e ? e + 1 : NULL) {
			if ((e = strchr(l, '\n')))
				*e = 0;
			if (strstr(out, l))
				continue;
			n += fmt(out + n, (u64)(max - n), "%s\n", l);
			if (!strstr(l, ": ") && !opened[0] && strlen(l) < PATH_MAX)  // The name of a file: what it says is wanted.
				strlcpy(opened, l, sizeof opened);
		}
	}
	// What is to be done or remembered is in the notes, whatever words the question has.
	static const char *const NOTES[] = {"forget", "remember", "todo", "to do", "today", "tomorrow", "week", "plan", "unut", "hatırla", "hatirla",
					    "bugün", "bugun", "yarın", "yarin", "hafta", "yapmam", "yapacak"};
	for (int i = 0; i < LEN(NOTES) && !opened[0]; i++)
		if (strstr(question, NOTES[i]))
			strlcpy(opened, "/documents/notes.txt", sizeof opened);
	if (opened[0] && n < max - 300) {
		output_of((const char *[]){"cat", opened, NULL}, file, sizeof file, 2000);
		if (file[0] >= ' ' || file[0] == '\n' || (u8)file[0] >= 0x80)
			n += fmt(out + n, (u64)(max - n), "%s says:\n%s\n", opened, file);
	}
	n = MIN(n, max - 1);
	while (n && (out[n - 1] & 0xC0) == 0x80)
		n--;
	if (n && (u8)out[n - 1] >= 0xC0)
		n--;
	out[n] = 0;
	return n;
}

void brain_warm(struct brain *b)
{
	static const char *const turns[] = {RULES, NULL};
	if (!b->busy && !b->n && !b->z.busy)
		zeka_ask(&b->z, turns, 0, 0);
}

int brain_ask(struct brain *b, const char *question, const char *about)
{
	static char t[9000], file[3200];
	struct date d = today();
	int n = fmt(t, sizeof t, "[%s %d %s %d, %02d:%02d]\n", L(DAYS[d.weekday]), d.day, L(MONTHS[d.month - 1]), d.year, d.hour, d.minute);
	if (b->busy)
		brain_stop(b);
	if (b->n % 2) {  // A question that was stopped has no answer.
		free(b->turn[--b->n]);
	}
	if (about && about[0]) {
		output_of((const char *[]){"cat", about, NULL}, file, sizeof file, 4000);
		n += fmt(t + n, sizeof t - (u64)n, "The person has the file %s open. It says:\n-----\n%s\n-----\n", about, file);
	}
	// The language of the answer is that of the question, and a small model needs to be told.
	int turkish = settings_load().lang == 0;
	static const char *const TR[] = {" ne ", " mi ", " mı ", " bu ", " bir ", " var ", " yok ", " kadar ", " benim ", " nedir ", " kim ", " neden ",
					 " hangi ", " nerede ", " merhaba ", " selam ", " gerekiyor ", " ve ", " icin ", " nasil "};
	char low[300] = " ";
	int k = 1;
	for (const char *p = question; *p && k < (int)sizeof low - 2; p++)
		low[k++] = *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p == '?' || *p == ',' || *p == '.' ? ' ' : *p;
	low[k] = ' ', low[k + 1] = 0;
	for (int i = 0; i < LEN(TR) && !turkish; i++)
		turkish = strstr(low, TR[i]) != NULL;
	for (const char *p = question; *p && !turkish; p++)
		turkish = (u8)p[0] == 0xC4 || ((u8)p[0] == 0xC5 && ((u8)p[1] == 0x9F || (u8)p[1] == 0x9E)) ||
			  ((u8)p[0] == 0xC3 && ((u8)p[1] == 0xA7 || (u8)p[1] == 0xBC || (u8)p[1] == 0xB6));
	static char found[1500];
	n += fmt(t + n, sizeof t - (u64)n, "%s", question);
	n = MIN(n, (int)sizeof t - 1);
	if (!about && gather(question, found, sizeof found))
		n += fmt(t + n, sizeof t - (u64)n, "\n\nThe computer has already looked for you. The result of LOOK: find:\n%s\nIf this result has the answer, answer the person now and do not look again.", found);
	n = MIN(n, (int)sizeof t - 1);
	if (turkish)
		fmt(t + n, sizeof t - (u64)n, "\n(Cevabını Türkçe yaz.)");
	strlcpy(b->asked, question, sizeof b->asked);
	b->looks = 0, b->doing[0] = 0, b->trouble = NULL;
	push(b, t);
	return start(b);
}

static const char *line_of(const char *raw, const char *mark)
{
	while (*raw == ' ' || *raw == '\n' || *raw == '`')
		raw++;
	u64 n = strlen(mark);
	if (!strncmp(raw, mark, n))
		return raw + n + (raw[n] == ' ');
	// A small model sometimes forgets the mark and writes only the command.
	const char *nl = strchr(raw, '\n');
	while (nl && (*nl == '\n' || *nl == ' '))
		nl++;
	if (*mark != 'L' || strlen(raw) > 70 || (nl && *nl))
		return NULL;
	for (int i = 0; i < LEN(MAY); i++) {
		u64 k = strlen(MAY[i]), same = 0;
		while (same < k && (raw[same] | 32) == MAY[i][same])
			same++;
		if (same == k && (!raw[k] || raw[k] == '\n' || (raw[k] == ' ' && raw[k + 1] == '/')))
			return raw;
	}
	return NULL;
}

const char *brain_wish(const char *answer) { return line_of(answer, "DO:"); }

int brain_poll(struct brain *b, int wait_ms)
{
	char p[66];
	if (!b->busy)
		return 0;
	for (int i = 0, k; i < 40 && b->z.busy; i++) {
		if (!(k = zeka_read(&b->z, p, i ? 0 : wait_ms)))
			break;
		k = MIN(k, (int)sizeof b->raw - 1 - b->nraw);
		memcpy(b->raw + b->nraw, p, (u64)k), b->raw[b->nraw += k] = 0;
	}
	// Whether this is an answer shows in its first few letters.
	int looking = line_of(b->raw, "LOOK:") != NULL && b->looks < 3;
	if (!looking && (b->nraw > 6 || !b->z.busy)) {
		strlcpy(b->say, b->raw, sizeof b->say);
		b->doing[0] = 0;
	}
	if (b->z.busy)
		return 1;
	if (b->z.trouble) {
		b->trouble = b->z.trouble, b->busy = 0;
		if (b->n % 2)
			free(b->turn[--b->n]);
		return 0;
	}
	push(b, b->raw);
	if (!looking)
		return b->busy = 0;
	static char seen[2600], next[3200];
	const char *cmd = line_of(b->raw, "LOOK:");
	look(b, cmd, seen, sizeof seen);
	b->looks++;
	fmt(next, sizeof next, "The result:\n%s\n\nNow answer the person briefly, in their language.%s", seen,
	    b->looks < 3 ? " If you really must see something else first, answer with one LOOK line." : "");
	push(b, next);
	return start(b);
}

void brain_stop(struct brain *b)
{
	zeka_stop(&b->z);
	if (b->busy && b->n % 2)
		free(b->turn[--b->n]);
	b->busy = 0, b->doing[0] = 0;
}
