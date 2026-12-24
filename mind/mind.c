#include "mind.h"

unsigned long strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, unsigned long n);

const char *const INTENT_NAMES[IN_COUNT] = {
#define X(n) #n,
	INTENTS(X)
#undef X
};

// Returns the plain form of the character at s, and its length in bytes.
static int plain(const unsigned char *s, int *len)
{
	static const struct { unsigned char a, b; char c; } T[] = {
		{0xC4, 0xB1, 'i'}, {0xC4, 0xB0, 'i'}, {0xC4, 0x9F, 'g'}, {0xC4, 0x9E, 'g'}, {0xC5, 0x9F, 's'},
		{0xC5, 0x9E, 's'}, {0xC3, 0xBC, 'u'}, {0xC3, 0x9C, 'u'}, {0xC3, 0xB6, 'o'}, {0xC3, 0x96, 'o'},
		{0xC3, 0xA7, 'c'}, {0xC3, 0x87, 'c'}, {0xC3, 0xA2, 'a'}, {0xC3, 0xAE, 'i'}, {0xC3, 0xBB, 'u'},
	};
	*len = 1;
	if (*s >= 'A' && *s <= 'Z')
		return *s + 32;
	if (*s >= '0' && *s <= '9')
		return '0';
	if (*s >= 'a' && *s <= 'z')
		return *s;
	if (*s < 0xC0)
		return *s == '\'' ? 0 : ' ';
	*len = *s >= 0xE0 ? 3 : 2;
	for (int i = 1; i < *len; i++)
		if ((s[i] & 0xC0) != 0x80)
			return *len = i, ' ';
	for (unsigned i = 0; i < sizeof T / sizeof *T; i++)
		if (T[i].a == s[0] && T[i].b == s[1])
			return T[i].c;
	return ' ';
}

int mind_fold(const char *str, char *out, int max)
{
	const unsigned char *s = (const unsigned char *)str;
	int n = 0;
	for (int len; *s; s += len) {
		int c = plain(s, &len);
		if (!c || (c == ' ' && (!n || out[n - 1] == ' ')))
			continue;
		if (n + 1 < max)
			out[n++] = (char)c;
	}
	while (n && out[n - 1] == ' ')
		n--;
	out[n] = 0;
	return n;
}

static unsigned hash(const char *s, int n, unsigned seed)
{
	unsigned h = 2166136261u ^ seed;
	while (n--)
		h = (h ^ (unsigned char)*s++) * 16777619u;
	return (h ^ h >> 15) % FEATURES;
}

int mind_features(const char *s, unsigned short *out)
{
	char b[260];
	int n = 0, prev = -1;
	b[0] = ' ';
	int len = mind_fold(s, b + 1, 256) + 1;
	b[len++] = ' ';
	for (int i = 0; i < len - 1; i++) {
		if (b[i] == ' ') {
			int e = i + 1;
			while (e < len && b[e] != ' ')
				e++;
			if (n < MAX_FEATS - 4 && e > i + 1) {
				out[n++] = (unsigned short)hash(b + i, e - i, 1);
				if (prev >= 0)
					out[n++] = (unsigned short)hash(b + prev, e - prev, 2);
				prev = i;
			}
		}
		for (int k = 3; k <= 4; k++)
			if (i + k <= len && n < MAX_FEATS - 4)
				out[n++] = (unsigned short)hash(b + i, k, 3);
	}
	return n;
}

#ifndef TRAINING
#ifdef __APPLE__  // The tests run on the host.
#define RODATA ".const\n"
#define SYM "_weights: "
#else
#define RODATA ".section .rodata\n"
#define SYM "weights: "
#endif
asm(RODATA ".balign 16\n" SYM ".incbin \"assets/mind.bin\"\n.text\n");
extern const struct {
	float scale_in, scale_out, bias[HIDDEN], bias_out[IN_COUNT];
	signed char in[FEATURES][HIDDEN], out[HIDDEN][IN_COUNT];
} weights;

static float exp_(float x)
{
	if (x < -60)
		return 0;
	int k = (int)(x * 1.44269504f + (x < 0 ? -0.5f : 0.5f));
	float r = x - (float)k * 0.69314718f;
	union { int i; float f; } two = {(k + 127) << 23};
	return two.f * (1 + r * (1 + r * (0.5f + r * (0.1666667f + r * (0.0416667f + r * 0.0083333f)))));
}

