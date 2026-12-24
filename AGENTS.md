# Working on Sezgi

1. Code, comments and documents are in English. What a person sees on the screen
   is written in Turkish, in plain words and with its proper letters, inside
   `L("...")`, or `N("...")` in a table. `user/en.h` has the English of each.
2. Everything is written here. No outside code, and a build downloads nothing.
3. A pointer or a number from a program is checked before the kernel uses it.
4. The network proposes, ordinary code acts. What cannot be undone asks first.
5. A sentence in `mind/eval.txt` never goes into `mind/train.txt`. When the
   network changes, run `make train` and write the new result in `docs/design.md`.
6. A bug that is fixed gets a test: `tests/fs_test.c` for the disk, `user/sinama.c`
   from inside the system, `tests/boot_test.py` for what a person does.
7. `make check` passes before every commit. It takes about a quarter of a minute.
   A change updates the documents in the same commit.
8. Device registers are only touched through `r32`, `w32` and `w64`. Other loads
   and stores stop the virtual machine on a Mac.
