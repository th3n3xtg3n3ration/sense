# Roadmap

**The goal:** a computer that you use by saying what you want, whose assistant is a part of the system and not an app on
top of it, and which stays yours: local, readable, and always with a way back.

Everything marked here runs on the virtual machine and has a test. There are no dates. The reasons, and what was turned
down, are in [docs/decisions](docs/decisions/twelve-ideas.md).

## The ground *(done)*

- [x] A kernel for 64-bit ARM: up to eight cores, virtual memory, processes, threads, pipes, windows
- [x] A file system that keeps versions and survives a power cut at any moment
- [x] TCP/IP, TLS 1.3 and a browser
- [x] Rights for each program, kept by the kernel
- [x] A desktop, eleven programs, English and Turkish

## An assistant inside the system *(in progress)*

- [x] A large language model that runs on the computer itself, one for all programs
- [x] One chat for everything, opened by the logo in each window
- [x] Steps that are judged by code, tried first, done as a whole, and taken back with one click
- [x] Apps from a sentence, tried by the system before you see them
- [x] Everyday wishes without the model, at once
- [x] Ready views: two texts side by side, a table, a chart
- [x] What you are likely to open, ready before you ask, from a list that you can read and delete
- [ ] A smaller model that is good enough, so that 4 GB of free memory are no longer needed
- [ ] Speech, in and out
- [ ] Searching by meaning (tried and [turned down for now](docs/decisions/twelve-ideas.md#search-by-meaning-measured): 12 of 16 right is not enough)
- [ ] A long page made short beside its own words, with the lines it was made from

## You decide *(done, with gaps)*

- [x] A trail: who read what, what was sent where, and which sentence of yours began it
- [x] Limits in plain words: "the browser may only reach wikipedia.org"
- [x] Private windows without a trace, moments of the whole disk, trials that change nothing
- [x] Programs that can be installed and get just what they ask for
- [x] An encrypted disk with a recovery key
- [ ] A list of single files for a program, and a signature of its maker

## A kernel that can be changed while it runs *(in progress)*

- [x] Rules and small programs for the kernel, written by the model, on trial without an end
- [x] A whole new kernel without a restart, watched by one processor of the old one
- [x] Parts for the order of programs, their time and the speed of the network
- [ ] A check that a part does what was asked, and not only that it does no harm
- [ ] Parts that stay after a restart
- [ ] A compiler inside Sense, so that it can build its own kernel

## A real computer

- [x] Raspberry Pi 4 in QEMU: screen, SD card, four processors, power
- [x] USB keyboards, mice and tablets, on the virtual machine
- [ ] **A real board.** This is the largest gap. It needs somebody with a Pi 4 and a serial cable
- [ ] The chip between the Pi and its USB sockets, its network, its sound
- [ ] The large model on a real board

## Several computers at home *(in progress)*

- [x] The same documents on two or more machines, without a cloud
- [x] A machine without a model asks the one that has it
- [ ] Finding each other without typing an address
- [ ] A machine with a small model asks the stronger one
- [ ] A try on a real home network

## The internet and the senses *(in progress)*

- [x] Pictures (PNG, JPEG), search boxes, packed pages, searching from the address line
- [x] Sound: a mixer, notes for apps, WAV files, reminders that ring
- [ ] Other alphabets: Arabic, Chinese, Japanese, Korean, Hebrew, Hindi
- [x] TLS 1.2, for servers that know no better
- [x] Forms that send something
- [ ] IPv6, logins, lists and ticks in forms
- [ ] MP3, a microphone, moving pictures

## Not planned

- **A system without visible files.** When the assistant does not find the contract, you must be able to.
- **A model that rewrites the source of the system** and is trusted because the tests pass.
- **Several users on one computer**, for now.
- **Scripts in the browser**, for now. Most of what makes the web dangerous comes with them.

## Limits today

A file can have 24 MB and a path 127 bytes. There can be 64 processes, 32 windows and 32 connections. The time zone is
UTC+3. A built-in program gets 128 MB of memory and an installed one 48 MB. Nothing limits a program's share of the
processor, but one that wakes up goes before those that only compute.
