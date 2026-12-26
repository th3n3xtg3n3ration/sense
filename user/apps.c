// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The programs with a window, in the order in which ask() knows them.
#include "ask.h"
#include "gfx.h"

const struct appinfo APPS[11] = {
	{"studio", N("Studio"), 11, -1}, 	{"files", N("Dosyalar"), 1, IN_dosyalar}, {"editor", N("Not Defteri"), 2, IN_not}, {"terminal", N("Terminal"), 0, IN_terminal},
	{"tasks", N("Görevler"), 3, IN_gorevler}, {"calculator", N("Hesap Makinesi"), 4, IN_hesap}, {"calendar", N("Takvim"), 7, IN_takvim},
	{"paint", N("Çizim"), 6, IN_cizim},
	{"browser", N("Gezgin"), 10, IN_gezgin}, {"chat", N("Sohbet"), 9, -1}, {"settings", N("Ayarlar"), 8, IN_ayarlar},
};
