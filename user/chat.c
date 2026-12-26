// The language model and the programs that use it. Without a name of its own it
// is the chat window. "complete" goes on with a text in the terminal, and "suggest"
// is the service from which the editor gets its suggestions.
#include "../mind/anka.h"
#include "brain.h"
#include "gfx.h"

asm(".section .rodata\n.balign 16\nmodel: .incbin \"assets/anka.bin\"\nmodel_end:\n.text\n");
extern const char model[], model_end[];

#define SAYS 40
static struct app a;
enum { PLAN_NONE, PLAN_WAITS, PLAN_DONE, PLAN_DROPPED, PLAN_UNDONE, PLAN_ROLLED };
static struct {
	int mine;
	char *s;
	struct step *steps;  // What the assistant wants to do, when its answer is that.
	int nsteps, plan;
} said[SAYS];
static int nsaid, there, busy;
static struct brain b;  // The assistant, when the machine was started with the large model.

static int read_all(int fd, void *b, u64 n)
{
	for (i64 k; n; n -= (u64)k, b = (char *)b + k)
		if ((k = read(fd, b, n)) <= 0)
			return 0;
	return 1;
}

// A request and its answer are both a length and then a text.
static int serve(struct lm *m)
{
	static char q[2048], r[260];
	for (u32 n; read_all(0, r, 4);) {
		memcpy(&n, r, 4);
		if (n >= sizeof q || !read_all(0, q, n))
			return 1;
		q[n] = 0;
		n = (u32)lm_suggest(m, q, r + 4, 256);
		memcpy(r, &n, 4);
		if (write(1, r, n + 4) < 0)
			return 1;
	}
	return 0;
}

static int complete(struct lm *m, int c, char **v)
{
	char s[1024], r[256];
	int n = 0;
	s[0] = 0;
	for (int i = 1; i < c; i++)
		n = MIN(n + fmt(s + n, sizeof s - (u64)n, i > 1 ? " %s" : "%s", v[i]), (int)sizeof s - 1);
	if (!n) {
		eprint("%s\n", L("complete METİN"));
		return 1;
	}
	int k = lm_suggest(m, s, r, sizeof r);
	if (!k && n < (int)sizeof s - 1) {  // Perhaps the last word is complete.
		strlcpy(s + n, " ", 2);
		k = lm_suggest(m, s, r, sizeof r);
	}
	if (k)
		print("%s%s\n", s, r);
	else
		print("%s\n", L("Nasıl devam edeceğinden emin değilim"));
	return 0;
}

static void say(int mine, const char *s)
{
	if (nsaid == SAYS) {
		free(said[0].s), free(said[0].steps);
		memmove(said, said + 1, sizeof said - sizeof *said);
		nsaid--;
	}
	said[nsaid].mine = mine, said[nsaid].steps = NULL, said[nsaid].nsteps = said[nsaid].plan = 0;
	said[nsaid].s = malloc(4096);
	if (said[nsaid].s)
		strlcpy(said[nsaid++].s, s, 4096);
}

// Draws a text in lines that are at most w wide, or only measures it.
static int lines(struct canvas *c, int x, int y, int w, const char *s, u32 color, int *wide)
{
	int from = 0, y0 = y, h = text_h(F_UI) + 4;
	do {
		int i = from, space = -1;
		while (s[i] && s[i] != '\n') {
			int k = utf8_forward(s, i);
			if (text_wn(F_UI, s + from, k - from) > w && i > from) {
				i = space > from ? space : i;
				break;
			}
			if (s[i] == ' ')
				space = k;
			i = k;
		}
		if (c)
			textn(c, F_UI, x, y, s + from, i - from, color);
		else
			*wide = MAX(*wide, text_wn(F_UI, s + from, i - from));
		y += h, from = i + (s[i] == '\n');
	} while (s[from]);
	return y - y0;
}

