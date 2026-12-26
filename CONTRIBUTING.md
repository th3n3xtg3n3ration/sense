# Contributing

Thank you for looking at Sense. It is young, so the most useful things right now are:

- **A try on a real Raspberry Pi 4.** It has only run in QEMU's. See [ROADMAP.md](ROADMAP.md#a-real-computer).
- **Somebody else's eyes on the security.** Nobody from outside has looked at it. See [SECURITY.md](SECURITY.md).
- **Sentences that it misunderstands**, in English or in Turkish, with what you expected.
- **Computers it does not start on.** It is made on a Mac with Apple silicon, and tested on nothing else.

## Building and testing

```bash
make                # builds the system: build/sense.elf
make run            # opens it in a window
make check          # everything that a change has to pass
make hooks          # runs make check before each push
```

[TESTING.md](TESTING.md) says what the tests do, and how to run one of them.

## Sending a change

1. For more than a small repair, open an issue first, so that the way can be agreed on before the work.
2. One change does one thing, brings its test, and updates the documents and the [change log](CHANGELOG.md).
3. The message of a commit says what is different now, in a sentence.

## Rules of the code

1. **Everything is written here.** No outside code, and a build downloads nothing.
2. Code, comments and documents are in English, and so are the names of programs, commands and folders. What a
   person sees on the screen is written in Turkish inside `L("...")`, or `N("...")` in a table, and
   `user/en.h` has the English of each. English is what a new system shows.
3. A pointer or a number from a program is checked before the kernel uses it.
4. **The model proposes, ordinary code acts.** What cannot be undone asks first.
5. What comes from the internet is hostile. Code that reads it runs in a program with few rights, and in a test
   under the sanitizers (`web_test`, `net_test`, `tls_test`, `image_test`).
6. A new program or call gets its line in `kernel/rights.c`, with as little as it needs, and a new way out is
   tried in `locked_in` of `user/selftest.c`.
7. A bug that is repaired gets a test: `tests/fs_test.c` for the disk, `user/selftest.c` from inside the system,
   `tests/boot_test.py` for what a person does.
8. A file of code begins with the two lines that name the Sense Authors and the license. The apps in `assets` do not: the
   model reads them as examples and would copy the lines.

## Things that are easy to get wrong

- Device registers are only touched through `r32`, `w32` and `w64`. Other loads and stores stop the virtual
  machine on a Mac.
- `cur` can be on another core after `schedule()` or `sleep_on()`. Never keep `this_cpu()` across them.
- What a program draws goes to its own memory first, because the desktop may look at any moment.
- A sentence in `mind/eval.txt` never goes into `mind/train.txt`. When the network changes, run `make train` and
  write the new result into [ARCHITECTURE.md](ARCHITECTURE.md#understanding-mind).
- `assets/anka.bin` is made by `tools/anka.py` from a checkpoint of the small model. After a new one, write new
  tokens and a new loss into `tests/anka_test.c` and measure the suggestions again.
- Apps in `assets/apps` are read by people who want to learn, so they are short. Those in `assets/patterns` are
  what the model imitates: one idea each, few numbers to work out, and names that fit other apps too.
- The pictures and films in `docs/media` are recorded on the system itself, with `tools/film.py`. None are drawn.
