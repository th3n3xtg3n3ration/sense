# What comes next, in order

1. **A language model that needs less.** The large one wants about 4 GB of free
   memory. A smaller one, search by meaning in one's own files, and speech come next.
2. **A real computer.** A Raspberry Pi first: its interrupt controller, SD card,
   USB input and screen.
3. **Users**, an encrypted disk, and programs that can be installed. The person
   then chooses what an installed program may do.
4. **Sound** and pictures.
5. **More of the internet**: forms, pictures and other alphabets in the browser,
   TLS 1.2, compressed pages, IPv6.

Known limits: a file can be 24 MB at most, a path 127 bytes, and there can be 64
processes, 32 windows and 32 connections. Turkish time (UTC+3) is built in. The rights of a
program cannot be changed by the person yet. Each program has a memory limit (128 MB
for built-in programs, 96 MB for the assistant's app, 48 MB for programs from the disk, see
`docs/design.md`), and a program without the right to launch may start 32 processes in
all. Nothing limits a program's share of the processor: a spinning program still takes
its turns, though a program that wakes up now goes first.