// Does the steps of a plan, and tells the model what came of it. If a step fails, the
// steps before it are taken back, and the model hears that too.
static void carry_out(int i)
{
	char note[300];
	struct step *t = said[i].steps;
	int n = said[i].nsteps, whole = brain_run(t, n, 0), failed = -1;
	for (int k = 0; k < n && failed < 0; k++)
		if (t[k].failed)
			failed = k;
	said[i].plan = whole ? PLAN_DONE : PLAN_ROLLED;
	// The model hears what came of its steps and goes on with the task: it sums up,
	// or it looks again and takes more steps when something is missing.
	static char rep[2400];
	int len = fmt(rep, sizeof rep, "The system did your steps. The results:\n");
	for (int k = 0; k < n && len < (int)sizeof rep - 500; k++) {
		struct step *s = &t[k];
		const char *what = s->rolled ? "taken back" : s->done ? (s->undo[0] ? "done" : "done, it cannot be taken back") : s->risk == STEP_NO ? "refused" : s->failed ? "failed" : "not done";
		const char *why = s->done || s->rolled ? "" : s->risk == STEP_NO ? s->why : s->failed ? s->result : "";
		len += fmt(rep + MIN(len, (int)sizeof rep - 1), sizeof rep - (u64)MIN(len, (int)sizeof rep - 1), "%d. %s: %s%s%s\n", k + 1,
			   s->cmd + (s->cmd[0] == 1), what, why[0] ? ", " : "", why);
	}
	if (!whole)
		len += fmt(rep + MIN(len, (int)sizeof rep - 1), sizeof rep - (u64)MIN(len, (int)sizeof rep - 1),
			   "Step %d failed, so the steps before it were taken back. A step that cannot be taken back stays done.\n", failed + 1);
	fmt(rep + MIN(len, (int)sizeof rep - 1), sizeof rep - (u64)MIN(len, (int)sizeof rep - 1),
	    "If the wish of the person is now complete, tell them in one short sentence what was done. If something failed or is still missing, LOOK or answer with more DO lines.");
	if (brain_report(&b, rep))
		say(0, ""), busy = 1;
	else
		fmt(note, sizeof note, whole ? "The system did your steps." : "A step failed, so the system took back the steps before it."), brain_note(&b, note);
}

static void take_back(int i)
{
	int stay = 0;
	for (int k = said[i].nsteps; k--;)  // The last step first.
		stay += said[i].steps[k].done && !brain_undo(&said[i].steps[k]);
	said[i].plan = PLAN_UNDONE;
	brain_note(&b, stay ? "The person undid your last steps, but some could not be taken back." : "The person undid your last steps.");
}

// The answer is complete. If it is a list of steps, it becomes a plan. Steps that
// can do no harm are done at once, and for the others the person is asked.
static void settle(int i)
{
	static struct step t[8];
	int n = there ? brain_steps(said[i].s, b.asked, &b, t, LEN(t)) : 0, ask = 0, can = 0;
	if (!n || !(said[i].steps = malloc(sizeof t)))
		return;
	memcpy(said[i].steps, t, sizeof t);
	said[i].nsteps = n, said[i].plan = PLAN_WAITS;
	for (int k = 0; k < n; k++)
		ask |= t[k].risk == STEP_ASK, can |= t[k].risk != STEP_NO;
	if (!can)
		said[i].plan = PLAN_DROPPED, brain_note(&b, "The system refused your steps, they are not allowed.");
	else if (!ask)
		carry_out(i);
}

#define STEP_W 500
// What is said under a step: why it failed, why it waits or is refused, or what stays done.
static const char *more_of(int i, const struct step *s)
{
	if (s->failed)
		return s->result[0] ? s->result : L("Olmadı");
	if ((said[i].plan == PLAN_WAITS && s->risk == STEP_ASK) || s->risk == STEP_NO)
		return s->why;
	return (said[i].plan == PLAN_ROLLED || said[i].plan == PLAN_UNDONE) && s->done ? L("Geri alınamaz, yerinde kaldı") : "";
}

static int plan_height(int i)
{
	int h = 12 + text_h(F_UI) + 10;
	for (int k = 0; k < said[i].nsteps; k++) {
		struct step *s = &said[i].steps[k];
		int wide = 0;
		h += lines(NULL, 0, 0, STEP_W - 30, s->text, 0, &wide) + 2;
		const char *more = more_of(i, s);
		if (more[0])
			h += lines(NULL, 0, 0, STEP_W - 30, more, 0, &wide) + 2;
		h += 4;
	}
	int undo = 0;
	for (int k = 0; k < said[i].nsteps; k++)
		undo |= said[i].steps[k].done && said[i].steps[k].undo[0];
	return h + (said[i].plan == PLAN_WAITS || (said[i].plan == PLAN_DONE && undo) ? 44 : 6);
}

