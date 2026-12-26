# The kernel that changes

A part of the kernel can be written while it runs, by you or by the assistant. The guards are few, and none of them
trusts whoever wrote it.

## Say it

> change the kernel: the window I look at goes first

The language model writes a small program, the chat shows its code, and the kernel puts it on trial:

1. **It cannot name an address.** The code runs on a small machine inside the kernel that has a stack and a few numbers.
   Each step is checked while it runs.
2. **It is tried on made-up programs first**, 64 times. One that hangs or makes a mistake is not taken.
3. **Then it is on in one half of the time and off in the other**, in slices of a quarter of a second, and the kernel
   compares how long each program had to wait. If one is worse off, the part is thrown away.
4. **That never ends.** Later it is left out in one slice of eight, and still compared.
5. `kernel off` takes it out, and so does a restart.

What the kernel sees is that a part does no harm. It does not see whether it does what you asked. So the code is there
for you to read.

## Write it

```c
int slice() { return is("model") ? 4 : 10; }
```

`kernel try FILE` builds it and puts it on trial. There are three places: `order()` says who goes first, `slice()` how
long a program may go on, and `pace()` how fast it may use the network. `kernel` shows what is there now.

## A whole new kernel

`kernel start new.elf` puts another kernel in the place of the one that runs, without a restart. One processor stays
with the old one and looks twice a second whether the new one is alive. If it hangs or crashes, the old kernel is back
within seconds, with your files as they were. After 20 seconds the new one is kept, and `kernel old` goes back.

It finds a kernel that stops, not one that lies. So only you can start one, never the assistant.
