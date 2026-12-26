// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#include "kernel.h"

static const char welcome[] =
	"Welcome to Sense.\n\n"
	"Click the bar at the top or press Ctrl+Space, and write what you want in\n"
	"your own words:\n\n"
	"  open the calculator\n"
	"  take a note: buy bread\n"
	"  remind me to drink tea in 10 minutes\n"
	"  how much memory is left\n"
	"  12 * (3 + 4)\n\n"
	"Nothing that you save on this computer is lost. When you change or delete a\n"
	"file, the older version stays. Press History in the Files program to see it.\n\n"
	"Türkçe için sağ üstteki EN yazısına tıkla ya da şunu yaz: türkçeye geç\n";

static void disk_loads(void)
{
	clock_base = MAX(clock_base, fs_newest);
	// The folders had Turkish names before version 0.7.
	if (fs_rename("/belgeler", "/documents") == 0)
		fs_rename("/documents/notlar.txt", "/documents/notes.txt");
	if (fs_rename("/ayar", "/settings") == 0)
		fs_rename("/settings/hatırlatma.txt", "/settings/reminders.txt");
	install_load(), limits_load();
}

static void open_disk(void)
{
	static u8 first[512];
	if (!disk_sectors) {
		kprintf("disk: none, files will not be kept\n");
		return;
	}
	int e = fs_mount(disk_sectors);
	if (e == E_PERM)
		e = next_key();
	if (e == E_PERM) {
		kprintf("disk: locked\n");
		return;
	}
	if (e == E_NOENT) {
		// Only an empty disk is formatted. Anything else belongs to somebody.
		disk_rw(0, first, 1, 0);
		for (int i = 0; i < 512; i++)
			if (first[i]) {
				kprintf("disk: holds something else, left alone\n");
				return;
			}
		e = fs_format(disk_sectors);
		if (!e) {
			fs_mkdir("/documents");
			fs_mkdir("/settings");
			fs_write("/documents/welcome.txt", welcome, sizeof welcome - 1);
		}
	}
	if (!e)
		disk_loads();
	kprintf("disk: %u MB, %s\n", (u32)(disk_sectors >> 11), e ? "cannot be used" : "ready");
}

void disk_ready(void)
{
	disk_loads();
	next_begin();
}

static int start(const char *path, struct file *con)
{
	const char *name = path + 10;
	struct file *f[3] = {con, con, con};
	return proc_spawn(path, name, (int)strlen(name) + 1, f, cur->pid, "/", NULL, 0, 0);
}

void kmain(u64 magic)
{
	pi = magic == PI_MAGIC;
	uart_init();
	kprintf("\nSense\n");
	u32 mb = ram_size_mb();
	if (pi && !mb)
		panic("Sense needs a Raspberry Pi 4 with 2 GB or more");
	if (mb < 128)
		panic("%u MB of memory is not enough", mb);
	mem_init((MIN((u64)mb, 8192) << 20) - next_room(magic));
	kprintf("memory: %u MB\n", mb);
	if (model_mb)
		kprintf("model: %u MB\n", model_mb);
	gic_init();
	timer_init();
	virtio_init();
	open_disk();
	proc_init();
	cpu_start_others();
	next_begin();
	int screen = !fb_init(2560, 1600);
	kprintf("screen: %s\n", screen ? "2560x1600" : "none");

	struct file *con = file_new(F_CONSOLE);
	int shell = 0, desk = 0;
	for (;;) {
		int began = 0;
		if (!shell || proc_wait(shell) != E_AGAIN)
			shell = start("/programs/shell", con), began++;
		if (screen && (!desk || proc_wait(desk) != E_AGAIN))
			desk = start("/programs/desktop", con), began++;
		next_beat(began);
		usb_work();
		fs_tidy();
		sleep_on(&shell, now_us() + 300000);
	}
}
