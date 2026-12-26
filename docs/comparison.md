# Sense compared with other operating systems

This compares how each system lets an assistant act on files and settings. It covers agent features only, not the whole system. The sources were read as search summaries and public pages, not as full papers, so treat the details as a snapshot from December 2026.

| System | Built-in assistant | Acts on files | Asks before a change | Undo | Runs without an account or cloud |
|---|---|---|---|---|---|
| Windows 11 (Copilot Actions) | Yes, experimental, off by default | Yes, in its own agent account | Preview feature | Not guaranteed per a secondary source | No, needs Microsoft services |
| macOS (Siri, AI features) | Yes, beta, with App Intents | Create, rename, move, copy, delete in Finder | Per app intent | Limited | Partly |
| ChromeOS (Gemini) | Yes, on Chromebook Plus | Collections on the device | Not described in detail | Not described | Partly, on-device for some features |
| Ubuntu / GNOME / KDE | Ubuntu plans a local-first entry point, GNOME has third-party assistants, KDE has none built in | Through third-party extensions | Depends on the extension | Depends on the extension | Yes for local models |
| AIOS (research, arXiv 2403.16971) | Research LLM agent layer | Yes in experiments | Not a product | Not a product | Research setting |
| Sense | Yes, a small local model (Gemma 3 4B) inside the system | Only inside the documents folder, and by steps | Yes: a change the person did not ask for waits for a yes | Every step has a printed way back, and the file system keeps versions | Yes, no account, no network needed |

## Where Sense is ahead

- The assistant runs fully on the machine. The code, not the model, decides whether a step runs. The model has no rights of its own.
- Each change is named, judged and either done at once, asked for, or refused. Deleting outside the documents, stopping the system's own parts, and changes the person did not ask for are refused or asked. A change to a file that the person did not name in their words is asked too, so a file that the model read cannot make it change something else.
- The file system keeps every version, so most changes can be taken back with one command.

## Where Sense is far behind

- Hardware: it runs only in QEMU on Apple silicon.
- Apps, speed, model quality and security review: all are small and young. The model is 4 billion parameters and answers in seconds, not instantly.
- No real network stack for the public internet beyond the test setup.

## Research notes

Papers on agent safety use the same ideas: transactions, shadow state and undo. These are preprints and were not peer-reviewed at the time of reading.

Sources:
- [OS Agents survey, arXiv 2508.04482](https://arxiv.org/abs/2508.04482v1)
- [Atomix, arXiv 2602.14849](https://arxiv.org/html/2602.14849v1)
- [Cordon, arXiv 2606.17573](https://arxiv.org/pdf/2606.17573)
- [AaOS, arXiv 2612.14107](https://arxiv.org/pdf/2612.14107)
- [Parallax, arXiv 2604.12986](https://arxiv.org/pdf/2604.12986)
- [Revisable by Design, arXiv 2604.23283](https://arxiv.org/pdf/2604.23283)
- [GoEX, arXiv 2404.06921](https://arxiv.org/pdf/2404.06921)
- [Quine, arXiv 2603.18030](https://arxiv.org/pdf/2603.18030)
- [Windows agentic security](https://learn.microsoft.com/en-us/windows/security/book/operating-system-agentic-security)
- [Copilot Actions in Windows 11](https://blogs.windows.com/windows-insider/2025/11/17/copilot-on-windows-copilot-actions-begins-rolling-out-to-windows-insiders/)
- [macOS Siri file actions](https://support.apple.com/guide/mac-help/mac88e1mkh19)
- [Gemini in Chrome on ChromeOS 144](https://www.ghacks.net/2026/01/24/gemini-arrives-in-chrome-with-the-chromeos-144-update/)
- [Ubuntu AI desktop plans](https://www.techpowerup.com/355220/ubuntu-details-ai-desktop-integration-optional-local-first-privacy-and-security-by-design)
- [GNOME Newelle](https://phoronix.com/news/gnome-ai-newelle-1.2)
