<p align="center"><img src="assets/banner.svg" width="100%" alt="Sense, an operating system built around an assistant"></p>

<p align="center"><b>Say what you want. The computer does it, shows it, and can take it back.</b></p>

<p align="center">
<a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="License: MIT"></a>
<a href="ARCHITECTURE.md"><img src="https://img.shields.io/badge/written_in-C-blue.svg" alt="Written in C"></a>
<a href="docs/getting-started.md"><img src="https://img.shields.io/badge/runs_in-QEMU,_ARM64-e8a552.svg" alt="Runs in QEMU, on ARM64"></a>
<a href="CHANGELOG.md"><img src="https://img.shields.io/badge/version-0.9,_unreleased-e8a552.svg" alt="Version 0.9, unreleased"></a>
</p>

<p align="center">
<a href="docs/getting-started.md">Getting started</a> ·
<a href="docs/README.md">Guides</a> ·
<a href="ROADMAP.md">Roadmap</a> ·
<a href="ARCHITECTURE.md">How it works</a> ·
<a href="README.tr.md">Türkçe</a>
</p>

Sense is an operating system written from nothing. There is no Linux under it and no library in it. The kernel, the file
system, the network, the windows, the browser, the JavaScript and the engine of the language model are all in this
repository, in C.

It has one idea: **the assistant is not an app on the computer. It is a part of it**, and the kernel makes sure that
it stays yours.

![A sentence becomes an app: the Studio writes it, the system tries it and opens it](docs/media/studio.webp)

<p align="center"><sub>Recorded on the system. The waiting is played faster, as the film says.</sub></p>

