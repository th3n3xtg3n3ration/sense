# What comes next, in order

1. **A better language model.** The engine is there. It needs a checkpoint that
   was trained on much more text, then summaries and search by meaning. A larger
   one also needs threads, so that one program can use several cores.
2. **Permissions.** Each program gets only the folders and calls that it needs.
3. **Network.** virtio-net, IP, TCP, DNS, then TLS.
4. **A real computer.** A Raspberry Pi first: its interrupt controller, SD card,
   USB input and screen.
5. **Users**, an encrypted disk, and programs that can be installed.
6. **Sound**, pictures, and a web browser.

Known limits: a file can be 24 MB at most, a path 127 bytes, and there can be 64
processes and 32 windows. Turkish time (UTC+3) is built in. Any program can
stop another one or turn the machine off, until step 2.
