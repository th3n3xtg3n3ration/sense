// What each program may do. The table is part of the kernel, so no program can
// change it. A program that is not in it, such as one from the disk, may compute,
// open windows, and use the one file that it was opened with.
#include "kernel.h"

#define ANY_FILE (R_READ | R_WRITE | R_DOCS | R_SET)

static const struct { const char *name; u32 rights; } T[] = {
	{"masa", R_DESK | R_LAUNCH | R_READ | R_DOCS | R_SET | R_CLIP | R_PROCS | R_POWER},
	{"kabuk", R_LAUNCH | ANY_FILE},
	{"terminal", R_LAUNCH | R_CLIP},
	{"dosyalar", R_LAUNCH | ANY_FILE | R_CLIP},
	{"not", R_DOCS | R_FILE | R_CLIP},
	{"çizim", R_DOCS | R_FILE},
	{"görevler", R_PROCS | R_KILL},
	{"ayarlar", R_SET | R_CLIP},
	{"hesap", R_CLIP},
	{"sohbet", R_CLIP},
	{"gezgin", R_NET | R_CLIP}, {"getir", R_NET}, {"adres", R_NET},
	{"ls", R_READ}, {"cat", R_READ}, {"ara", R_READ}, {"geçmiş", R_READ},
	{"rm", ANY_FILE}, {"mv", ANY_FILE}, {"cp", ANY_FILE}, {"mkdir", ANY_FILE}, {"geri", ANY_FILE},
	{"süreç", R_PROCS},
	{"öldür", R_PROCS | R_KILL},
	{"kapat", R_POWER},
	{"dil", R_SET},
	{"sor", R_LAUNCH | R_READ | R_DOCS | R_SET},
	{"sınama", ANY_FILE | R_FILE}, {"bozuk", ANY_FILE | R_FILE},
	// These need nothing of the kind, and are here so that one can see it.
	{"takvim", 0}, {"yılan", 0}, {"tamamla", 0}, {"öneri", 0}, {"echo", 0}, {"durum", 0}, {"tarih", 0},
	{"yardım", 0}, {"izin", 0}, {"ağ", 0},
};

u32 rights_of(const struct program *g)
{
	if (!g)
		return R_FILE;
	for (u64 i = 0; i < sizeof T / sizeof *T; i++)
		if (!strcmp(T[i].name, g->shown))
			return T[i].rights;
	return 0;
}

static int under(const char *path, const char *dir, u64 n) { return !strncmp(path, dir, n) && path[n] == '/'; }

// May this process read or change the file or folder? The path is a full one.
int may(const struct proc *p, const char *path, int write)
{
	u32 r = p->rights;
	if (r & R_WRITE || (!write && r & R_READ))
		return 1;
	if (p->grant[0] && !strcmp(path, p->grant))
		return 1;
	if (r & R_DOCS && (under(path, "/belgeler", 9) || (!write && !strcmp(path, "/belgeler"))))
		return 1;
	if (r & R_SET && (under(path, "/ayar", 5) || (!write && !strcmp(path, "/ayar"))))
		return 1;
	// Every program has to know the language and the colours.
	return !write && !strcmp(path, "/ayar/ayarlar.txt");
}