> [!IMPORTANT]
> **Where it stands.** Sense is young. It runs in a virtual machine on a Mac with Apple silicon and has **never started on
> a real computer**. Nobody from outside has examined its security. It is for the curious, not for your tax papers.
> [What it cannot do](#what-it-cannot-do) is as long as it is true.

## The goal

Computers got assistants by putting a chat window on top of systems that were made decades before. The chat knows little
about the computer, sends what you write to somebody else's machine, and when it may act, the system below cannot tell
its deeds from yours.

We want to find out what a computer looks like when it is built the other way round:

- **You say it, it is done.** No hunting for the right window. And the windows are still there when pointing is faster.
- **It stays at home.** The model runs on your computer. No account, no server, nothing that you write leaves.
- **Power with a way back.** The assistant may do nearly everything, even change the kernel. What it does is judged by
  code that it cannot touch, tried before it counts, and can be taken back.
- **Nothing is hidden.** You can ask who read your files, what was sent, and which sentence of yours began it.
- **One person can read it.** About 36,000 lines, tests aside.

## What you can say

![Wishes in the chat: they are done at once, each with an undo](docs/media/chat.webp)

| You write | Sense |
| --- | --- |
| `how much is my rent` | looks through your files and answers |
| `make a folder taxes, move rent.txt to it` | tries both steps, does them as one, and offers **Undo** |
| `make a table of costs.txt`, `as a chart` | shows it, from the file |
| `build a breathing exercise` | writes the app, tries it, opens it |
| `who read my files?` | shows the trail of the kernel |
| `the browser may only reach wikipedia.org` | is a limit from then on, which no program can lift |
| `change the kernel: the window I look at goes first` | writes a part for the kernel and puts it on trial |
| `türkçeye geç` | speaks Turkish, as does everything else |

## What we have not seen elsewhere

We looked, and may have missed something. Tell us if we did.

- **A kernel that the assistant may change, on a trial that never ends.** A new part is on in one slice of time and off in
  the next. Later it is still left out now and then, so the kernel never stops comparing. One that makes a program wait is thrown away.
  [More](docs/kernel.md)
- **A trail with the reason.** Under each file that was read and each byte that was sent stands the sentence of yours that
  began it. The kernel carries it from program to program, and no model makes it up. [More](docs/you-decide.md)
- **A plan is tried before it is offered.** The steps of the assistant run in a layer over your files first, so you are not
  asked about something that cannot work. [More](docs/assistant.md)

![The trail, a limit, and a trial](docs/media/decide.webp)

## Try it

On a Mac with Apple silicon:

```bash
brew install qemu lld
```

```bash
make run
```

The build takes seconds and downloads nothing. For the assistant, give it a language model: Google's Gemma 3 4B, with
[its own terms](https://ai.google.dev/gemma/terms). If you have [Ollama](https://ollama.com), Sense finds it by itself
after this (3.3 GB):

```bash
ollama pull gemma3:4b
```

It wants about 4 GB of **free** memory. With less, answers take minutes. Without the model everything else works.
Then press `Ctrl+Space`. [Getting started](docs/getting-started.md) has the first five minutes.

## What is in it

| | |
| --- | --- |
| **Kernel** | 64-bit ARM, up to eight cores, virtual memory, threads, pipes, windows, rights for each program |
| **Files** | every version is kept, a power cut leaves the old file or the new one, the whole disk can be encrypted |
| **Internet** | TCP/IP, TLS 1.3 and 1.2, a browser with pictures and without scripts, cookies or a trace |
| **Programs** | chat, Studio, files, editor, terminal, tasks, calculator, calendar, paint, browser, settings |
| **Apps** | plain JavaScript in one file, that can draw and make a sound and reach nothing else |
| **At home** | two machines keep the same documents, and one lends its language model to the other |
| **Languages** | English and Turkish, everywhere |

![The desktop in the light theme](docs/media/light.webp)

## What stands between the model and your files

```
 your sentence ─► the model, a program without any rights ─► "DO: move rent.txt …"
                                                                    │
                  code that it cannot change:  do it  ·  ask first  ·  refuse
                                                                    │
                  a trial over the files ─► the kernel checks once more ─► done, with Undo
```

A web page can say "delete everything" as often as it likes. After the assistant has read one, every change waits for your
yes, and outside your documents the kernel says no to it in any case. What we promise, and what we do not, is in
[SECURITY.md](SECURITY.md).

## What it cannot do

- **Run on your computer directly.** It needs QEMU. A Raspberry Pi 4 works in QEMU's version of one, never tried on a board.
- **Be clever all the time.** The model has four billion weights. It writes small apps, not large ones, in one and a half to
  five and a half minutes, longer on a busy computer, and it is wrong at times, above all in Turkish.
- **Show the whole web.** No scripts, no logins, no lists to choose from in a form, no IPv6. No Arabic, Chinese,
  Japanese, Korean, Hebrew or Hindi letters.
- **Serve a family.** One password for the whole computer.
- **Hear or speak.** It plays notes and WAV files, and it has no microphone.
- **Keep secrets from an expert.** The ciphers agree with the standards in the tests. No expert has looked.

As a whole system, Windows, macOS and Linux are decades ahead. [Beside other systems](docs/comparison.md) says where.
[ROADMAP.md](ROADMAP.md) says what comes next.

## Is it tested?

`make check` cuts the power at every moment of a write, feeds the network 300,000 damaged packets, runs hostile web pages,
and then uses seventeen virtual machines as a person would: typing, clicking, listening, pulling the plug.
[TESTING.md](TESTING.md) also says what that does not show.

## Help

The most useful things are a try on a real Raspberry Pi 4, somebody else's eyes on the security, and sentences that it
misunderstands. [CONTRIBUTING.md](CONTRIBUTING.md) tells how.

## License

MIT, see [LICENSE](LICENSE). The fonts Inter and Geist Mono are under [the Open Font License](assets/LICENSE_OFL),
[DejaVu](assets/LICENSE_DEJAVU) has its own. The language model Gemma is not part of this
repository. The small Turkish one that suggests the next words, `assets/anka.bin`, comes from Anka, a sister project.
