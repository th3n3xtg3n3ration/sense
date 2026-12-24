#include "kernel.h"

static const char welcome[] =
	"Sezgi'ye hoş geldin.\n\n"
	"Üstteki çubuğa tıkla ya da Ctrl+Boşluk bas, sonra ne istediğini kendi\n"
	"sözlerinle yaz:\n\n"
	"  hesap makinesini aç\n"
	"  not al: akşam ekmek al\n"
	"  10 dakika sonra çayı hatırlat\n"
	"  ne kadar bellek kaldı\n"
	"  12 * (3 + 4)\n\n"
	"Bu bilgisayarda hiçbir kayıt kaybolmaz. Bir dosyayı kaydettiğinde ya da\n"
	"sildiğinde eski hali durur. Dosyalar uygulamasında Geçmiş düğmesine bas.\n\n"
	"For English, click TR at the top right, or write: switch to English\n";

static void open_disk(void)
{
	static u8 first[512];
	if (!disk_sectors) {
		kprintf("disk: none, files will not be kept\n");
		return;
	}
	int e = fs_mount(disk_sectors);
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
			fs_mkdir("/belgeler");
			fs_mkdir("/ayar");
			fs_write("/belgeler/karşılama.txt", welcome, sizeof welcome - 1);
		}
	}
	kprintf("disk: %u MB, %s\n", (u32)(disk_sectors >> 11), e ? "cannot be used" : "ready");
}

static int start(const char *path, struct file *con)
{
	const char *name = path + 9;
	struct file *f[3] = {con, con, con};
	return proc_spawn(path, name, (int)strlen(name) + 1, f, cur->pid, "/");
}

void kmain(void)
{
	uart_init();
	kprintf("\nSezgi\n");
	u32 mb = ram_size_mb();
	if (mb < 128)
		panic("%u MB of memory is not enough", mb);
	mem_init(MIN((u64)mb, 8192) << 20);
	kprintf("memory: %u MB\n", mb);
	gic_init();
	timer_init();
	virtio_init();
	open_disk();
	proc_init();
	cpu_start_others();
	int screen = !fb_init(1280, 800);
	kprintf("screen: %s\n", screen ? "1280x800" : "none");

	struct file *con = file_new(F_CONSOLE);
	int shell = 0, desk = 0;
	for (;;) {
		if (!shell || proc_wait(shell) != E_AGAIN)
			shell = start("/program/kabuk", con);
		if (screen && (!desk || proc_wait(desk) != E_AGAIN)) {
			desk = start("/program/masa", con);
			for (int i = 0; i < NPROC; i++)
				if (desk > 0 && procs[i].pid == desk)
					procs[i].is_desk = 1;
		}
		sleep_on(&shell, now_us() + 300000);
	}
}
