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
| `cpu.c` | the processor cores: the lock, starting them, sleep and waking up |
| `proc.c` | loads programs, shares the processor, ends processes |
| `rights.c` | what each program may do |
| `syscall.c` | every call that a program can make, except those for windows |
| `win.c` | windows: shared memory and a queue of events for each |
| `fs.c` | the file system |
| `virtio.c`, `dev.c` | the disk, input, screen, serial port, interrupts and clock |

- Programs run on all cores at the same time, the kernel on one: a core takes the
  one lock when it enters the kernel and opens it when it leaves. It is never
  interrupted in between. So the rest of the kernel is written as if there were
  one core. The price is that two programs that both ask for much wait for each
  other. The lock can be split when that is measured to matter.
- A process is put away completely before the lock opens, so another core can
  take it up at once. A core without work stops its timer and sleeps until it is
  called. The first one keeps its timer, for the keyboard and the clock.
- The lock goes to whichever core sees it open. Serving them in order was tried
  first: on a busy Mac the next in line was often not running, and a test of a
  few seconds did not end in 25. (`kernel/cpu.c`)
- No memory is both writable and executable, in the kernel or in a program.
- A pointer from a program is never followed. Its page is looked up, and the
  copy fails when the program itself could not have touched it.

Four programs that only count, on a Mac that was busy with other work: 17.9
seconds with one core, 8.9 with two, 6.5 with four. The three machines ran side by
side, so they also took time from each other.

## Rights (`kernel/rights.c`)

Every program may compute, open windows and read the language and the colours. All
else is a right: some or all files, the clipboard, the list of programs, stopping
them, turning the machine off, the whole screen. The kernel holds the table.

- The desktop, the shell, the terminal, the file manager and `sor` are how a person
  starts programs. What they start gets its own rights from the table. What any
  other program starts gets only the rights that both of them have, so a small
  program cannot have its work done by a mighty one.
- The editor and the paint program get `/belgeler` and the one file that they are
  opened with. Opening a file is thus how a person allows it, without a question.
- A program from the disk has only that one file, whatever it is called. A copy of
  a program from `/program` counts as one too.
- A program can always stop what it started itself. Older versions of a file need
  the same right as the file.

The five that start others must be trusted: a mistake in one of them opens
everything. `user/sinama.c` runs a program from the disk that tries each way out.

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
the list of windows, so it never draws from memory that has just been
freed. A program draws in memory of its own and copies the finished picture,
because the desktop may look at any moment from another core.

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

## The language model (`mind/anka.c`, `user/sohbet.c`)

The engine reads one file: the pieces of the tokenizer, and weights as 8-bit
numbers with one scale for each row (12 MB). It works on one token at a time and
keeps what it has read, so a new letter costs a few tokens and not the whole
text. On an M1 Pro one token takes about 0.7 ms. It looks back on 512 tokens.

Measured against PyTorch on 15 texts of 256 tokens: a loss of 2.754 here and
2.757 there. The tokenizer gave the same tokens as sentencepiece for 49 texts.

A suggestion is shown only when the model gives it a probability of 0.35 or
more. On 400 places in texts that were held out from Anka's pre-training:

| The caret is | A suggestion is shown | Its first word is right |
| --- | --- | --- |
| inside a word | 22% | 55% |
| after a space | 14% | 63% |

Half a word is not made of the same pieces as the whole word. So the last word is
taken back, and the model writes it again with the letters that are there. This
raised the first row from 30% to 55%.

The model runs in its own process. The editor talks to it over two pipes, so a
model that stops cannot take a document with it. Nothing that it writes is ever
carried out as a command.
