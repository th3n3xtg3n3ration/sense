# You decide

What the system knows about itself is for you to see, and what a program may do is for you to take away. All of this
works in the chat and in the terminal.

## The trail: who did what, and why

```
trail                 what was read, changed and sent
trail wikipedia.org   only the lines with this word
trail clear           empties it
```

The kernel notes which program read or changed which file, how much went to which address, and **the sentence of yours
that began it**. No model makes up a reason: when no sentence began it, that is what stands there. The trail is
kept in memory only, and a private window leaves nothing in it.

## Limits

```
rights browser net wikipedia.org     it reaches this site and no other
rights editor write no               it reads and cannot write
rights studio memory 50              at most 50 MB
rights browser all yes               takes all limits off again
```

Or in the chat: "the browser must not go online". A limit can only take away. To loosen one always needs your yes, so
no page and no mistake of the model can.

## Try first

`try rm a.txt` shows what a program would change, without changing it. `try` alone begins a trial of everything
that you do, until `keep` or `drop`. It is about files only: what was sent stays sent.

## Moments

`moment hold before the work` holds all files as they are now. `moment back before the work` shows what would come back,
and brings it back when you agree. There can be eight. Apart from that, each file keeps its older versions:
`history FILE` and `restore FILE`.

## A private window

`ghost` opens a terminal, and "Private window" in the menu of an icon opens any program, whose files, clipboard, events
and talk with the assistant are wiped when it closes. A test reads the whole disk and all of the memory afterwards.
It does not hide you from the web site at the other end, or from whoever runs the virtual machine.

## A locked disk

`lock disk` asks for a password, encrypts the whole disk, and shows a recovery key of 24 letters **once**. Write it
down: without the password and without the key, nobody can bring your files back. `lock` alone locks the screen.
