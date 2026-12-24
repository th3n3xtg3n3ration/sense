# What comes next, in order

1. **Several cores.** Locks in the kernel, then a scheduler for all cores. The
   language model needs them.
2. **A language model inside the system.** An inference engine written here, as a
   service that programs can call. It gets the same rule as today's network: it
   proposes, ordinary code checks and acts, and what cannot be undone is asked.
3. **Permissions.** Each program gets only the folders and calls that it needs.
4. **Network.** virtio-net, IP, TCP, DNS, then TLS.
5. **A real computer.** A Raspberry Pi first: its interrupt controller, SD card,
   USB input and screen.
6. **Users**, an encrypted disk, and programs that can be installed.
7. **Sound**, pictures, and a web browser.

Known limits: a file can be 24 MB at most, a path 127 bytes, and there can be 64
processes and 32 windows. Turkish time (UTC+3) is built in. Any program can
stop another one or turn the machine off, until step 3.