static void plan_draw(struct canvas *c, int i, int x, int y, int h, int bottom)
{
	static const char *const HEAD[] = {"", N("Şunları yapmak istiyorum:"), N("Yaptım:"), N("Vazgeçildi, hiçbir şey değişmedi:"), N("Geri alındı:")};
	int wide = 0, undo = 0, yy = y + 10;
	char head[120] = "";
	rrect(c, x, y, STEP_W + 24, h, 10, a.t.panel);
	if (said[i].plan == PLAN_ROLLED) {  // The step that failed is named.
		int k = 0;
		while (k < said[i].nsteps - 1 && !said[i].steps[k].failed)
			k++;
		fmt(head, sizeof head, L("Adım %d yapılamadı, plan geri alındı:"), k + 1);
	}
	text(c, F_UI, x + 12, yy, said[i].plan == PLAN_ROLLED ? head : L(HEAD[said[i].plan]), a.t.muted);
	yy += text_h(F_UI) + 10;
	for (int k = 0; k < said[i].nsteps; k++) {
		struct step *s = &said[i].steps[k];
		int waits = said[i].plan == PLAN_WAITS;
		u32 mark = s->risk == STEP_NO || s->failed ? a.t.danger : s->done ? 0xFF30A46C : waits && s->risk == STEP_ASK ? 0xFFF5A524 : a.t.muted;
		rrect(c, x + 14, yy + text_h(F_UI) / 2 - 4, 8, 8, 4, mark);
		yy += lines(c, x + 32, yy, STEP_W - 30, s->text, s->risk == STEP_NO ? a.t.muted : a.t.text, &wide) + 2;
		const char *more = more_of(i, s);
		if (more[0])
			yy += lines(c, x + 32, yy, STEP_W - 30, more, s->failed || s->risk == STEP_NO ? a.t.danger : 0xFFF5A524, &wide) + 2;
		yy += 4;
		undo |= s->done && s->undo[0];
	}
	if (y + h >= bottom || b.busy)
		return;
	if (said[i].plan == PLAN_WAITS) {
		if (button(&a, x + 12, y + h - 38, 120, 28, L("Evet, yap"), B_MAIN))
			carry_out(i), a.again = 1;
		else if (button(&a, x + 140, y + h - 38, 100, 28, L("Hayır"), B_PLAIN))
			said[i].plan = PLAN_DROPPED, brain_note(&b, "The person said no to your steps."), a.again = 1;
	} else if (said[i].plan == PLAN_DONE && undo && button(&a, x + 12, y + h - 38, 120, 28, L("Geri al"), B_PLAIN)) {
		take_back(i), a.again = 1;
	}
}

static void draw(const struct field *f, int *scroll)
{
	int bottom = a.c.h - 60, w = MIN(a.c.w - 110, 520);
	fill(&a.c, 0, 0, a.c.w, a.c.h, a.t.bg);
	struct canvas c = clip(a.c, 0, 34, a.c.w, bottom - 34);
	int y = bottom - 8 + *scroll, top = y;
	for (int i = nsaid; i--;) {
		const char *s = said[i].s[0] ? said[i].s : "…";
		char wait[64];
		if (said[i].plan) {
			int h = plan_height(i);
			y -= h + 8, top = y;
			if (y <= bottom && y + h >= 34)
				plan_draw(&c, i, 16, y, h, bottom);
			continue;
		}
		if (!said[i].s[0] && b.busy && b.doing[0])
			fmt(wait, sizeof wait, "%s: %s", L("Bakıyor"), b.doing), s = wait;
		else if (!said[i].s[0] && b.busy && b.z.percent && b.z.percent < 100)
			fmt(wait, sizeof wait, L("Düşünüyor, %%%d"), b.z.percent), s = wait;
		int wide = 0, h = lines(NULL, 0, 0, w, s, 0, &wide) + 12;
		int x = said[i].mine ? a.c.w - wide - 40 : 16;
		y -= h + 8, top = y;
		if (y > bottom || y + h < 34)
			continue;
		rrect(&c, x, y, wide + 24, h, 10, said[i].mine ? a.t.accent : a.t.panel);
		lines(&c, x + 12, y + 8, w, s, said[i].mine ? a.t.on_accent : a.t.text, &wide);
	}
	if (*scroll > 0 && top > 42)
		*scroll = MAX(0, *scroll - (top - 42)), a.again = 1;
	fill(&a.c, 0, 0, a.c.w, 34, a.t.panel);
	fill(&a.c, 0, 33, a.c.w, 1, a.t.line);
	text_fit(&a.c, F_SMALL, 16, 10, a.c.w - 32, there ? L("Zekâ bu bilgisayarda çalışır, yazdıkların dışarı çıkmaz. Yanılabilir.") : L("Küçük bir deneme modeli. Sık sık yanlış ya da anlamsız yazar, ona güvenme."), a.t.muted);
	field_draw(&a.c, &a.t, f, 16, bottom + 10, a.c.w - 136, 36, L("Bir şey yaz"), a.focused);
}

