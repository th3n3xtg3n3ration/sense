# Working on Sense

1. Code, comments and documents are in English. So are the names of programs,
   commands and folders. What a person sees on the screen is written in Turkish
   inside `L("...")`, or `N("...")` in a table, and `user/en.h` has the English of
   each. English is what a new system shows.
2. Everything is written here. No outside code, and a build downloads nothing.
3. A pointer or a number from a program is checked before the kernel uses it.
4. The network proposes, ordinary code acts. What cannot be undone asks first.
5. A sentence in `mind/eval.txt` never goes into `mind/train.txt`. When the
   network changes, run `make train` and write the new result in `docs/design.md`.
6. A bug that is fixed gets a test: `tests/fs_test.c` for the disk, `user/selftest.c`
   from inside the system, `tests/boot_test.py` for what a person does.
7. `make check` passes before every commit. It takes about a minute.
   A change updates the documents in the same commit.
8. Device registers are only touched through `r32`, `w32` and `w64`. Other loads
   and stores stop the virtual machine on a Mac.
9. `assets/anka.bin` is made by `tools/anka.py` from a checkpoint of the Anka
   project, which is only read, never changed. After a new one, write new tokens
   and a new loss into `tests/anka_test.c` and measure the suggestions again.
10. What comes from the internet is hostile. Code that reads it runs in a program with
    few rights, and in `tests/web_test.c`, `tests/net_test.c` or `tests/tls_test.py`
    under the sanitizers.
11. A new program or call gets its line in `kernel/rights.c`, with as little as it
    needs, and a new way out is tried in `locked_in` of `user/selftest.c`.
12. `cur` can be on another core after `schedule()` or `sleep_on()`. Never keep
    `this_cpu()` across them. What a program draws goes to its own memory first.
13. Apps in `assets/apps` are read by people who want to learn. Keep them short, and
    use only what `RULES` in `user/studio.c` tells the model.
    Those in `assets/patterns` are what the model imitates: one idea each, few numbers
    to work out, and names that fit other apps too. They must pass `tests/apps_test.c`.
