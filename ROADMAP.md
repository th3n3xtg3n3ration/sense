# What comes next, in order

The reasons, and what was turned down, are in [docs/ideas.md](docs/ideas.md).

1. **A layer over the files.** What a set of programs writes stays in memory until it is kept as a
   whole or thrown away. From it come:
   - done: a plan of the assistant that is tried first and shown;
   - done: private windows that leave nothing, tested by reading the whole disk and memory;
   - done: moments of all files that can be held and brought back.
2. **A trail.** Done: `trail`, and in the chat "who read my files?" and "what was sent?". The kernel notes who read what, what went to which address, and which sentence began
   it, so that "why did it open this?" has an answer that no model made up.
3. **Rights in plain words, and programs that can be installed.** Done: `rights browser net
   wikipedia.org`, `install weather.sense`, and both in words. A few fixed lines, the person sees them,
   the kernel keeps them. Still missing: a list of single files, and a maker's signature.
4. **Ready views for one question.** Done: two texts side by side, a table, a chart. The model or the
   words choose, code draws. Still missing: a strip of the calendar.
5. **A language model that needs less.** The large one wants about 4 GB of free memory. A smaller
   one, search by meaning in one's own files with links between them, and speech. Search by meaning was
   tried with a model of 609 MB and turned down for now, see `docs/ideas.md`.
6. **Ready before it is asked for.** Done with a plain table: the empty bar has what the person is
   likely to open now, by how often, how lately, at what time of the day and after what. The list is a
   text file, `habits` or "my habits" shows it, and when it is deleted no version stays on the disk.
   Still missing: a model that beats the table. That needs the list of a real person to measure.
7. **More places for checked parts of the kernel.** Done for the speed of the network, next to the order
   of programs and their time. A whole kernel can be started on trial too: one processor of the old one
   watches, and the old one comes back when it hangs or crashes. Rights, the judge and the trial stay
   closed to the assistant. Still missing: a compiler inside Sense, so that it could write a kernel.
8. **A real computer.** A Raspberry Pi 4 first. In QEMU's Pi 4 the screen, the SD card and all four
   processors work. USB keyboards and mice work on the virtual machine. Still missing: a try on a
   real board, the chip between it and its USB sockets, the network, and the large model.
9. **An encrypted disk**: done (`lock disk`), with a recovery key and a screen lock. Several users on one
   computer are not planned now: who shares the computer shares the password. **Several machines at
   home** that keep the same documents without a cloud: done (`home add`), and a machine without a language
   model asks the one at home that has it. Still missing: finding each other without typing an address, and
   a machine with a small model asking a stronger one.
10. **Sound and pictures**: done on the virtual machine (`play`, `volume`, `note` for apps, a card in the chat, WAV files; PNG and JPEG
   pictures open from Files, the chat and the terminal).
   Still missing: MP3 and the like, a microphone, sound on a Raspberry Pi, moving GIF, WebP and HEIC.
11. **More of the internet**: pictures, search boxes and packed pages (gzip) are done. Still to do: a page made short
    beside its own words, other alphabets, forms that are sent with "post", TLS 1.2, IPv6.

Only after a trial: groups of windows that belong together, then perhaps a canvas; and weights of the
small model that learn at night. Not planned: a system without visible files, and a model that
rewrites the source of the system.

Known limits: a file can be 24 MB at most, a path 127 bytes, and there can be 64
processes, 32 windows and 32 connections. Turkish time (UTC+3) is built in. Each program has a memory limit (128 MB
for built-in programs, 96 MB for the assistant's app, 48 MB for programs from the disk, see
`docs/design.md`), and a program without the right to launch may start 32 processes in
all. Nothing limits a program's share of the processor: a spinning program still takes
its turns, though a program that wakes up now goes first.
