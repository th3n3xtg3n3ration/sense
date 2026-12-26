// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Sense's understanding: a small neural network that tells which of the things
// the system can do a sentence asks for. It only names an action. What the
// action does, and whether it needs a yes, is decided by ordinary code.
#pragma once

#define INTENTS(X) \
	X(bilinmeyen) X(hesap) X(terminal) X(dosyalar) X(not) X(gorevler) X(yilan) X(notal) X(bul) X(saat) \
	X(tarih) X(bellek) X(disk) X(sure) X(koyu) X(acik) X(kapat) X(yeniden) X(pencere) X(yardim) \
	X(takvim) X(cizim) X(ayarlar) X(turkce) X(ingilizce) X(gezgin)
enum intent {
#define X(n) IN_##n,
	INTENTS(X)
#undef X
	IN_COUNT
};
extern const char *const INTENT_NAMES[IN_COUNT];

#define FEATURES 4096
#define HIDDEN 40
#define MAX_FEATS 512

// Lowers the letters, and writes Turkish ones without their marks, so that
// "ışığı aç" and "isigi ac" are the same.
int mind_fold(const char *s, char *out, int max);
int mind_features(const char *s, unsigned short *out);
// Fills p with the probability of each intent and returns the most likely one,
// or IN_bilinmeyen when nothing is likely enough.
enum intent mind_guess(const char *s, float p[IN_COUNT]);
// The part of the sentence that the action is about: the text of a note, or
// the words to look for.
void mind_subject(enum intent i, const char *s, char *out, int max);
