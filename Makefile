# Sezgi builds with Apple's clang and the lld that comes with Rust, or with any
# clang and ld.lld. Nothing is downloaded.
B := build
LLD := $(shell command -v ld.lld || echo "$$(rustc --print sysroot)/lib/rustlib/$$(rustc -vV | sed -n 's/host: //p')/bin/rust-lld -flavor gnu")
CC := clang --target=aarch64-none-elf
WARN := -Wall -Wextra -Werror
KFLAGS := -march=armv8.2-a -mgeneral-regs-only -ffreestanding -fno-builtin -O2 -g $(WARN)
UFLAGS := -march=armv8.2-a -ffreestanding -fno-builtin -fno-math-errno -O2 -g $(WARN)
HOST := clang -O1 -g -fsanitize=address,undefined $(WARN)
BUILTIN := -fno-builtin -Wno-incompatible-library-redeclaration

KOBJ := $(patsubst kernel/%.c,$(B)/k/%.o,$(wildcard kernel/*.c)) $(B)/k/boot.o $(B)/k/programs.o
APPS := masa kabuk terminal dosyalar not gorevler hesap yilan takvim cizim ayarlar sohbet gezgin getir araclar sinama
ELFS := $(APPS:%=$(B)/%.elf)
# The programs that a person can start: name:image:name in lists of processes.
same = $(foreach n,$(1),$(n):$(2):$(n))
other = $(foreach p,$(1),$(firstword $(subst =, ,$(p))):$(2):$(lastword $(subst =, ,$(p))))
NAMES := $(foreach n,masa kabuk terminal dosyalar not hesap takvim ayarlar sohbet gezgin,$(n):$(n):$(n)) \
	$(call same,tamamla öneri,sohbet) chat:sohbet:sohbet browser:gezgin:gezgin complete:sohbet:tamamla \
	görevler:gorevler:görevler yılan:yilan:yılan çizim:cizim:çizim sınama:sinama:sınama \
	gorevler:gorevler:görevler yilan:yilan:yılan cizim:cizim:çizim sinama:sinama:sınama bozuk:sinama:bozuk \
	files:dosyalar:dosyalar editor:not:not tasks:gorevler:görevler calculator:hesap:hesap calendar:takvim:takvim \
	paint:cizim:çizim snake:yilan:yılan settings:ayarlar:ayarlar selftest:sinama:sınama \
	$(call same,getir ağ adres,getir) $(call other,ag=ağ net=ağ fetch=getir lookup=adres,getir) \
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
$(B)/u/mind.o: mind/mind.c mind/mind.h mind/exp.h assets/mind.bin | $(B)/u
	$(CC) $(UFLAGS) -c $< -o $@
# The model needs the vector instructions for sums of 8-bit numbers.
$(B)/u/anka.o: mind/anka.c mind/anka.h mind/exp.h | $(B)/u
	$(CC) $(UFLAGS) -march=armv8.2-a+dotprod -c $< -o $@
$(B)/u/sohbet.o: assets/anka.bin mind/anka.h
$(B)/u/web.o: assets/roots.bin
$(B)/u/crypto.o: user/crypto.c user/crypto.h Makefile | $(B)/u
	$(CC) $(UFLAGS) -march=armv8.2-a+aes -c $< -o $@
$(B)/u/crt.o: user/crt.S | $(B)/u
	$(CC) -c $< -o $@

LINK = $(LLD) -T user/link.ld -z max-page-size=4096 --gc-sections -s -o $@ $^
$(B)/masa.elf: $(addprefix $(B)/u/,crt.o masa.o ask.o http.o mind.o gfx.o settings.o lib.o)
	$(LINK)
$(B)/araclar.elf: $(addprefix $(B)/u/,crt.o araclar.o ask.o http.o mind.o settings.o lib.o)
	$(LINK)
$(B)/sohbet.elf: $(addprefix $(B)/u/,crt.o sohbet.o anka.o gfx.o settings.o lib.o)
	$(LINK)
$(B)/gezgin.elf: $(addprefix $(B)/u/,crt.o gezgin.o html.o http.o gfx.o settings.o lib.o)
	$(LINK)
$(B)/getir.elf: $(addprefix $(B)/u/,crt.o getir.o web.o http.o tls.o x509.o crypto.o settings.o lib.o)
	$(LINK)
$(B)/kabuk.elf $(B)/sinama.elf: $(B)/%.elf: $(B)/u/crt.o $(B)/u/%.o $(B)/u/settings.o $(B)/u/lib.o
	$(LINK)
$(B)/%.elf: $(B)/u/crt.o $(B)/u/%.o $(B)/u/gfx.o $(B)/u/settings.o $(B)/u/lib.o
	$(LINK)

$(B)/programs.S: $(ELFS) assets/fonts.bin Makefile
	@{ echo '.section .rodata'; \
	for a in $(APPS); do printf '.balign 16\nimg_%s: .incbin "$(B)/%s.elf"\nend_%s:\n' $$a $$a $$a; done; \
	i=0; for a in $(NAMES); do printf 'name_%d: .asciz "%s"\nshown_%d: .asciz "%s"\n' $$i "$${a%%:*}" $$i "$${a##*:}"; i=$$((i+1)); done; \
	printf '.balign 8\n.global programs\nprograms:\n'; \
	i=0; for a in $(NAMES); do b="$${a#*:}"; printf '.quad name_%d, img_%s, end_%s, shown_%d\n' $$i "$${b%%:*}" "$${b%%:*}" $$i; i=$$((i+1)); done; \
	echo '.quad 0, 0, 0, 0'; \
	printf '.balign 4096\n.global fonts_bin, fonts_end\nfonts_bin: .incbin "assets/fonts.bin"\n.balign 4096\nfonts_end:\n'; } > $@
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

# The tests on the host are built side by side, and only when something changed.
HTESTS := $(addprefix $(B)/,fs_test mind_test anka_test net_test web_test tls_test)
SRC_fs_test := kernel/fs.c kernel/crc.c
SRC_mind_test := mind/mind.c
SRC_anka_test := mind/anka.c
SRC_web_test := user/http.c user/html.c
SRC_tls_test := user/tls.c user/x509.c user/crypto.c
$(B)/anka_test: EXTRA := -O2
$(B)/web_test: EXTRA := $(BUILTIN)
$(B)/tls_test: EXTRA := $(BUILTIN) -march=armv8.2-a+aes
$(HTESTS): $(B)/%: tests/%.c $(wildcard kernel/*.[ch] user/*.[ch] mind/*.[ch] include/*.h assets/*.bin) Makefile | $(B)/k
	$(HOST) $(EXTRA) $< $(SRC_$*) -o $@

test-host: $(HTESTS)
	python3 tests/text_test.py
	@pids=; for t in $(B)/fs_test $(B)/anka_test $(B)/mind_test $(B)/net_test $(B)/web_test "python3 tests/tls_test.py"; do \
		$$t & pids="$$pids $$!"; done; for p in $$pids; do wait $$p || bad=1; done; test -z "$$bad"

test-boot: all
	python3 tests/boot_test.py

check: all
	@$(MAKE) -j4 test-host test-boot

hooks:
	git config core.hooksPath .githooks
clean:
	rm -rf $(B)
