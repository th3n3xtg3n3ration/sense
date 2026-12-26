<p align="center"><img src="assets/logo.svg" width="110" alt="The Sense logo"></p>

<h1 align="center">Sense</h1>

<p align="center">An operating system written from nothing, with an assistant that knows the computer it lives in.</p>

![The Studio, with an app that is running](docs/studio.png)

A language model runs **inside the operating system**. Ask it about your files, your
notes or the computer, and it looks for itself before it answers. Describe an app, and
it writes it, the system tries it and opens it in a window. No internet, no account,
no server.

Under it there is no Linux and no other kernel. The kernel, the file system, the
network, the windows, the JavaScript and the engine of the language model are all
in this repository, in C without a single library.

## Try it

You need QEMU, clang, Rust's or LLVM's `lld`, and Python 3. On a Mac with Apple silicon
it runs at full speed.

```bash
make run
```

Sense works without a language model too, with everything but the assistant. For the
assistant it uses Google's Gemma 3 4B, which is not part of this repository and has
[its own terms](https://ai.google.dev/gemma/terms). If you have it from Ollama
(`ollama pull gemma3:4b`, 3.3 GB), Sense finds it by itself. You can also name a
file: `SENSE_MODEL=gemma-3-4b-it-q4_k_m.gguf make run`. With the model, Sense needs
about 4 GB of **free** memory. With less, the Mac reads the model from the disk
again and again, and an answer takes minutes.

Press `Ctrl+Space` and write what you want:

| You write | Sense |
| --- | --- |
| `how much is my rent` | looks through your files and answers: 900 |
| `build a breathing exercise` | writes the app and opens it |
| `open the calculator` | opens it |
| `take a note: buy bread` | adds a line to your notes |
| `remind me to drink tea in 10 minutes` | tells you when the time comes |
| `where is the budget file` | finds the file |
| `12 * (3 + 4)` | works it out |
| `en.wikipedia.org` | opens the page |
| `türkçeye geç` | changes everything to Turkish |

The keyboard is Turkish Q at first. Settings has the English one.

## What is in it

- **Studio.** Say what you want, look at the code as it is written, and say what to
  change. The apps are plain JavaScript in `/documents/apps`. An app can draw and
  use its own file, nothing else, so it does not matter who wrote it.
- **A browser without a trace.** Words, pictures and search boxes, no scripts, no cookies, and nothing written to the disk. Words in the address line are searched for.
- **Pictures.** PNG and JPEG files open from Files, from the chat ("open lake.jpg") and with `open lake.jpg`.
- **Sound.** Reminders ring, apps can play notes, `play rain.wav` plays a file, and "turn the volume down" works in the chat.
- **Machines at home.** `home add` on two computers, compare six digits, and their documents stay the same. No cloud. A computer without a language model asks the one that has it.
- **A locked disk.** `lock disk` encrypts all of it with your password and gives you a recovery key.
- **An assistant** in the chat, the text editor (sum up, improve, translate, go on)
  and the shell (`? which programs are running`, `cat a.txt | tell - sum this up`).
  It can look at the computer with a few commands that only read, and you see each
  look. In the chat it can also work in your documents: it writes the steps, and
  ordinary code decides about each. What you asked for is done, with a button that
  takes it back. If one step fails, the ones before it are taken back too. What loses
  something, or what you did not ask for, waits for your yes. What is outside your
  documents is refused, by the assistant and once more by the kernel. The kernel also
  notes what went wrong, so you can ask why a program closed. One model serves all
  the programs, and the kernel starts it when somebody asks.
- **A kernel** for 64-bit ARM: processes that cannot touch each other, threads,
  up to eight processor cores, virtual memory, pipes, windows, TCP/IP, and drivers for
  the disk, the network, the keyboard, the pointer and the screen.
- **A file system that forgets nothing.** Saving or deleting a file keeps its
  older versions, and any of them can be brought back. A power cut at any moment
  leaves either the old file or the new one, never half of one.
- **Rights.** The calculator cannot open your files, and the editor sees your
  documents and the file that you open with it. `rights` in the shell lists them.
- **A desktop** at 2560 by 1600, light and dark. It is an ordinary program: if it
  stops, it starts again and your windows are still open.
- **The internet**, with its own TLS 1.3. The browser shows the words and links of a
  page. `fetch ADDRESS` in the shell gets one.
- **Applications**: files, editor, terminal, tasks, calculator, calendar, paint,
  browser, chat and settings.

![The editor in the light theme](docs/light.png)

For how Sense compares with Windows, macOS, ChromeOS and Linux desktops, see [docs/comparison.md](docs/comparison.md).

## How it is built

[docs/design.md](docs/design.md) explains each part and the numbers that were
measured. `make check` builds everything, runs the tests under the sanitizers, and
runs sixteen tests on machines that are used as a person would use them, one of them with a
tiny language model whose weights are set by hand.

## What it cannot do yet

It runs in a virtual machine, not on a real computer. It has one password
for the whole computer. The browser has no scripts, and one cannot log in anywhere. The language model has four
billion weights: it writes small apps, not large ones, and it can be wrong. [ROADMAP.md](ROADMAP.md) has the order in which this changes.

## License

MIT. The fonts Inter and Geist Mono have [their own](assets/LICENSE_OFL), and so has
[DejaVu](assets/LICENSE_DEJAVU). [AGENTS.md](AGENTS.md) tells how to work on the code.
