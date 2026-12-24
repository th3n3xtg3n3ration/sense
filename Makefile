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
APPS := masa kabuk terminal dosyalar not gorevler hesap yilan araclar sinama
ELFS := $(APPS:%=$(B)/%.elf)
# Names that start another program.
ALIAS := $(foreach n,ls cat echo rm mkdir mv cp gecmis geri surec oldur durum tarih ara sor kapat yardim,$(n):araclar) bozuk:sinama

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
$(B)/u/mind.o: mind/mind.c mind/mind.h assets/mind.bin | $(B)/u
	$(CC) $(UFLAGS) -c $< -o $@
$(B)/u/crt.o: user/crt.S | $(B)/u
	$(CC) -c $< -o $@

LINK = $(LLD) -T user/link.ld -z max-page-size=4096 --gc-sections -s -o $@ $^
$(B)/masa.elf: $(addprefix $(B)/u/,crt.o masa.o ask.o mind.o gfx.o lib.o)
	$(LINK)
$(B)/araclar.elf: $(addprefix $(B)/u/,crt.o araclar.o ask.o mind.o lib.o)
	$(LINK)
$(B)/kabuk.elf $(B)/sinama.elf: $(B)/%.elf: $(B)/u/crt.o $(B)/u/%.o $(B)/u/lib.o
	$(LINK)
$(B)/%.elf: $(B)/u/crt.o $(B)/u/%.o $(B)/u/gfx.o $(B)/u/lib.o
	$(LINK)

$(B)/programs.S: $(ELFS) Makefile
	@{ echo '.section .rodata'; \
	for a in $(APPS); do printf '.balign 16\nimg_%s: .incbin "$(B)/%s.elf"\nend_%s:\nname_%s: .asciz "%s"\n' $$a $$a $$a $$a $$a; done; \
	for a in $(ALIAS); do printf 'name_%s: .asciz "%s"\n' $${a%%:*} $${a%%:*}; done; \
	printf '.balign 8\n.global programs\nprograms:\n'; \
	for a in $(foreach n,$(APPS),$(n):$(n)) $(ALIAS); do printf '.quad name_%s, img_%s, end_%s\n' $${a%%:*} $${a##*:} $${a##*:}; done; \
	echo '.quad 0, 0, 0'; } > $@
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
	$(B)/fs_test & p=$$!; $(B)/mind_test && wait $$p

test-boot: all
	python3 tests/boot_test.py

check: all
	@$(MAKE) -j2 test-host test-boot

hooks:
	git config core.hooksPath .githooks
clean:
	rm -rf $(B)
