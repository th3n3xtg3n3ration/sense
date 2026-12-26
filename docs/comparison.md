# Sense beside other operating systems

This is about one thing: an assistant that works on the computer for you. As a whole
system, Windows, macOS, Linux, ChromeOS, Android and iOS are decades ahead of Sense.
The rows about others come from the makers' pages and the press as found in December
2026, partly from search summaries. Nobody ran the systems side by side for this.

| | Can it act? | Where does the model run? | What stands between the model and your files? |
|---|---|---|---|
| Windows 11, Copilot Actions | Yes, with files and apps. A preview, off by default | Not checked here | An account of its own for the agent, with access to chosen folders |
| macOS 27, Siri | Yes. Finder can create, rename, move, copy and delete. Beta | Not checked here | The actions that each app offers |
| ChromeOS, Gemini | In the browser, on Chromebook Plus | Not checked here | Not checked here |
| Ubuntu | Announced: local first, optional | On the computer, by plan | Not released yet |
| GNOME and KDE | Only with programs from others, such as Newelle | Depends on the program | Depends on the program |
| AIOS | Yes, in research: a layer for agents on top of another system | Either | Its own access manager |
| **Sense** | Yes: files in your documents, programs, notes, reminders | On the computer, always. No account | Fixed rules in code that judge each step, and a file system that keeps old versions |

## What is good about Sense here

- Nothing you write to the assistant leaves the computer, and there is no other way to run it.
- The model has no rights to files. It writes steps, and code that it cannot change decides.
- Files keep their versions in the file system itself, so taking back needs no extra copy.
- The whole system is small enough for one person to read.

None of these ideas is new alone. Agents with undo, separate rights and local models all
exist. What is uncommon is a system written from scratch around them.

## Where Sense is far behind

- It runs in a virtual machine (QEMU on a Mac), not on a real computer.
- It has a handful of apps, a browser without pictures, forms or scripts, no sound and no users.
- Its model has four billion weights and needs about 4 GB of free memory. The first answer
  took about 12 seconds in our measurements, later ones 1 to 4. It misunderstands more
  often than large models, above all in Turkish.
- It cannot see the screen or use the windows of other apps.
- No outsider has examined its security.
- Deleting a folder, stopping a program and turning off cannot be taken back. They ask first.

## Sources

- [Windows: security for agents](https://learn.microsoft.com/en-us/windows/security/book/operating-system-agentic-security) and [Copilot Actions](https://blogs.windows.com/windows-insider/2025/11/17/copilot-on-windows-copilot-actions-begins-rolling-out-to-windows-insiders/)
- [macOS: Siri and files](https://support.apple.com/guide/mac-help/mac88e1mkh19) and [a review of macOS 27](https://www.macstories.net/stories/macos-27-the-macstories-review/6/)
- [ChromeOS 144](https://www.ghacks.net/2026/01/24/gemini-arrives-in-chrome-with-the-chromeos-144-update/)
- [Ubuntu's plans](https://www.techpowerup.com/355220/ubuntu-details-ai-desktop-integration-optional-local-first-privacy-and-security-by-design) and [Newelle for GNOME](https://phoronix.com/news/gnome-ai-newelle-1.2)
- [AIOS, arXiv 2403.16971](https://arxiv.org/abs/2403.16971v2)
- [Parallax, arXiv 2604.12986](https://arxiv.org/abs/2604.12986) and [Cordon, arXiv 2606.17573](https://arxiv.org/abs/2606.17573), on how to make agents safe
