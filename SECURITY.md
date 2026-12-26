# Security

**Do not trust Sense with anything that matters yet.** It is young, and nobody from outside has examined it. The ciphers follow their standards and agree with OpenSSL in the tests, which is not the same as a review.

## Reporting a hole

Please use **Report a vulnerability** on the *Security* tab of the repository, so that it stays private until it is
repaired. Say what you did, what happened and which commit it was. There is no reward, and there are thanks in the
[change log](CHANGELOG.md) if you want them.

## What Sense promises

These are meant to hold. If one does not, it is a hole:

- A program reads, changes and reaches only what [its rights](ARCHITECTURE.md#rights-kernelrightsc) allow.
- The language model cannot do anything by itself. Its words go through fixed rules in code, and through the kernel
  once more. No page and no file can make the assistant change something without your yes.
- What you take away from a program with `rights`, no program, sentence or model gives back without your yes.
- A private window leaves nothing on the disk or in the memory of the machine after it is closed.
- A locked disk cannot be read without the password or the recovery key, and changed data is noticed.
- A power cut leaves the old file or the new one, never half of one.

## What it does not promise

- Whoever controls the virtual machine's host sees everything, its memory included.
- A locked disk does not show that an older state of it was put back.
- While the computer runs, the key of the disk is in the memory, also behind the locked screen.
- Nobody signs an installed program. It says what it can do, not who made it.
- A program that is held to one web address can also reach others that share the same server.
- A new kernel that you start yourself is the whole system. The trial finds one that stops, not one that lies.
