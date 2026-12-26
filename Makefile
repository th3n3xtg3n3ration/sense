# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

# Sense builds with Apple's clang and the lld that comes with Rust, or with any
# clang and ld.lld. Nothing is downloaded.
B := build
LLD := $(shell command -v ld.lld || echo "$$(rustc --print sysroot)/lib/rustlib/$$(rustc -vV | sed -n 's/host: //p')/bin/rust-lld -flavor gnu")
CC := clang --target=aarch64-none-elf
WARN := -Wall -Wextra -Werror
KFLAGS := -march=armv8-a+crc -mgeneral-regs-only -ffreestanding -fno-builtin -O2 -g $(WARN)
UFLAGS := -march=armv8-a+crc -ffreestanding -fno-builtin -fno-math-errno -O2 -g $(WARN)
HOST := clang -O1 -g -fsanitize=address,undefined $(WARN)
BUILTIN := -fno-builtin -Wno-incompatible-library-redeclaration

KOBJ := $(patsubst kernel/%.c,$(B)/k/%.o,$(wildcard kernel/*.c)) $(B)/k/boot.o $(B)/k/watch.o $(B)/k/programs.o
APPS := desktop shell terminal files editor tasks calculator calendar paint settings chat browser studio app fetch home play picture model tools selftest
ELFS := $(APPS:%=$(B)/%.elf)
# What a person can start, and the image that it is in.
in = $(foreach n,$(1),$(n):$(2))
NAMES := $(foreach n,$(filter-out tools,$(APPS)),$(n):$(n)) $(call in,complete suggest,chat) $(call in,net lookup,fetch) volume:play broken:selftest \
	$(call in,ls cat echo rm mkdir mv cp history restore ps events kill status date grep ask off help lang rights tell find index write append rule kernel remind try ghost moment trail install view habits lock open,tools)

# Keep the object files between builds.
.SECONDARY:
.PHONY: all pi run check test-host test-boot train clean hooks
all: $(B)/sense.elf

$(B)/k/%.o: kernel/%.c kernel/kernel.h kernel/part.h include/abi.h Makefile | $(B)/k
	$(CC) $(KFLAGS) -c $< -o $@
$(B)/k/boot.o $(B)/k/watch.o: $(B)/k/%.o: kernel/%.S | $(B)/k
	$(CC) -march=armv8-a -c $< -o $@
$(B)/u/%.o: user/%.c $(wildcard user/*.h) mind/mind.h include/abi.h Makefile | $(B)/u
	$(CC) $(UFLAGS) -c $< -o $@
$(B)/u/mind.o: mind/mind.c mind/mind.h mind/exp.h assets/mind.bin | $(B)/u
	$(CC) $(UFLAGS) -c $< -o $@
$(B)/u/anka.o: mind/anka.c mind/anka.h mind/exp.h | $(B)/u
	$(CC) $(UFLAGS) -c $< -o $@
# The large model needs the vector instructions for sums of 8-bit numbers.
$(B)/u/gemma.o: mind/gemma.c mind/gemma.h mind/exp.h | $(B)/u
	$(CC) $(UFLAGS) -O3 -march=armv8.2-a+dotprod -c $< -o $@
$(B)/u/model.o: mind/gemma.h
$(B)/u/chat.o: assets/anka.bin mind/anka.h
$(B)/u/studio.o: $(wildcard assets/apps/*.js assets/patterns/*.js)
$(B)/u/web.o: assets/roots.bin
$(B)/u/crypto.o: user/crypto.c user/crypto.h Makefile | $(B)/u
	$(CC) $(UFLAGS) -march=armv8.2-a+aes -c $< -o $@
$(B)/u/crt.o: user/crt.S | $(B)/u
	$(CC) -c $< -o $@

LINK = $(LLD) -T user/link.ld -z max-page-size=4096 --gc-sections -s -o $@ $^
$(B)/desktop.elf: $(addprefix $(B)/u/,crt.o desktop.o tone.o lock.o habits.o ask.o apps.o wish.o http.o mind.o gfx.o common.o lib.o)
	$(LINK)
$(B)/tools.elf: $(addprefix $(B)/u/,crt.o tools.o view.o habits.o cpart.o brain.o cards.o gfx.o assistant.o ask.o apps.o wish.o http.o mind.o common.o lib.o)
	$(LINK)
$(B)/chat.elf: $(addprefix $(B)/u/,crt.o chat.o view.o viewcard.o anka.o brain.o cards.o apps.o wish.o assistant.o gfx.o common.o lib.o)
	$(LINK)
$(B)/settings.elf: $(addprefix $(B)/u/,crt.o settings.o cards.o apps.o gfx.o common.o lib.o)
	$(LINK)
$(B)/editor.elf: $(addprefix $(B)/u/,crt.o editor.o assistant.o gfx.o common.o lib.o)
	$(LINK)
$(B)/browser.elf: $(addprefix $(B)/u/,crt.o browser.o html.o http.o gfx.o common.o lib.o)
	$(LINK)
$(B)/model.elf: $(addprefix $(B)/u/,crt.o model.o gemma.o common.o lib.o)
	$(LINK)
$(B)/studio.elf: $(addprefix $(B)/u/,crt.o studio.o mend.o mind.o assistant.o gfx.o common.o lib.o)
	$(LINK)
$(B)/app.elf: $(addprefix $(B)/u/,crt.o app.o tone.o js.o gfx.o common.o lib.o)
	$(LINK)
$(B)/home.elf: $(addprefix $(B)/u/,crt.o home.o sync.o pair.o crypto.o common.o lib.o)
	$(LINK)
$(B)/picture.elf: $(addprefix $(B)/u/,crt.o picture.o image.o inflate.o gfx.o common.o lib.o)
	$(LINK)
$(B)/play.elf: $(addprefix $(B)/u/,crt.o play.o tone.o common.o lib.o)
	$(LINK)
$(B)/fetch.elf: $(addprefix $(B)/u/,crt.o fetch.o web.o inflate.o http.o tls.o x509.o crypto.o common.o lib.o)
	$(LINK)
$(B)/shell.elf $(B)/selftest.elf: $(B)/%.elf: $(B)/u/crt.o $(B)/u/%.o $(B)/u/common.o $(B)/u/lib.o
	$(LINK)
$(B)/%.elf: $(B)/u/crt.o $(B)/u/%.o $(B)/u/gfx.o $(B)/u/common.o $(B)/u/lib.o
	$(LINK)

$(B)/programs.S: $(ELFS) assets/fonts.bin Makefile
	@{ echo '.section .rodata'; \
	for a in $(APPS); do printf '.balign 16\nimg_%s: .incbin "$(B)/%s.elf"\nend_%s:\n' $$a $$a $$a; done; \
	i=0; for a in $(NAMES); do printf 'name_%d: .asciz "%s"\n' $$i "$${a%%:*}"; i=$$((i+1)); done; \
	printf '.balign 8\n.global programs\nprograms:\n'; \
	i=0; for a in $(NAMES); do b="$${a#*:}"; printf '.quad name_%d, img_%s, end_%s\n' $$i "$$b" "$$b"; i=$$((i+1)); done; \
	echo '.quad 0, 0, 0'; \
	printf '.balign 4096\n.global fonts_bin, fonts_end\nfonts_bin: .incbin "assets/fonts.bin"\n.balign 4096\nfonts_end:\n'; } > $@
$(B)/k/programs.o: $(B)/programs.S | $(B)/k
	$(CC) -c $< -o $@
$(B)/sense.elf: $(KOBJ) kernel/link.ld
	$(LLD) -T kernel/link.ld -z max-page-size=4096 -o $@ $(KOBJ)

# For a Raspberry Pi 4: the same system, and in front of it the few lines that put it in its place.
pi: $(B)/kernel8.img
$(B)/sense.bin: $(B)/sense.elf tools/flat.py
	python3 tools/flat.py $< $@
$(B)/kernel8.img: pi/start.S $(B)/sense.bin
	$(CC) -c $< -o $(B)/k/pistart.o
	$(LLD) -Ttext=0x80000 --oformat binary -o $@ $(B)/k/pistart.o

$(B)/k $(B)/u:
	mkdir -p $@

run: all
	python3 tools/run.py

train: | $(B)/k
	clang -O3 $(WARN) mind/train.c -o $(B)/train -lm
	$(B)/train

# The tests on the host are built side by side, and only when something changed.
HTESTS := $(addprefix $(B)/,fs_test mind_test anka_test net_test web_test tls_test js_test apps_test part_test view_test habits_test mend_test hid_test secret_test pair_test sync_test tone_test image_test)
SRC_fs_test := kernel/fs.c kernel/crc.c $(B)/secret_quick.o
SRC_mind_test := mind/mind.c
SRC_anka_test := mind/anka.c
SRC_habits_test :=
SRC_mend_test :=
SRC_view_test := user/wish.c
SRC_web_test := user/http.c user/html.c user/inflate.c
SRC_js_test := user/js.c
SRC_sync_test := user/sync.c
SRC_tone_test := user/tone.c
SRC_image_test := user/image.c user/inflate.c
SRC_pair_test := user/pair.c user/crypto.c
SRC_secret_test := kernel/secret.c
SRC_hid_test := kernel/hid.c
SRC_part_test := kernel/part.c user/cpart.c
SRC_apps_test := user/js.c
SRC_tls_test := user/tls.c user/x509.c user/crypto.c
$(B)/anka_test $(B)/secret_test: EXTRA := -O2
$(B)/fs_test: EXTRA := -O2 -DLOCK_KB=8
$(B)/web_test: EXTRA := $(BUILTIN)
$(B)/js_test $(B)/sync_test $(B)/apps_test $(B)/view_test $(B)/habits_test $(B)/mend_test $(B)/tone_test $(B)/image_test: EXTRA := $(BUILTIN)
$(B)/tls_test $(B)/pair_test: EXTRA := $(BUILTIN) -march=armv8.2-a+aes
# The ciphers have a test of their own with the sanitizers. Here they may be quick.
$(B)/secret_quick.o: kernel/secret.c kernel/secret.h Makefile | $(B)/k
	$(HOST) -O2 -fno-sanitize=address,undefined -c $< -o $@
$(B)/fs_test: $(B)/secret_quick.o
$(HTESTS): $(B)/%: tests/%.c $(wildcard kernel/*.[ch] user/*.[ch] mind/*.[ch] include/*.h assets/*.bin) Makefile | $(B)/k
	$(HOST) $(EXTRA) $< $(SRC_$*) -o $@

test-host: $(HTESTS)
	python3 tests/text_test.py
	python3 tests/docs_test.py
	@pids=; for t in $(B)/fs_test $(B)/anka_test $(B)/mind_test $(B)/net_test $(B)/web_test $(B)/view_test $(B)/tone_test $(B)/image_test $(B)/habits_test $(B)/mend_test $(B)/hid_test $(B)/sync_test $(B)/pair_test $(B)/part_test "$(B)/js_test $$$$ 1500" "$(B)/apps_test $(wildcard assets/apps/*.js assets/patterns/*.js)" "python3 tests/tls_test.py" "python3 tests/secret_test.py"; do \
		$$t & pids="$$pids $$!"; done; for p in $$pids; do wait $$p || bad=1; done; test -z "$$bad"

test-boot: all pi
	python3 tests/boot_test.py

check: all
	@$(MAKE) -j4 test-host test-boot

hooks:
	git config core.hooksPath .githooks
clean:
	rm -rf $(B)
