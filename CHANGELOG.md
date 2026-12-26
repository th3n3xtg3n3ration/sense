# Change log

What each version changed, newest first. 0.9 is the first one that is public. Those before are here because the way is
part of the story: all of it, from the first line on, was written between 24 and 26 December 2026.

## 0.9 (unreleased)

### The assistant
- **One chat for the whole system.** Every window has the logo of Sense in its title. It opens the one chat, which
  knows the window and the file you mean. No other window has a place to talk.
- **It acts, in steps that code judges.** What you asked for is done, with an Undo. What loses something waits for your
  yes. What is outside your documents is refused, in the assistant and once more in the kernel.
- **A plan is one thing.** It is tried in a layer over the files first, and when a step fails, those before it are taken
  back. Several wishes in one sentence are one plan.
- **After it has read a web page, every change waits for your yes**, with the name of the site.
- Everyday wishes (theme, volume, notes, folders, reminders, closing a program) are done by code at once, without the
  model. What is done is told in one line, in the past tense.
- Settings, files, running programs, reminders, sound, the trail and the machines at home are live cards in the chat.
- Ready views: two texts side by side, a table and a chart, made from your files by code.
- The empty bar shows what you are likely to open, from a list that you can read and really delete.
- "Why did it close?" is answered from the kernel's own record.

### You decide
- **The trail:** who read, changed and sent what, and which sentence of yours began it.
- **Limits in plain words:** "the browser may only reach wikipedia.org". They can only take away.
- **Trials:** `try` runs a program or a whole session without changing a file until you keep it.
- **Private windows** that leave nothing on the disk or in the memory.
- **Moments** of the whole disk, which can be held, shown and brought back.
- **Installed programs** say what they want in words, and the kernel gives them just that.
- **A locked disk:** all of it encrypted, with a password and a recovery key.

### The kernel
- **It can be changed while it runs.** Rules and small programs for it, by you or by the model, are checked at each step
  and compared without an end with the time they are left out. A harmful one is thrown away.
- **A whole new kernel without a restart.** One processor of the old one watches and brings it back if it stops.
- Limits for memory and for the number of programs. A program that wakes up goes before those that compute.
- Raspberry Pi 4, in QEMU only: screen, SD card, four processors, power.
- USB keyboards, mice and tablets, also behind hubs.
- Sound: a mixer, notes for apps, WAV files, one volume for all.

### Programs
- The browser shows pictures and search boxes, reads packed pages, and searches for words in the address line.
- PNG and JPEG pictures open in a window whose program sees that one file and nothing else.
- Two machines at home keep the same documents, and one without a language model asks the one that has it.
- One set of measures for all windows, and a menu for everything that can be clicked with the right button.

### Changed
- The text boxes for the assistant in the editor and the Studio are gone. There is one chat.
- The notes on the design are now [ARCHITECTURE.md](ARCHITECTURE.md), and there are [guides](docs/README.md).

### Repaired
- A move over a file that exists asks first. A second change to the same file offers no way back that would be wrong.
- The kernel stopped on a board that has no source of random numbers.
- A line of the network that had been bad for a while stayed slow after it was good again.
- "Build a breathing exercise" failed three times with the same slip of the model. Code repairs that one now.
- The bar took "make a folder taxes, move rent.txt to it" for a note. `ask` in the terminal does such wishes too.
- **The browser sends forms.** It says first when the words go to another site or are not encrypted, and it sends no
  half of a form that wants a password or a file.
- **TLS 1.2** for servers that do not know 1.3, without its weak parts, and keys over P-256 for both versions.
- SHA-384 and SHA-512 were wrong for texts of some lengths, so some good certificates were refused.
- Of two programs that were opened in the same second, the empty bar offered the older one first.
- A test that crashed by its own mistake counted as a success. It is a failure now, and the one that did so is repaired.
- A search box could be shown for a form that sends something.

## 0.8

- The system is called **Sense**. Its commands, programs and folders have English names in every language.
- The assistant looks at the computer itself before it answers, and one model serves the whole system.
- The Studio tries an app before it shows it: it clicks at random and looks at the pictures for texts that are cut off,
  covered or flickering. What it finds goes back to the model.
- The large model reads in larger pieces and checks several guesses at once.

## 0.7

- **A large language model inside the system**, with an engine written for it, in the chat and in the editor.
- **The Studio:** describe an app, and it is written and opened.
- TCP/IP in the kernel, TLS 1.3, and a browser for the words of a page.
- Up to eight processor cores, threads, and rights for each program.
- A screen of 2560 by 1600 dots, light and dark.

## The first night

- A kernel, a file system that keeps every version, a desktop and its first programs, in Turkish.
- English, reminders, settings, a calendar and a paint program.
- A small language model that suggests how a sentence goes on.
