# Testing

A change that is not tested is not done. Everything here runs on your own computer, and nothing is downloaded.

```bash
make check
```

It builds the system for the virtual machine and for the Raspberry Pi, and then runs both kinds of tests at once.

## Tests on the host

`make test-host` compiles parts of the system as ordinary programs, with the address and undefined-behaviour
sanitizers, and feeds them with what is right and with a great deal of what is wrong.

| Test | What it does |
| --- | --- |
| `fs_test` | cuts the power after every possible sector of a run of writes, and looks at the disk each time |
| `net_test` | the kernel's TCP/IP behind a line that loses, doubles and swaps packets, then 300,000 damaged ones |
| `tls_test` | 4 good servers of OpenSSL, 12 that are wrong in one way each, 85 answers with one bit changed |
| `web_test` | addresses, answers, pages and forms, and a hostile internet of 60,000 pieces of rubbish |
| `image_test` | 28 pictures compared with another decoder, and some twenty thousand broken files |
| `part_test` | code that is written for the kernel: 60,000 broken programs and 300,000 random lists of steps |
| `secret_test`, `pair_test` | the ciphers against Python and OpenSSL, and how two machines meet |
| `sync_test` | documents on several machines that change, move and vanish in any order |
| `js_test`, `apps_test` | the JavaScript engine, and every example app played with at random |
| `mind_test` | 144 sentences the small network never learned from; the result is printed |
| `mend_test`, `anka_test`, `view_test`, `habits_test`, `hid_test`, `tone_test`, `text_test` | the repair of what the model forgets, the small language model, ready views, habits, USB descriptions, sound, that each text has its English, and that each link in the documents leads somewhere |

## Tests on machines

`make test-boot` starts seventeen virtual machines and uses them as a person does: it types, clicks, drags, looks at
the points of the screen, listens to the sound, pulls the power, and reads the whole disk. Six of them run at a time.

| Machine | What happens on it |
| --- | --- |
| `shell`, `desktop`, `mouse`, `apps`, `homecard` | commands, windows, menus, the programs, the cards in the chat |
| `model` | from a wish to a running app, with a tiny language model whose weights are set by hand |
| `logo` | the one chat, and what it knows about the window it was opened from |
| `ghost` | a secret word is typed in a private window; then all of the disk and the memory are searched for it |
| `kernel` | one new kernel hangs, one crashes, one never comes up and one is good. The old one must come back |
| `lock` | the disk is locked, the power is cut in the middle, the password is wrong, the recovery key is right |
| `home`, `homemind` | two machines on one cable: meeting, the same documents, and a borrowed language model |
| `network`, `picture`, `sound`, `usb`, `pi` | servers and installed programs, pictures, what the loudspeaker gets, plugging and unplugging, a Raspberry Pi 4 |

One machine alone, with its pictures kept in a folder:

```bash
python3 tests/boot_test.py /tmp/pictures desktop
```

## What the tests do not show

They run on QEMU, on one kind of computer. There is no test on a real board, no test with a large language model
(its answers differ and it takes minutes), and nobody outside the project has tried to break in.
On a very busy computer a machine can be too slow for its test. Run that one again alone before you look for a bug.
