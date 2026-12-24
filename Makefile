# Sezgi builds with Apple's clang and the lld that comes with Rust, or with any
# clang and ld.lld. Nothing is downloaded.
B := build
LLD := $(shell command -v ld.lld || echo "$$(rustc --print sysroot)/lib/rustlib/$$(rustc -vV | sed -n 's/host: //p')/bin/rust-lld -flavor gnu")
CC := clang --target=aarch64-none-elf
WARN := -Wall -Wextra -Werror
KFLAGS := -march=armv8.2-a -mgeneral-regs-only -ffreestanding -fno-builtin -O2 -g $(WARN)
UFLAGS := -march=armv8.2-a -ffreestanding -fno-builtin -fno-math-errno -O2 -g $(WARN)
HOST := clang -O1 -g -fsanitize=address,undefined $(WARN)

KOBJ := $(patsubst kernel/%.c,$(B)/k/%.o,$(wildcard kernel/*.c)) $(B)/k/boot.o $(B)/k/programs.o
APPS := masa kabuk terminal dosyalar not gorevler hesap yilan takvim cizim ayarlar sohbet araclar sinama
ELFS := $(APPS:%=$(B)/%.elf)
# The programs that a person can start: name:image:name in lists of processes.
same = $(foreach n,$(1),$(n):$(2):$(n))
other = $(foreach p,$(1),$(firstword $(subst =, ,$(p))):$(2):$(lastword $(subst =, ,$(p))))
NAMES := $(foreach n,masa kabuk terminal dosyalar not hesap takvim ayarlar sohbet,$(n):$(n):$(n)) \
	$(call same,tamamla öneri,sohbet) chat:sohbet:sohbet complete:sohbet:tamamla \
	görevler:gorevler:görevler yılan:yilan:yılan çizim:cizim:çizim sınama:sinama:sınama \
	gorevler:gorevler:görevler yilan:yilan:yılan cizim:cizim:çizim sinama:sinama:sınama bozuk:sinama:bozuk \
	files:dosyalar:dosyalar editor:not:not tasks:gorevler:görevler calculator:hesap:hesap calendar:takvim:takvim \
	paint:cizim:çizim snake:yilan:yılan settings:ayarlar:ayarlar selftest:sinama:sınama \
	$(call same,ls cat echo rm mkdir mv cp geçmiş geri süreç öldür durum tarih ara sor kapat yardım dil izin,araclar) \
	$(call other,gecmis=geçmiş surec=süreç oldur=öldür yardim=yardım history=geçmiş restore=geri ps=süreç kill=öldür \
	status=durum date=tarih grep=ara ask=sor off=kapat help=yardım lang=dil rights=izin,araclar)

# Keep the object files between builds.
.SECONDARY:
.PHONY: all run check test-host test-boot train clean hooks
all: $(B)/sezgi.elf

$(B)/k/%.o: kernel/%.c kernel/kernel.h include/abi.h Makefile | $(B)/k
	$(CC) $(KFLAGS) -c $< -o $@
$(B)/k/boot.o: kernel/boot.S | $(B)/k
	$(CC) -march=armv8.2-a -c $< -o $@
$(B)/u/%.o: user/%.c $(wildcard user/*.h) mind/mind.h include/abi.h Makefile | $(B)/u
	$(CC) $(UFLAGS) -c $< -o $@
$(B)/u/gfx.o: assets/fonts.bin
$(B)/u/mind.o: mind/mind.c mind/mind.h mind/exp.h assets/mind.bin | $(B)/u
	$(CC) $(UFLAGS) -c $< -o $@
# The model needs the vector instructions for sums of 8-bit numbers.
$(B)/u/anka.o: mind/anka.c mind/anka.h mind/exp.h | $(B)/u
	$(CC) $(UFLAGS) -march=armv8.2-a+dotprod -c $< -o $@
$(B)/u/sohbet.o: assets/anka.bin mind/anka.h
$(B)/u/crt.o: user/crt.S | $(B)/u
	$(CC) -c $< -o $@

LINK = $(LLD) -T user/link.ld -z max-page-size=4096 --gc-sections -s -o $@ $^
$(B)/masa.elf: $(addprefix $(B)/u/,crt.o masa.o ask.o mind.o gfx.o settings.o lib.o)
	$(LINK)
$(B)/araclar.elf: $(addprefix $(B)/u/,crt.o araclar.o ask.o mind.o settings.o lib.o)
	$(LINK)
$(B)/sohbet.elf: $(addprefix $(B)/u/,crt.o sohbet.o anka.o gfx.o settings.o lib.o)
	$(LINK)
$(B)/kabuk.elf $(B)/sinama.elf: $(B)/%.elf: $(B)/u/crt.o $(B)/u/%.o $(B)/u/settings.o $(B)/u/lib.o
	$(LINK)
$(B)/%.elf: $(B)/u/crt.o $(B)/u/%.o $(B)/u/gfx.o $(B)/u/settings.o $(B)/u/lib.o
	$(LINK)

$(B)/programs.S: $(ELFS) Makefile
	@{ echo '.section .rodata'; \
	for a in $(APPS); do printf '.balign 16\nimg_%s: .incbin "$(B)/%s.elf"\nend_%s:\n' $$a $$a $$a; done; \
	i=0; for a in $(NAMES); do printf 'name_%d: .asciz "%s"\nshown_%d: .asciz "%s"\n' $$i "$${a%%:*}" $$i "$${a##*:}"; i=$$((i+1)); done; \
	printf '.balign 8\n.global programs\nprograms:\n'; \
	i=0; for a in $(NAMES); do b="$${a#*:}"; printf '.quad name_%d, img_%s, end_%s, shown_%d\n' $$i "$${b%%:*}" "$${b%%:*}" $$i; i=$$((i+1)); done; \
	echo '.quad 0, 0, 0, 0'; } > $@
$(B)/k/programs.o: $(B)/programs.S | $(B)/k
	$(CC) -c $< -o $@
$(B)/sezgi.elf: $(KOBJ) kernel/link.ld
	$(LLD) -T kernel/link.ld -z max-page-size=4096 -o $@ $(KOBJ)

$(B)/k $(B)/u:
	mkdir -p $@

run: all
	python3 tools/run.py

train: | $(B)/k
	clang -O3 $(WARN) mind/train.c -o $(B)/train -lm
	$(B)/train

test-host: | $(B)/k
	$(HOST) tests/fs_test.c kernel/fs.c kernel/crc.c -o $(B)/fs_test
	$(HOST) tests/mind_test.c mind/mind.c -o $(B)/mind_test
	$(HOST) -O2 tests/anka_test.c mind/anka.c -o $(B)/anka_test
	python3 tests/text_test.py
	$(B)/fs_test & p=$$!; $(B)/anka_test & q=$$!; $(B)/mind_test && wait $$p && wait $$q

test-boot: all
	python3 tests/boot_test.py

check: all
	@$(MAKE) -j2 test-host test-boot

hooks:
	git config core.hooksPath .githooks
clean:
	rm -rf $(B)