enum intent mind_guess(const char *s, float p[IN_COUNT])
{
	unsigned short f[MAX_FEATS];
	int n = mind_features(s, f), best = 0;
	float h[HIDDEN], top = -1e9f, sum = 0;
	for (int i = 0; i < IN_COUNT; i++)
		p[i] = 0;
	if (!n)
		return IN_bilinmeyen;
	float k = weights.scale_in / __builtin_sqrtf((float)n);
	for (int j = 0; j < HIDDEN; j++) {
		int a = 0;
		for (int i = 0; i < n; i++)
			a += weights.in[f[i]][j];
		h[j] = (float)a * k + weights.bias[j];
		if (h[j] < 0)
			h[j] = 0;
	}
	for (int o = 0; o < IN_COUNT; o++) {
		p[o] = weights.bias_out[o];
		for (int j = 0; j < HIDDEN; j++)
			p[o] += h[j] * (float)weights.out[j][o] * weights.scale_out;
		if (p[o] > top)
			top = p[o], best = o;
	}
	for (int o = 0; o < IN_COUNT; o++)
		sum += p[o] = exp_(p[o] - top);
	for (int o = 0; o < IN_COUNT; o++)
		p[o] /= sum;
	return p[best] < 0.6f ? IN_bilinmeyen : (enum intent)best;
}
#endif

static int listed(const char *w, const char *list)
{
	unsigned long n = strlen(w);
	for (; *list; list++) {
		if (!strncmp(list, w, n) && (list[n] == ' ' || !list[n]))
			return 1;
		while (*list && *list != ' ')
			list++;
		if (!*list)
			break;
	}
	return 0;
}

static const char NOTE_WORDS[] =
	"not notu notlara notlarima notlarim al alir alsana alin et eder edin ekle ekler yaz yazar kaydet misin musun "
	"mi lutfen bana benim icin sunu bunu bir yeni hatirlat hatirla unutma olarak diye kenara hey sezgi hemen simdi "
	"notlar the a an to of about that me my take make note notes down write remind remember please add";
static const char FIND_WORDS[] =
	"dosya dosyasi dosyasini dosyami dosyam dosyayi dosyalari dosyalarini belge belgesi belgesini belgemi belgem "
	"belgeyi bul bulur bulsana ara arat arar misin musun mi lutfen bana benim nerede nerde neredeydi adli isimli "
	"olan su bu o bir hangi klasorde klasorunde var hey sezgi icin goster notunu notumu notum gecen icinde nereye "
	"koydum kaydettim kaydetmistim the a my file files document where is find look search for please called named did i put save me";

void mind_subject(enum intent intent, const char *s, char *out, int max)
{
	const char *list = intent == IN_notal ? NOTE_WORDS : FIND_WORDS, *a = s, *b;
	int n = 0;
	// After a colon everything belongs to the subject.
	for (const char *c = s; *c; c++)
		if (*c == ':' && c[1] == ' ') {
			for (c += 2; *c && n + 1 < max; c++)
				out[n++] = *c;
			out[n] = 0;
			return;
		}
	// Otherwise the words of the request are taken off its two ends.
	for (int side = 0; side < 2; side++) {
		if (!side)
			b = s + strlen(s);
		while (a < b) {
			char w[64], f[64];
			int len = 0;
			if (!side) {
				while (a < b && *a == ' ')
					a++;
				while (a + len < b && a[len] != ' ')
					len++;
			} else {
				while (b > a && b[-1] == ' ')
					b--;
				while (b - len > a && b[-len - 1] != ' ')
					len++;
			}
			if (!len || len >= 63)
				break;
			for (int i = 0; i < len; i++)
				w[i] = side ? b[i - len] : a[i];
			w[len] = 0;
			mind_fold(w, f, sizeof f);
			if (f[0] && !listed(f, list))
				break;
			if (!side)
				a += len;
			else
				b -= len;
		}
	}
	while (a < b && n + 1 < max)
		out[n++] = *a++;
	out[n] = 0;
}
