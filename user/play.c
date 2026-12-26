// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// "play" plays a WAV file, one at a time in the whole system, and "volume" says how loud everything is.
#include "tone.h"

static int fail(const char *what, i64 e) { return eprint("%s: %s\n", what, e == E_NOENT && *what != '/' ? L("Bu bilgisayarda ses aygıtı yok") : error_text((int)e)), 1; }

static int volume(int c, char **v)
{
	struct settings s = settings_load();
	int was = s.sound;
	const char *w = c == 2 ? v[1] : "";
	if (!strcmp(w, "up"))
		s.sound = MIN(was + 1, SOUND_STEPS);
	else if (!strcmp(w, "down"))
		s.sound = MAX(was - 1, 0);
	else if (!strcmp(w, "off"))
		s.sound = 0;
	else if (!strcmp(w, "on"))
		s.sound = was ? was : 6;
	else if (*w >= '0' && *w <= '0' + SOUND_STEPS && !w[1])
		s.sound = *w - '0';
	else if (c != 1)
		return eprint("%s\n", L("volume, volume up, volume down, volume off, volume on ya da volume 0 ile 8 arası bir sayı")), 1;
	int e = s.sound == was ? 0 : settings_save(s);
	if (e < 0)
		return fail("/settings", e);
	print(s.sound ? L("Ses 8 üzerinden %d\n") : L("Ses kapalı\n"), s.sound);
	return 0;
}

static int left(void)  // Waits until everything was heard.
{
	while (SYS(SYS_SOUND, SOUND_LEFT) > 0)
		sleep_ms(20);
	sleep_ms(100);
	return 0;
}

static int number(const char *s)
{
	int v = 0;
	for (; *s >= '0' && *s <= '9' && v < 100000; s++)
		v = v * 10 + *s - '0';
	return *s ? -1 : v;
}

int main(int c, char **v)
{
	static short b[4096 * 2];
	struct wav w;
	if (!strcmp(v[0], "volume"))
		return volume(c, v);
	if (c < 2)
		return eprint("%s\n", L("play DOSYA.wav, play stop ya da play note HERTZ MİLİSANİYE")), 1;
	i64 e = SYS(SYS_SOUND, SOUND_LEFT);
	if (e < 0)
		return fail("play", e);
	if (!strcmp(v[1], "stop"))
		return SYS(SYS_SOUND, SOUND_SONG), 0;
	if (!strcmp(v[1], "note")) {
		int hz = c > 2 ? number(v[2]) : 440, ms = c > 3 ? number(v[3]) : 500;
		if (hz < 20 || ms < 1)
			return fail("play note", E_INVAL);
		return (e = tone_play(hz, ms, 80)) < 0 ? fail("play", e) : left();
	}
	int start = !strcmp(v[1], "start") && c > 2;  // Goes on by itself, so that the assistant need not wait.
	u64 size;
	u8 *f = (u8 *)read_file(v[1 + start], &size);
	if (!f)
		return eprint("%s: %s\n", v[1 + start], error_text(E_NOENT)), 1;
	if (wav_open(&w, f, size))
		return eprint("%s: %s\n", v[1 + start], L("Bu, çalabildiğim bir ses dosyası değil. WAV dosyalarını çalabilirim")), 1;
	if (start) {
		int child = spawn("/programs/play", (const char *[]){"play", v[2], NULL}, (int[]){-1, -1, -1}, SPAWN_DETACH);
		return child < 0 ? fail("play", child) : 0;
	}
	u64 at = 0;
	SYS(SYS_SOUND, SOUND_SONG);
	for (int n; (n = wav_read(&w, &at, b, 4096)) > 0;)
		for (int done = 0; done < n; done += (int)e)
			if ((e = SYS(SYS_SOUND, SOUND_PLAY, b + done * 2, n - done)) <= 0)
				return e != E_INTR;  // Another song began.
	return left();
}
