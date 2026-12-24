# How Sezgi works

```
 person ─ keyboard, pointer ─► kernel ─► masa (the desktop) ─► the program in front
                                             │
                               Ctrl+Space ─► ask ─► mind: which action is this?
                                             │
                                             └─► the action, done by ordinary code
```

## The kernel (`kernel/`)

| File | What it does |
| --- | --- |
| `boot.S` | turns the MMU on, holds the exception vectors and the switch between processes |
| `mem.c` | physical pages (buddy allocator), kernel memory, page tables, checked copies from programs |
| `proc.c` | loads programs, shares the processor, ends processes |
| `syscall.c` | every call that a program can make, except those for windows |
| `win.c` | windows: shared memory and a queue of events for each |
| `fs.c` | the file system |
| `virtio.c`, `dev.c` | the disk, input, screen, serial port, interrupts and clock |

- The kernel is never interrupted while it works, so its data needs no locks.
  This holds for one core and must change before a second one is used.
- No memory is both writable and executable, in the kernel or in a program.
- A pointer from a program is never followed. Its page is looked up, and the
  copy fails when the program itself could not have touched it.

## The file system

The disk is a log. Each change is one record at its end: first the data, then a
flush, then a header with checksums. A record counts only when its header is
whole, so a change happens completely or not at all. When half of the disk is
full, the newest five versions of each file are copied to the other half.

`tests/fs_test.c` cuts the power after every possible sector of a run of writes
and checks the result each time.

## The desktop (`user/masa.c`)

The kernel does not know what a window looks like. One program, the desktop, may
see all of them. The kernel changes what the desktop sees only when it asks for
the list of windows, so it never draws from memory that has just been freed.

## Languages and settings (`user/settings.c`)

The Turkish text is itself the key: `L("Dosyalar")` gives `Files` when the
language is English. Settings are lines in `/ayar/ayarlar.txt`. The desktop
notices a new version of that file and tells every window. Reminders are lines
in `/ayar/hatırlatma.txt`, so they survive a restart.

## Understanding (`mind/`)

A sentence is lowered and stripped of Turkish marks, then cut into words, pairs
of words, and pieces of three and four letters. Each is hashed into one of 4096
rows of a table. The rows are added up, and one hidden layer of 40 gives a
probability for each action. The weights are 165 KB of 8-bit numbers.

It learns from the patterns in `mind/train.txt`, with spelling mistakes added
(`make train`). `mind/eval.txt` holds 136 sentences, in Turkish and
English, that it never learns from. It gets 132 right and would do the wrong
thing for 3. The same person wrote both
files, so expect less from the sentences of other people.

Below a probability of 0.6 it says that it did not understand.
