<p align="center"><img src="assets/logo.svg" width="120" alt="The Sezgi logo"></p>

# Sezgi

An operating system written from nothing. It is not built on Linux or on any
other kernel. You tell it what you want in your own words, in Turkish or English, and a
small neural network that is part of the system understands you. What you say
never leaves the computer. *Sezgi* is Turkish for *intuition*.

![The desktop of Sezgi](docs/desktop.png)

The same desktop in English, with the light theme:

![The settings in English](docs/light.png)

## Try it

You need QEMU, clang, Rust's or LLVM's `lld`, and Python 3.

```bash
make run
```

A window opens with the desktop. Files are kept in `disk.img`. Press
`Ctrl+Space` and write, for example:

| You write | Sezgi |
| --- | --- |
| `hesap makinesini aç` | opens the calculator |
| `not al: akşam ekmek al` | adds a line to your notes |
| `10 dakika sonra çayı hatırlat` | tells you when the time comes |
| `bütçe dosyası nerede` | finds the file |
| `diskte yer var mı` | answers |
| `12 * (3 + 4)` | works it out |
| `tr.wikipedia.org` | opens the page |
| `switch to English` | changes the language of everything |
| `bilgisayarı kapat` | asks if you are sure, then turns off |

## What is in it

- **A kernel** for 64-bit ARM: processes that cannot touch each other, a
  scheduler that uses up to eight processor cores, virtual memory, pipes, windows,
  TCP/IP, and drivers for the disk, the network, the keyboard, the pointer and
  the screen.
- **A file system that forgets nothing.** Saving or deleting a file keeps its
  older versions, and any of them can be brought back. A power cut at any moment
  leaves either the old file or the new one, never half of one.
- **A desktop** with windows, a dock, and a light and a dark theme. It is an
  ordinary program: if it stops, it starts again and your windows are still open.
  Pull a window to an edge of the screen, or press `Alt` and an arrow, and it
  takes that half.
- **Rights.** A program can only do what it needs. The calculator cannot open your
  files, and the editor sees your documents and the file that you open with it,
  nothing else. The kernel sees to it. `izin` in the shell lists the rights.
- **The internet**, with its own TLS 1.3. The browser shows the words and the links
  of a page. `getir ADDRESS` in the shell fetches one, `ağ` shows the connection.
  Only the programs for the internet have the right to use it.

  ![The first page of the browser](docs/browser.png)

- **Applications**: a browser, files, a text editor, a terminal with a shell, a task
  manager, a calculator, a calendar, a paint program, a snake game,
  a chat and settings.
- **Two languages.** The button at the top right changes between Turkish and
  English at once, also in open windows. Shell commands have names in both.
- **A language model** that runs inside the system, without the internet. In the
  editor it shows in grey how your sentence may go on, and `Tab` takes it. What
  Sezgi does not understand can be asked in the chat. The model is Anka-Nano, a
  Turkish model with 11.6 million weights. It is an experiment: about six in ten
  of the words that it suggests are right, and its answers in the chat are often
  wrong or make no sense. A better checkpoint can take its place without new code.

  ![The editor suggests the end of a word](docs/suggestion.png)

- **Understanding.** The network only names one of the 25 things that Sezgi can
  do. Ordinary code does it, and asks again before turning the machine off.

## What it cannot do yet

It runs in a virtual machine, not on a real computer. It has no
sound and no users with passwords. The browser has no pictures, forms or scripts,
and shows only Latin, Greek and Cyrillic letters. Many sites need more than that. The language model is too
small to hold a real conversation.
[ROADMAP.md](ROADMAP.md) has the order in which this changes.

## More

[docs/design.md](docs/design.md) explains how it works, and
[AGENTS.md](AGENTS.md) how to work on it. The code is under the MIT license. The
fonts Inter and Geist Mono have [their own](assets/LICENSE_OFL), and so has
[DejaVu](assets/LICENSE_DEJAVU).
