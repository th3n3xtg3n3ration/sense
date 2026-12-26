// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Measures the network that ships, on sentences it has never seen.
#include <stdio.h>
#include <string.h>
#include "../mind/mind.h"

int main(int argc, char **argv)
{
	char s[512], sub[128];
	float p[IN_COUNT];
	int n = 0, ok = 0, wrong = 0;
	FILE *f = fopen("mind/eval.txt", "r");
	while (fgets(s, sizeof s, f)) {
		s[strcspn(s, "\n")] = 0;
		char *t = strchr(s, '\t');
		if (*s == '#' || !t)
			continue;
		*t++ = 0;
		enum intent g = mind_guess(t, p);
		n++;
		if (!strcmp(INTENT_NAMES[g], s)) {
			ok++;
			continue;
		}
		wrong += g != IN_bilinmeyen;  // Doing the wrong thing is worse than asking again.
		if (argc > 1)
			printf("  %-10s -> %-10s %.2f  %s\n", s, INTENT_NAMES[g], (double)p[g], t);
		(void)argv;
	}
	fclose(f);
	printf("mind: %d of %d right, %d would do the wrong thing\n", ok, n, wrong);
	static const char *subjects[][3] = {
		{"notal", "not al: süt al", "süt al"},
		{"notal", "pazartesi dişçiye git diye not al", "pazartesi dişçiye git"},
		{"bul", "bütçe dosyasını bulur musun", "bütçe"},
		{"bul", "icinde kira gecen dosyayi bul", "kira"},
		{"notal", "remind me of the tea", "tea"},
		{"bul", "where is my budget file", "budget"},
	};
	for (int i = 0; i < 6; i++) {
		mind_subject(strcmp(subjects[i][0], "bul") ? IN_notal : IN_bul, subjects[i][1], sub, sizeof sub);
		if (strcmp(sub, subjects[i][2])) {
			printf("subject of \"%s\" is \"%s\"\n", subjects[i][1], sub);
			return 1;
		}
	}
	return ok * 100 < n * 80 || wrong * 100 > n * 10;
}
