# How Sense works

Each part of the system, why it is made this way, and the numbers that were measured. [README.md](README.md) says what Sense is, and
[docs](docs/README.md) how to use it.

- [The kernel](#the-kernel-kernel)
- [A Raspberry Pi 4](#a-raspberry-pi-4-kernelpic-pistarts)
- [USB](#usb-kernelusbc-kernelhidc)
- [Rights](#rights-kernelrightsc)
- [The network](#the-network-kernelnetc-userwebc-usertlsc)
- [The file system](#the-file-system)
- [The desktop](#the-desktop-userdesktopc)
- [Languages and settings](#languages-and-settings-usercommonc)
- [Understanding](#understanding-mind)
- [The small language model](#the-small-language-model-mindankac-userchatc)
- [The large language model](#the-large-language-model-mindgemmac-usermodelc)
- [The assistant](#the-assistant-userbrainc)
- [Studio and apps](#studio-and-apps-userstudioc-userappc-userjsc)
- [How it looks](#how-it-looks)
- [What two papers on agent safety say, and where Sense stands](#what-two-papers-on-agent-safety-say-and-where-sense-stands)
- [The model in the kernel](#the-model-in-the-kernel)

```
 person ─ keyboard, pointer ─► kernel ─► desktop            ─► the program in front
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
| `events.c` | what went wrong: the last 64 events, for `events` and the assistant |
| `syscall.c` | every call that a program can make, except those for windows |
| `win.c` | windows: shared memory and a queue of events for each |
| `fs.c` | the file system |
| `net.c` | the network: ARP, IPv4, UDP, DHCP and TCP |
| `virtio.c`, `dev.c` | the disk, network card, random numbers, input, screen, serial port, interrupts and clock |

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
- Each program has a limit on the memory it holds, and a count of what it holds. The
  count is pages of its program image, its stack, its heap (`SYS_MEM`), and the
  buffers of the windows it made. A thread counts with its team. The count goes down
  when the program ends or is killed, and when a window is closed or resized. Over
  the limit a call gives `E_NOMEM`, and the event `EVT_LIMIT` records the bytes that
  were asked for. Not counted: page tables, the kernel stacks of processes, the
  picture that the desktop still shows after a window was closed, the shared font
  pictures, and the model's weights, which are read from the device. (`kernel/proc.c`, `charge()`)
- A program without `R_LAUNCH` may have 32 live processes and threads in its tree:
  itself and whatever it starts, and what those start. A call past that gives
  `E_NOMEM` and the event `EVT_LIMIT` with the text "started too many programs".
  Programs that may launch start a tree of their own, so the limit cannot be got
  round by starting more of them. (`TREE_PROCS` in `kernel/proc.c`)
- The processor shares its time by turns, as before, with one change: a process that
  was asleep and is woken goes before the ones that were ready and only ran their
  slice. A key or a click is answered at once even when eight programs spin. The
  test `broken latency` (`user/selftest.c`) sleeps for 1 ms 200 times and prints how late it woke. Before this change, with eight spinning
  programs, it woke 39.7 ms late on average on one core (54.7 ms at worst) and
  13.3 ms on four cores (56.5 ms at worst). After it, 4.2 ms on one core (12.7 ms at
  worst) and 4.1 ms on four (11.2 ms at worst). One pick in nine is by
  turns whatever woke up, or two programs that wake each other would keep the rest away.
  Nothing limits a program's share of the processor: one that spins still takes its turns.
- A pointer from a program is never followed. Its page is looked up, and the
  copy fails when the program itself could not have touched it.
- The kernel keeps the last 64 events that went wrong: a program ended by a fault
  (with the kind and the address), one that ended with an error code (except the looks of the assistant, which often find nothing), one that
  another program stopped, a refused right with its path, and a shortage of memory.
  The same event of the same program is counted, not stored again, so a program
  that fails in a loop cannot push out the others. `SYS_EVENTS` gives them newest
  first, to a program with `R_PROCS`, the right that `ps` needs, because the events
  name other programs and the paths they were refused, as `ps` names them.

Four programs that only count, on a Mac that was busy with other work: 17.9
seconds with one core, 8.9 with two, 6.5 with four. The three machines ran side by
side, so they also took time from each other.

## A Raspberry Pi 4 (`kernel/pi.c`, `pi/start.S`)

`make pi` writes `build/kernel8.img`. It holds the same system, byte for byte, and in front of it a few
lines that copy it to the address where it expects to be. The board has memory there when it has 2 GB
or more. The kernel is told that it runs on a Pi and then asks `kernel/pi.c` for the screen, the SD card,
random numbers, power and the other three processors. Its files are in a part of the card of the kind
0xDA, and nothing outside this part is written. A card without any parts is used as a whole.

**This has run in QEMU's Raspberry Pi 4 only, never on a real board.** The test `pi` starts it there,
writes a file, starts it again, restarts it and turns it off. What is known to be missing:

- A keyboard and a mouse. The driver for them is there (see below), but on this board the sockets are
  behind a PCI Express chip that QEMU does not play. Starting this chip can only be written with a board.
- The network. QEMU does not play this chip either.
- The large model. A place for its file is known for the virtual machine only, and the code uses an
  instruction for 8-bit sums that the processor of the Pi 4 does not have. The small model does without
  it there, and secure pages would use ChaCha20 only, since the processor has no AES either.
- The right time. The board has no clock that goes on without power, so it begins at the time of the
  newest file.
- `kernel start`, since the way from one kernel to the next is known for the virtual machine only.

## USB (`kernel/usb.c`, `kernel/hid.c`)

Keyboards, mice and tablets, also behind hubs, on an xHCI controller. The timer looks at what the
controller has to say and never waits. Finding out what was plugged in takes some tenths of a second, so
the first process does that and sleeps in between. A mouse describes its own reports, and `hid.c` reads
this description without trusting any number in it: `tests/hid_test.c` gives it 400,000 broken ones.
When a device leaves, the keys that it held down go up. Other devices, such as USB sticks, are left alone.
The test `usb` plugs and unplugs things on the virtual machine, whose own keyboard is not USB.

## Rights (`kernel/rights.c`)

Every program may compute, open windows and read the language and the colours. All
else is a right: some or all files, the clipboard, the list of programs, stopping
them, turning the machine off, the whole screen, the internet. The kernel holds the table.

- The desktop, the shell, the terminal, the file manager, the studio, the chat and `ask` are how a person
  starts programs. What they start gets its own rights from the table. What any
  other program starts gets only the rights that both of them have, so a small
  program cannot have its work done by a mighty one.
- The editor and the paint program get `/documents` and the one file that they are
  opened with. Opening a file is thus how a person allows it, without a question.
- A program from the disk has only that one file, whatever it is called. A copy of
  a program from `/programs` counts as one too.
- The memory limits are in the same file, in the table `LIMITS`. Built-in programs
  get 128 MB, the model 1 GB, the assistant's app 96 MB, and a program from the disk
  48 MB. A small machine gives no program more than a quarter of its memory, and the
  model three quarters. Measured in a 512 MB machine: at boot the desktop held 33 MB, the chat
  37 MB, the shell 0.3 MB, and the small programs 4 to 14 MB each after they were
  opened. The editor grew to 30 MB with a model's answer in it, which is why the
  built-in limit is not 32 MB. The model holds 610 MB with Gemma 3 4B, without
  its weights.
- A program can always stop what it started itself. Older versions of a file need
  the same right as the file.
- A program started with `SPAWN_DOCS` may write only under `/documents`, and so may
  everything it starts. The limit only takes rights away. A writable file that such a
  program is given as its standard input or output is refused, since a write goes to
  the file and not to its path.

Those that start others must be trusted: a mistake in one of them opens
everything. `user/selftest.c` runs a program from the disk that tries each way out.

## The network (`kernel/net.c`, `user/web.c`, `user/tls.c`)

```
 browser (the window) ─ pipe ─ fetch ─► http.c, tls.c, x509.c ─► kernel: TCP ─► the card
```

The kernel knows addresses, UDP and TCP, and no more. It only calls out, but for one program that waits for the
machines of the own home (see below). Names, HTTP and certificates are read by `fetch`, which has the
right to the internet and no other. A page that finds a mistake in that code gets
neither the files nor the clipboard. `browser` reads the page itself and may also use
the clipboard. Only these two, `lookup`, installed programs and the one for the home network can connect to anything.

- **TLS** is version 1.3, with X25519 or P-256, and AES-128-GCM or ChaCha20-Poly1305. A
  server that knows only 1.2 gets that, but nothing of it that is known to be weak: a new
  key for each connection (ECDHE), records sealed as a whole (also with AES-256-GCM), no
  second handshake. When a server that knows 1.3 answers with 1.2, somebody on the way
  has changed the question, and the connection ends. A
  certificate must lead to one of the 156 roots in `assets/roots.bin`, be valid
  today, be meant for servers and carry the name of the site. There is no way to go
  on without that. `tools/roots.py` takes the roots from the Mac on which it runs.
- **A page cannot lead into the home.** A link or a redirect from the internet to an
  address such as 192.168.1.1 or 127.0.0.1 is refused, also when a name hides it.
  A person may write such an address. In QEMU, 10.0.2.2 is the Mac itself.
- A redirect from a secure page to one that is not is refused.
- The number of a question to the name server and the port are random, and an answer
  has to repeat the question.
- The browser keeps no cookies and writes nothing to the disk. It sends the address,
  the word `Sense` and the language.

What is missing: IPv6, servers that only know older ways than these, certificates that were taken
back before their time, and pages of more than 24 MB. A certificate
of an authority that is limited to some names is refused, because the limits are not
read. The code for the ciphers takes the same time for every key as far as C allows,
and nobody else has examined it. Do not send secrets through it.

`tests/net_test.c` runs the kernel's code against a server behind a line that loses,
doubles and swaps packets, then with 300,000 damaged ones. `tests/tls_test.py` uses
the servers of OpenSSL: 4 that are right, 12 that are wrong in one way each, and 85
answers with one bit changed. `tests/web_test.c` has a hostile internet of its own.

## The file system

The disk is a log. Each change is one record at its end: first the data, then a
flush, then a header with checksums. A record counts only when its header is
whole, so a change happens completely or not at all. When half of the disk is
full, the newest five versions of each file are copied to the other half.

`tests/fs_test.c` cuts the power after every possible sector of a run of writes
and checks the result each time.

**A layer over the files.** `SYS_LAYER` makes one, and `SPAWN_IN(layer)` starts a program in it. That
program, and whatever it starts, sees all files with the changes of the layer, while nobody else does.
What it writes stays in memory, at most 16 MB for each layer. Whoever made the layer lists the changes
and then keeps them or drops them:

- *Keep* writes all of them as one record of the log, so after a power cut all of them are there or
  none. It is refused, and nothing is written, when a file was changed on the disk after the layer had
  touched it, when a folder it needs is gone, or while a program still runs in it.
- *Drop* stops the programs that still run in it, overwrites its memory with zeros and frees it.
  A layer ends the same way when the one that made it ends.
- Nobody gets out of a layer, and a file that was opened for writing outside is not let in. The
  rights stay what they are: a layer takes away and never gives.

In the shell, `try rm a.txt` shows what a program would change, `try --keep` does it as a whole, and
`try` alone begins a trial that lasts until `keep` or `drop`. **It covers files and nothing else.** A
page that was fetched, a program that was stopped, the clipboard, and the list of what went wrong are
outside of it.

**What the person takes away.** What a program may do at all is a table in the kernel
(`kernel/rights.c`), and nothing changes it. The person can take something away: `rights browser net
wikipedia.org`, `rights editor write no`, `rights studio memory 50`, or in the chat "the browser must not
go online". Code reads the sentence, turns it into such a line, and says back what the line means. The
line can only narrow, so neither a mistake of the model nor a sentence from a page can give a program more
than the system gave it. To loosen a limit again always needs a yes.

`kernel/limits.c` keeps the lines in `/settings/rights`, which only the kernel writes, and which is left
out of held moments. A limit holds at once, also for a program that runs, and for all that the program
starts. The desktop, the shell, the model and `rights` itself cannot be limited, because without them
nobody could take a limit back. **A host is less than it looks:** the kernel compares the address with the
answers of the name server, and several sites can share one address, so the others there are reached as
well. A text that a program had read before the limit stays in its memory, and a file that it had open
for writing is still saved.

**Programs that are installed.** A `.sense` file says in its first lines what the program wants, and
behind them comes the program. `tools/pack.py` makes one from a program that was built.

```
sense program 1
name weather
net wttr.in
documents read
memory 64
---
```

`install FILE` says these lines in words, `install FILE yes` installs it, and in the chat "install
weather.sense" shows them and waits for a yes. A click on the file in the file manager asks the same.
The kernel reads the lines itself (`kernel/install.c`) and gives the program just that. A line it does
not know is an error, so nothing can be hidden in one. There is no word for the whole internet, for all
files, or for starting, stopping or seeing other programs. If the file wants something else by the time
of the yes, nothing is installed. The file is kept in `/settings/programs`, which only the kernel writes,
and no program can take the name of a part of the system. `rights NAME …` narrows an installed one further.

A program that is held to one host may ask the name server only for that host and names under it, since a
question is a way to send something out as well. What it does send to its host, nobody checks. Nobody
signs such a file either: the lines say what a program can do, not who made it.

**Ready views.** "What changed between old.txt and new.txt", "make a table of costs.txt" and then "as a
chart" are answered in the chat by code (`user/view.c`), at once and without the model. The model can ask
for one with `DO: show table FILE`, and it chooses only the view and the files. In the terminal it is
`view table|chart FILE` and `view compare FILE FILE`. A view is made of what is written in the files, and
says what it leaves out: lines without a number, lines with several, rows that did not fit. There is no
total over different units, and no bar for a number below zero. Whether "1.250" is a thousand or a
fraction is decided by the other numbers of the file, and by the language if they leave it open.

**The trail.** `kernel/trail.c` notes who read, changed and moved which file, and how many bytes went to
which address and came back. `trail` shows it. Under each line is the sentence that began it. The kernel
cannot know a reason, and no model makes one up: the shell, the chat and `tell` give the sentence of the
person to the kernel (`SYS_CAUSE`, only with the right to start programs), and everything that they start
carries its number. "No sentence began it" means that a program did it by itself, or after a click. The
name of an address comes from the answers of the name server that pass through the kernel, not from the
program. The last 256 lines and 64 sentences are kept, in memory only. `trail clear` empties it, a private
window leaves nothing in it, and a trial is noted only when it is kept. Not noted: reading the settings
for the theme and the language, listing a folder, and what a program does with a file after it has read it.

**Moments of the whole disk.** `moment hold before the work` adds one record to the log. The number of
that record is the moment: what a file was then is its newest version with a smaller number. So it
costs nothing at first, and later the space of the versions that a cleaning now has to copy. There
can be 8. `moment back` puts the differences into a layer, so they are shown like any other plan and
written as one record. Before that, the present state is held as "before going back". Limits: the
differences have to fit into a layer, which is 16 MB, and programs that are open keep what they have
in their windows. `tests/fs_test.c` holds two moments through hundreds of cleanings.

**A program that leaves no trace.** `SPAWN_GHOST` starts a program in a layer that nobody can keep. It
ends with the last program in it. `ghost` in the shell opens such a terminal, and
"Private window" in the menu of an icon opens any program that way. Its title says so. Besides its files:

- The kernel notes no events of it, and what it copies goes to a clipboard of its own. It may paste
  what was copied outside.
- While a ghost is there, all memory that comes free is wiped, whoever had it. So no program has to
  remember to do it, and one that crashes is wiped as well.
- If it asked the model something, the model program stops at the end and its memory is wiped. It
  starts again with the next question. An answer that somebody else waits for at that moment is lost.

`tests/boot_test.py ghost` does the same work twice, reads all of the disk and all of the memory, and
looks for a secret word: many finds after a common terminal, none after a ghost. **What it does not
hide:** the other end of a connection, what the host of a virtual machine writes to its own disk, the
picture on the screen while it is open, and text that a program without a window prints into a common
terminal.

The assistant tries a plan with two or more steps on files in such a layer first (`brain_try`). When a
step fails there, nothing is begun, and the person is not asked about something that cannot work. When
the plan has to wait for a yes, the card says how many files would be new, moved, changed and gone. After the
yes the steps run one after the other, as before, because each has its own way back.

### A locked disk (`kernel/secret.c`, `user/lock.c`)

`lock disk`, or "encrypt the disk" in the chat, opens a sheet that asks for a password. Then all of the
disk is written again, encrypted, and each start asks for the password before anything is read.

- **The key** of the disk is random. The superblock has it twice, encrypted with what Argon2id (32 MB,
  6 rounds) makes of the password, and of a recovery key of 24 letters that is shown once. So another
  password needs no new copy of the disk, and it makes the old one worthless.
- **Each record** has a random nonce of its own. XChaCha20 encrypts the header and the data, and Poly1305
  seals both. A changed bit is noticed: the file cannot be read then, and it is never given out wrong.
- **What was there before** is overwritten with zeros in the background, on the whole disk, also after a
  power cut in between. What is zero already is only read.
- **Who sees the password**: the desktop, which draws the sheet above all windows, and the kernel. The
  kernel takes it from no other program, apart from the console at a start. The chat can only open the sheet.
- **A kernel on trial** gets the key in the memory from the one before it. A cold start asks again.
- `lock`, Super+L or the right button on the desktop lock the screen alone.

What it does not do: it does not hide how full the disk is, the language and the keyboard. Whoever can
write to the disk can put an older state of it back, or cut off its end, and nobody notices. The memory
holds the key while the computer runs, also with a locked screen. Flash chips may keep old blocks that no
program can reach, so a disk is best locked before there is something on it. The ciphers follow the RFCs
and agree with openssl in the tests, but nobody else has looked at them.

### Sound (`kernel/sound.c`, `kernel/virtio.c`, `user/tone.c`)

Each program that makes a sound has a stream of 1.3 seconds in the kernel. The timer mixes all streams into
blocks of 10 ms and keeps eight of them with the card, so a sound comes about 80 ms after it was asked
for. The card stops after a second of silence.

- Any program may make a sound. How loud all of them are is one setting, from 0 to 8, and only the desktop
  hands it to the kernel. The keys of the keyboard, `volume`, the settings, and "turn the volume down" in the chat all
  change that one setting. The chat understands these sentences without a model.
- There is one song at a time: `play FILE.wav` ends the one before, and `play stop` ends it without a
  right to stop programs. A program that was stopped is silent at once.
- Notes are computed (`tone.c`), so the system holds no recorded sounds. Apps have `note(hz, ms, loud)`.
- It reads WAV files of 8 to 32 bits and brings them to 48000 frames a second with straight lines between the
  frames. That is audible with high tones, and good enough for most.
- The tests listen: QEMU writes what the loudspeaker gets into a file, and the height, length and loudness of
  a note are measured there. Nobody has listened to it on a real computer yet.

### Pictures (`user/image.c`, `user/picture.c`)

A picture may come from anybody, and a program that takes apart what others wrote is where many systems were
broken into. So the desktop, the files and the assistant never read one. `picture` does, and the kernel lets it see the one
file that it was opened with: no other file, no network, no clipboard, no other program.

- PNG in all its kinds (1 to 16 bits, palettes, woven) and JPEG (plain and progressive, with the way the camera was
  held). `inflate` is there for web pages too.
- A picture of more than six million dots is made smaller while it is read, so a photo of a phone fits in
  the memory of the program. "Actual size" then shows it a little less sharp.
- `opener` in `user/common.c` is the one place that says which program opens a file. Files, the cards, the
  chat and `open FILE` all ask it.
- `tests/image_test.c` compares 28 small pictures with what another decoder makes of them, and gives the decoder some
  twenty thousand broken files under a checker of memory.

### Pictures and forms on a page (`user/browser.c`, `user/html.c`)

The browser never takes a picture apart. For each one it starts `fetch` and `picture --dots`, and joins them with a
pipe: the first can reach the network and does not look at the bytes, the second looks at them and can reach nothing. The
browser gets a width, a height and dots, and checks that they are as many as they should be. Three pictures are fetched
at a time, those near what is on the screen, and all of them together may take 56 MB.

- A list of twenty links or more with nothing else in it is a menu, and is one line until it is opened. A page opens at
  its first sentence or large picture when more than a dozen lines of tools stand before it.
- A picture of one dot is never fetched. It is there to count who reads.
- A page of the internet cannot fetch a picture from the home network, as it cannot link there.
- The words of a form go to `fetch` through a pipe, so no list of programs shows them. When they would go to another site
  than the page, or without encryption, the browser says so and waits for a second press.
- They are sent once. "Back" and Ctrl+R only ask for the page. When a server wants them at another place, only the same
  server gets them (`web_send` in `user/web.c`).
- A form that asks for a password, a file, a date or a choice from a list is not sent, because a part would be missing. A
  box that the page has ticked by itself is left out of a message.
- Words in the address line that are no address go to the search page of DuckDuckGo that needs no scripts. Its results lead
  through its own server. The browser takes the real address out of them and goes there directly.

### Machines at home (`user/home.c`, `user/pair.c`, `user/sync.c`)

`home add`, or "add the other computer" in the chat, makes two machines known to each other. From then on
their documents are the same. There is no server in between, and nothing leaves the home network.

- **The kernel** lets only one program wait for calls, and only for calls from the own network. The same
  program may call nothing outside of it. No other program can read its keys in `/settings/home`, not even
  one that may read all files.
- **Meeting**: both screens show six digits, and the person compares them. Somebody in between has to choose
  the own keys before seeing those of the others, so there is one guess in a million. Only a click or a typed
  answer of the person counts, never one of the model.
- **Talking**: each talk has keys of its own (X25519, then ChaCha20-Poly1305), so a stolen key does not open
  what was said before.
- **Which file is newer** is not told by the clock. With each file stands which change of which machine is in
  it. A list for each pair of machines was tried first: with three machines, a deleted file went round and
  round. When a file was changed on both sides, the newer one keeps the name and the other becomes
  "plan (salon).txt". A change beats a deletion. Every file that is replaced stays in its history.
- **Forgetting** a machine holds from the next file on, also in the middle of a talk.

What it does not do: there is a limit of 4096 files, counting the deleted ones, and of 24 MB for a file.
Empty folders are not copied. A machine that is forgotten keeps what it has. On a disk that is not locked,
whoever has the disk has the key of the machine too. The addresses of the machines are typed by hand. It ran
only on two machines in QEMU, on a cable that the test plays, and never on a real home network.

A machine that was started without a language model asks one at home that has it. The programs do not
know: the kernel gives them the same two pipes, and starts `home think` instead of the model. That one
calls the machine with the largest model over the same sealed line, and what comes is only carried on.

- Only a machine that was added can ask, and forgetting one ends its question within seconds.
- A question can hold what the assistant read in a file. So a ghost and a program that is kept from the
  network get no line, and say that there is no model. The chat says above that the model is on the
  other computer.
- The other computer does the work, at its own speed, for all who ask in turn. Whoever has it at hand
  could read the questions in its memory.
- When it goes off in the middle, the answer ends with "stopped" after twenty seconds at the latest.
- A machine that has a model of its own always uses that one, even when another has a larger one.
- Tried only with the tiny model of the tests, never with a real one between two machines.

## The desktop (`user/desktop.c`)

The screen has 2560 by 1600 dots, and programs count in units of two dots. The
letters are pictures made beforehand from Inter and Geist Mono. All programs read
the same ones, which the kernel holds. The desktop draws again only what changed.

The kernel does not know what a window looks like. One program, the desktop, may
see all of them. The kernel changes what the desktop sees only when it asks for
the list of windows, so it never draws from memory that has just been
freed. A program draws in memory of its own and copies the finished picture,
because the desktop may look at any moment from another core.

A program that stops by a fault, or ends because memory ran short, gets a notice in the
top right corner for about twelve seconds, with what it was and what kind of trouble it
had. The desktop looks at the newest events four times a second, and tells of each new
one, at most once for each program in ten seconds. With the large model on the machine,
the notice has an "Ask why" button that opens the chat with the question ready. Without
the model there is no button: the small chat does not read the record of the kernel.

## Languages and settings (`user/common.c`)

Sense starts in English. In the code the Turkish text is the key: `L("Dosyalar")`
gives `Files` when the language is English. Programs, commands and folders have
one name, in English, whatever the language. Settings are lines in `/settings/settings.txt`. The desktop
notices a new version of that file and tells every window. Reminders are lines
in `/settings/reminders.txt`, so they survive a restart.

## Understanding (`mind/`)

A sentence is lowered and stripped of Turkish marks, then cut into words, pairs
of words, and pieces of three and four letters. Each is hashed into one of 4096
rows of a table. The rows are added up, and one hidden layer of 40 gives a
probability for each action. The weights are 165 KB of 8-bit numbers.

It learns from the patterns in `mind/train.txt`, with spelling mistakes added
(`make train`). `mind/eval.txt` holds 144 sentences, in Turkish and
English, that it never learns from. It gets 139 right and would do the wrong
thing for 5. The same person wrote both
files, so expect less from the sentences of other people.

Below a probability of 0.6 it says that it did not understand.

## The small language model (`mind/anka.c`, `user/chat.c`)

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

## The large language model (`mind/gemma.c`, `user/model.c`)

The engine reads a GGUF file of Gemma 3 as it is. The file is not copied: the
machine shows it as a second piece of memory, at 2 GB, and the kernel maps it
into the program `model` in blocks of 1 GB that can only be read. A copy of the
file on the Mac takes no space, and Sense never writes to the original.

`model` has no rights at all. It reads questions from one pipe and writes answers to
another, and stops when nobody holds the other end. Each program that uses the
model starts its own. What the next question has in common with the last one is
not read again.

It uses all cores with threads. A thread is a process that shares the memory of
the one that started it and may only compute. Two calls let threads wait: `HOLD`
sleeps while a number has a certain value, and `RELEASE` wakes those who wait for
it. The memory is given back after the last thread has ended.

The model carries nothing out itself. In the chat it writes lines that begin with `DO:`.
Code judges each of them, as the next section tells.

The model reads 64 tokens in one pass over the weights. While it writes, it looks for
the last words earlier in the text, guesses that they go on in the same way, and checks up to
ten guesses in one pass. What it writes stays the same: for a program that it wrote
again, 120 tokens took 20 passes and not 120. When all weights are in memory this makes
little difference. When memory is short and they come from the disk for each pass, it does.

## The assistant (`user/brain.c`)

The chat and the command `tell` (or a line that begins with `?`) ask the same
assistant. Its rules tell the model that it can look: it answers with a line such as
`LOOK: cat /documents/notes.txt`, the code runs that command, gives the result back,
and the model answers the person. It can look three times for one question. The
commands are `ls`, `cat`, `find`, `grep`, `history`, `ps`, `events`, `status`, `date` and `fetch`,
each with the rights it always has, and no line with a pipe or an arrow is taken.
When the question has a word such as why, crash, closed or error, the code also
puts the events of the kernel below it, so that "why did it close?" has facts to
answer from.
`show NAME` (theme, wallpaper, language, keyboard, suggest or system) shows a card of the
settings in the chat, and nothing runs. `judge` marks it as one that can be done at once, and an
unknown name as refused. The chat itself decides for clear sentences, without the model, with
`card_find` in `user/cards.c`: a short list of Turkish and English words, and no card for a
sentence with a file name, a path or a word such as delete or write.
`fetch` gets only an address that the person wrote, because a page from outside
could ask the model to carry something away. Once a file or a page is in its words,
the whole address, path and query included, must be one the person wrote. A line
that begins with `DO:` is a step that changes something. `judge` and `brain_steps` read
all steps before the first one runs. A step runs at once when the person's words asked for
it and nothing is lost by it, it waits for a yes when something would be lost or nobody
asked for it, and it is refused outside `/documents` and for the system's own programs.
`brain` keeps a label of where the text in the model's words came from: `FROM_FILES` after
a look at files, names or events, or a file that the question is about, and `FROM_WEB`
after a `fetch`, with the host, or for text that is piped into `tell`, because nobody
knows where that began. Code sets it where the text goes in, and nothing clears it while
the brain lives. After `FROM_WEB` every step that changes something waits for a yes, and
the warning says why. `open` changes nothing and runs at once. A refusal stays a refusal.
After `FROM_FILES` alone the judging is as before. Piped text is kept apart from the
question, so an order in it never counts as the person's words. Code cannot tell whether the
text of a `write` came from a file or from the person, so a new file that the person
named is written at once, whatever its text came from. `date`, `status` and `rights`
give no label.
The kernel refuses a write outside `/documents` as well: the steps and their undo
commands, and the looks, start with `SPAWN_DOCS`. `in_documents` accepts a path only when
each part between two slashes is a name, not empty, `.` or `..`.

Before the model is asked, the code looks up the words of the question in the person's
files itself and puts the lines it finds below the question, and the notes when the
question is about what to do or remember. So most questions about files need one turn
of the model and not two. With free memory the first answer comes in about twelve
seconds, and the next ones in two to four.

There is one chat. The bar on the desktop answers at once what needs no model, such as
a sum or a program to open. A sentence for the model goes to the chat as a line that
begins with `Q`, and the bar closes. Each window has the logo of Sense in its title: it
sends a line that begins with `A`, with the title and the path or address the window is about.
The desktop starts `chat --desk` with a pipe to it. It keeps both ends, so it can see how
much of the pipe is unread, and it never writes a line that would not fit: the pipe never
blocks it. A chat that has ended is started again. The chat shows what it was sent as a
chip above its field, and only a file under the documents goes to the model as a file.

The model itself is one service. `SYS_DIAL` gives a program two pipes to it, and the
kernel starts the program `model` when it is not there. `SYS_SERVE`, which only that
program may call, hands it the other ends. It answers its lines in turn, keeps what
it has read for the next question, and ends when nobody has asked for a minute and a
half, so that its memory is free again. A question is sent bit by bit, so nobody
waits inside a write while the model is busy with somebody else.

## Studio and apps (`user/studio.c`, `user/app.c`, `user/js.c`)

The studio tells the model which functions an app may use, and gets a program in
JavaScript. It saves the program and starts it with `app`. If `app` reports an error,
the model gets the message with its line and tries again, twice at most.

The model is small, so the system takes over what it is bad at:

- **It starts from an example.** `assets/patterns` has one good app for each of nine
  kinds. The model did not write them: they came with the system. The studio picks the one that is most like the wish.
- **It does not work out places.** `title` and `buttons` find theirs, `box` puts a text in
  its middle, a row of buttons moves down to the next free place, and the window grows
  to fit what is drawn. A text that is too wide becomes smaller, and one that has the
  color of what is behind it gets another.
- **Its app is tried first.** `app FILE try` plays with it for less than a second, with
  clicks and keys at random and without saving, so a mistake that only comes with a click
  is found too. Then the app looks at its own first pictures for texts that are covered,
  cut off, on top of each other or that flicker. The model hears of an error twice
  at most and of the looks once. If its next version stops with an error, the one before
  comes back.
- **What it forgets again and again is put in by code** (`user/mend.c`). Asked for a breathing exercise, the model wrote a row of
  buttons without keeping which one was clicked, and used the name of the click below. Told of the error, it wrote the same
  program twice more. The missing words are clear, so the studio puts them in and does not ask.

While a person still types a wish, the model already reads the rules, and what it has
read and written stays in its memory for the next turn.

`user/js.c` is a small JavaScript: functions, closures, classes, destructuring,
templates, and the usual methods of arrays and strings. There are no regular
expressions, no `async` and nothing of the browser. One call may take six million
steps and 48 MB, so an endless loop ends with a message. `tests/js_test.c` runs
programs with known results and thousands of broken ones under the sanitizers.
`tests/apps_test.c` plays with every app in `assets/apps`.

`app` may only draw and use the one file that it was opened with. What an app saves
is one last line in its own file, `//data:`, so it can have no secrets from the
person and see none of theirs.

## How it looks

All measures are in units; the screen is 1280 by 800 of them. `user/gfx.h` has them by name.

- **Space** has four sizes: 4 between a text and its explanation, 8 (`GAP`) between
  buttons of one group, 16 (`PAD`) at the edge of a window and between groups, 24 between parts.
- **One left edge.** The title, the content and the bar at the bottom of a window begin at
  the same place. A marked row may reach 8 beyond it, so that its text stays in line.
- **Buttons** are 32 high (`CTL`). The width is the text with 16 on each side, and at
  least 80. A window has one filled button at most, for what one most likely wants, and
  it is the last one on the right. The others stand to its left, 8 apart.
- **The bar at the bottom**, 56 high (`FOOT`), below a line, never grows. It has the one most
  likely action and "More". What is chosen, or what just happened, is said at its left.
- **The menu grows.** A click with the right button on a thing shows what can be done with it,
  and "More" shows the same menu, for those who do not know that. The order is always the
  same: open, ask the assistant, edit, and at the bottom, in red, delete. A new feature for a
  chosen thing is a line in its menu (`struct choice`), one for the whole window goes to the
  top row, and a key that does the same is shown at the right of its line.
  The empty desktop, the icons in the dock and the title of a window have such a menu too.
- **What can be taken back does not ask.** It is done, and a button "Undo" is there.
- **Rows** are 32 high (`LINE`). Names begin at the left, numbers and dates end at the right.
- **Corners** get smaller inside: 20 for the dock, 12 for windows and cards, 8 for buttons,
  fields and rows.
- **Text**: 38 for a result, 20 for the title of a page, 13.5 for everything, half bold for
  the name of a window or a part, 11.5 for explanations.
- **The logo of Sense** is 28 units square in the title of every window but the chat, left of
  the buttons, and it asks the chat about that window.
- **The accent colour** marks what can be done and what is chosen, nothing else.
- **Cards** are one control each, in `user/cards.c`. The settings window and the chat draw them
  with the same code, and a click saves the setting. The chat has no right to write the settings,
  so it starts the settings program with `--save`, which does. A card in the chat is drawn in a
  panel of 12 with 16 inside, its sentence at the top, and "All settings" at the bottom right.

## What two papers on agent safety say, and where Sense stands

Read for this: the method, results and limits of Parallax (arXiv 2604.12986), and the
model, runtime and containment results of Cordon (arXiv 2606.17573). Both are preprints.

| Idea | Sense |
|---|---|
| The part that reasons cannot act, and the part that acts does not reason (Parallax) | The model is a program of its own that only gets and gives text. It has no right to files. The code that judges and runs the steps is in the program that asked, so it is not a process of its own as in the paper. What the steps start is a process of its own, and the kernel lets it write only under /documents. |
| Fixed rules first, a person last, and closed when in doubt (Parallax) | Fixed rules, then the person. There is no second model that judges. An unknown command becomes a wish in words, and that asks. |
| State is kept before anything is destroyed (Parallax) | The file system keeps the versions of every file. A step notes the exact version before it runs, and the way back asks for that version. Settings and running programs have no way back. |
| Data carries a label that says where it came from (both) | Partly. `brain` has a label, FROM_FILES or FROM_WEB, set by code where a file, a name or a page goes into the model's words. After a page every step that changes something waits for a yes, with the host named. After files a fetch address must be one the person wrote. The label does not tell a `write` or `append` text from a file apart from the person's own, so there a file that the person did not name still waits for a yes, and a new file that the person named does not. |
| A task is judged and committed as a whole (Cordon) | A plan is read as a whole before it runs. When a step fails, the rest does not run and the steps before it are taken back, the last one first. Others can see the files change while it runs, which a real transaction would hide. |
| Effects on the outside wait until the end (Cordon) | The assistant has none to give: it can only fetch a page from a host that the person wrote. Once a file or a page is in its words, the whole address must be one the person wrote, so it cannot put its own text or a file's text into an address. |

Parallax tests its rules as if the model were already in the hands of an attacker: the
hostile steps go straight to the code that judges them. `tell --plan` and `tell --run`
make the same possible here, and `tell --from-web HOST` and `tell --may-fetch` test the
label and the address rule the same way. `attacks` in `tests/boot_test.py` sends about
seventy such lines, and checks by reading the files afterwards that `/settings` and
everything outside `/documents` is as it was. `user/selftest.c` checks the flag in the kernel.

## The model in the kernel

The assistant may change how the kernel behaves. The first thing that it may write is a rule for
who gets the processor first, such as `rule front +20 model -30`. The guards are few and simple,
and none of them trusts the model:

1. **A small language.** A rule is at most eight lines of "who" and points. It has no loop and no
   address, so it cannot hang the kernel or read memory. Whatever it says, it only changes the
   order among programs that could run anyway.
2. **Limits that no rule can lift.** Whoever has waited for 100 ms goes first, and a program that
   woke up still goes before those that only compute.
3. **A comparison that never ends.** On trial, for eight seconds, the rule is on in every second
   slice of 250 ms. So the kernel sees the same programs, at the same load, with it and without
   it. Later it is left out in one slice of eight. If the programs that the rule does not lift
   wait more than twice as long, and more than 1 ms longer, the kernel throws the rule away and
   records it in `events`.
4. **A way out.** "Undo" brings the former rule back, and a restart takes away every rule.

A rule goes in without a question when the person spoke of speed. When a page or a file put it into
the answer, it waits for a yes.

Measured in the test on one processor: a program beside three that only compute got 24 % of the
processor, and 79 % with a rule for it. A rule that lifts programs which wake each other without
end made the others wait 100 ms instead of 1.6 ms, and was thrown away.

Others have let a model write a scheduler for Linux, with a check before it is used (SchedCP,
2509.01245; only its summary was read). In a short search nothing was found that keeps comparing
with and without the rule afterwards, which does not prove that nobody did it.

**What this does not do.** The comparison sees waiting and nothing else, so a rule that is useless
but harmless stays. A program that seldom wakes up gives too few numbers to compare.

**A part of the kernel, written while it runs.** A rule can only name programs and give points. A
part is code: `order()` says who goes first, `slice()` how long a program may go on and `pace()` how
fast it may use the network, in a small C with numbers, `if`, loops and numbers that are kept from one call to the next. `kernel try FILE`
builds it (`user/cpart.c`) and puts it in without a restart, `kernel off` takes it out.

The kernel trusts neither the author nor the compiler. The code is a list of steps for a machine
that has a stack and a few numbers and no way to name an address, and `kernel/part.c` checks each
step as it runs. Before a part decides anything, it is run 64 times with made-up programs, and one
that hangs or makes a mistake is not taken. Then it has the trial of a rule: on in half of the
slices of time and left out in the other half, so the kernel compares both at the same load. It
compares each program with itself, because an average hid the one program that a bad part starved.
In the test that program waited 100 ms longer, and the part was gone after 8 seconds. A difference
below 50 ms has to show up for the same program in two rounds: on a busy computer the kernel once
threw away a harmless part, because one of many programs always has bad luck.

Loading checked code into a running kernel is not new. Linux does it with eBPF, and since 6.12 with
whole schedulers (sched_ext). The part we have not seen there is the trial without an end, in which
the kernel keeps measuring itself with and without the new code.

**The model writes it.** `kernel write WISH`, or a sentence in the chat such as "çekirdeği değiştir:
baktığım pencere öne geçsin", asks the large model for the code. What the compiler or the kernel says
against it goes back, for up to four attempts. The first version showed the model its old code too,
and it wrote the same mistake four times. Now it hears only what was wrong. Of four wishes the first
version got one right. After the examples and the messages were changed, five of six new wishes were
right at the first attempt, in 6 to 90 seconds. The sixth mixed up which of two should be higher: the
kernel sees that a part does no harm, not that it does what was asked. So the chat shows the code.

**The speed of the network.** `pace()` gives the KB a second that a program may move, and 0 for no
limit. It can only slow down: it opens no connection and gives no right, and no program gets less than
16 KB a second, whatever the part says. A program and what it started count as one, so the browser is
held together with the program that fetches its pages. Questions for names are not held back. There is
no comparison with and without this kind of part, because what the person wants slow is slow on
purpose; a mistake still ends it at once. In the test a file of 300 KB took 3.1 s at 100 KB a second
and 18.7 s at the lowest speed.

The model wrote this function wrong for all of the first four wishes, as `order()` or as code that did
nothing. Now code looks for words such as "download" in the wish and gives the model only the rules for
this function, and a part that has the wrong function or does nothing goes back. The same four wishes
were right then, but of two new ones one was wrong and one did only a part of what was asked.

**A whole kernel on trial** (`kernel/next.c`, `kernel/watch.S`). `kernel start new.elf` says what will
happen, and with `yes` the file takes the place of the kernel that runs, without a restart of the
machine. In the chat "start the kernel new.elf" shows the same words with a button.

- One processor does not go with it. It runs a few instructions of the old kernel, with its caches off,
  and looks twice a second whether the new one still counts. After 6 seconds without a count, or 30
  seconds without the first one, it resets the machine. A panic and a shell that keeps ending do the same.
- The machine always loads the old kernel. If that finds the word "trying" in `/settings/kernel`, the
  new one has failed, and it is not started again. No program can write this file or the copy of the image.
- After 20 seconds the new kernel is kept, and the processor that watched joins it. From then on the old
  kernel starts it at each start, watched again each time. `kernel old` goes back.
- In the test `kernel` (`tests/boot_test.py`) one hangs, one crashes, one never comes up and one is good.
  The old one was back after about 6, 2 and 31 seconds, and the files of the person were there.

What this does not do: it finds a kernel that stops, not one that lies. A new kernel is the whole
system, so in its 20 seconds it could also spoil the disk or give away rights. That is why only the
person can start one. It needs at least two processors, one kernel can only follow another one that agrees
on the last 16 KB of the memory, and Sense has no compiler for a whole kernel, so the file comes from
another computer.
