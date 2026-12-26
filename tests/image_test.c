// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Each picture in tests/pictures has beside it what another decoder made of it. Broken ones may be refused,
// but no byte is read or written where it does not belong.
#include "../user/image.h"

typedef struct file FILE;
int printf(const char *, ...), rand(void), fclose(FILE *), snprintf(char *, unsigned long, const char *, ...);
FILE *fopen(const char *, const char *);
unsigned long fread(void *, unsigned long, unsigned long, FILE *);
_Noreturn void exit(int);
#define CHECK(c) do { if (!(c)) { printf("image_test.c:%d: %s (%s)\n", __LINE__, #c, name); exit(1); } } while (0)

static u64 load(const char *n, const char *end, u8 *b, u64 max)
{
	char p[100];
	snprintf(p, sizeof p, "tests/pictures/%s.%s", n, end);
	FILE *f = fopen(p, "rb");
	u64 k = f ? fread(b, 1, max, f) : 0;
	if (f)
		fclose(f);
	return k;
}

int main(void)
{
	static const char *const N[] = {"rgb", "rgba", "grey", "greya", "pal", "pal4", "bw", "palclear", "clear", "stored", "woven", "deep", "j444", "j420", "j422", "jgrey", "jprog",
					"jprog444", "jopt", "jgreyprog", "jrestart", "jheld2", "jheld3", "jheld4", "jheld5", "jheld6", "jheld7", "jheld8"};
	static u8 f[1 << 17], want[1 << 17];
	for (int i = 0; i < LEN(N); i++) {
		const char *name = N[i];
		int jpeg = name[0] == 'j';
		u64 n = load(name, jpeg ? "jpg" : "png", f, sizeof f);
		struct image p;
		CHECK(load(name, "raw", want, sizeof want) > 8 && n);
		CHECK(!image_open(&p, f, n) && p.w == *(int *)want && p.h == ((int *)want)[1] && p.w == p.full_w);
		long off = 0;
		int worst = 0;
		for (int k = 0; k < p.w * p.h; k++) {
			const u8 *w = want + 8 + k * 4;
			int d[4] = {(int)(p.px[k] >> 16 & 255) - w[0], (int)(p.px[k] >> 8 & 255) - w[1], (int)(p.px[k] & 255) - w[2], (int)(p.px[k] >> 24) - w[3]};
			for (int c = 0; c < 4; c++)
				if (w[3] || c == 3)
					off += d[c] < 0 ? -d[c] : d[c], worst = MAX(worst, d[c] < 0 ? -d[c] : d[c]);
		}
		// A JPEG is not the same everywhere: each decoder rounds and spreads the colours in its own way.
		int whole = !jpeg || p.w == 0;
		if (whole ? worst > 0 : off / (p.w * p.h * 3.) > 3.5)
			printf("%s: off by %.2f, at most %d\n", name, off / (p.w * p.h * 3.), worst);
		CHECK(whole ? !worst : off / (p.w * p.h * 3.) <= 3.5);
		free(p.px);
		for (int t = 0; t < 700; t++) {
			u64 size = t % 4 ? n : (u64)rand() % n;
			u8 *g = malloc(size + !size);
			memcpy(g, f, size);
			for (int k = rand() % 8; k && size; k--)
				g[t % 2 ? (u64)rand() % size : (u64)rand() % MIN(size, 700)] = (u8)rand();
			if (!image_open(&p, g, size)) {
				CHECK(p.w > 0 && p.h > 0 && (u64)p.w * (u64)p.h <= IMAGE_DOTS);
				u32 all = 0;
				for (int k = 0; k < p.w * p.h; k++)
					all ^= p.px[k];
				CHECK(all || !all);
			}
			free(p.px), free(g);
		}
	}
	printf("image: ok, %d pictures\n", LEN(N));
	return 0;
}