int main(int c, char **v)
{
	char name[32], first[256] = "";
	struct field f = {{0}, 0};
	struct lm_chat chat;
	int scroll = 0;
	strlcpy(name, v[0], sizeof name);
	int service = !strcmp(name, "suggest"), line = !strcmp(name, "complete");
	there = !service && !line && zeka_there();
	if (!service && !line && !app_open(&a, N("Sohbet"), 620, 460))
		return 1;
	struct lm *m = there ? NULL : lm_open(model, (u64)(model_end - model));
	if (!m && !there) {
		eprint("%s\n", L("Bellek yetmedi"));
		return 1;
	}
	if (service)
		return serve(m);
	if (line)
		return complete(m, c, v);
	if (there)
		brain_warm(&b);
	for (int i = 1, n = 0; i < c; i++)
		n = MIN(n + fmt(first + n, sizeof first - (u64)n, i > 1 ? " %s" : "%s", v[i]), (int)sizeof first - 1);
	strlcpy(f.s, first, sizeof f.s);
	while (app_next(&a, busy ? there ? 60 : 0 : 500)) {
		int send = first[0] != 0;
		first[0] = 0;
		if (a.ev.type == EV_KEY && a.ev.ch == '\n')
			send = 1;
		else if (a.ev.type == EV_KEY && a.ev.key == 1)
			busy = 0, brain_stop(&b);
		else
			field_key(&f, &a.ev);
		if (a.ev.type == EV_WHEEL)
			scroll = MAX(0, scroll + (int)a.ev.key * 40);
		draw(&f, &scroll);
		if (busy) {
			if (button(&a, a.c.w - 108, a.c.h - 50, 92, 36, L("Durdur"), B_PLAIN))
				busy = 0, brain_stop(&b);
		} else if (button(&a, a.c.w - 108, a.c.h - 50, 92, 36, L("Gönder"), f.s[0] ? B_MAIN : B_OFF)) {
			send = 1;
		}
		app_show(&a);
		if (send && !busy && f.s[0]) {
			say(1, f.s), say(0, "");
			if (there)
				brain_ask(&b, f.s, NULL);
			else
				lm_ask(m, &chat, f.s, now_us());
			f = (struct field){{0}, 0};
			busy = 1, scroll = 0, a.again = 1;
		} else if (busy && there) {
			char *s = said[nsaid - 1].s;
			int more = brain_poll(&b, 0);
			strlcpy(s, b.say, 4096);
			if (!more) {
				busy = 0, a.again = 1;
				if (b.trouble)
					strlcpy(s, L(b.trouble), 4096);
				else
					settle(nsaid - 1);
			}
		} else if (busy) {
			char p[65];
			int k = lm_answer(m, &chat, p);
			if (k < 0 || chat.n - chat.from > 200) {
				busy = 0;
			} else {
				char *s = said[nsaid - 1].s;
				p[k] = 0;
				strlcpy(s + strlen(s), p + (!s[0] && p[0] == ' '), 4096 - strlen(s));
			}
			a.again = 1;
		}
	}
	return 0;
}
