# Commands

`help` shows this in the terminal. A line that begins with `?` is a question for the assistant.

| Files | |
| --- | --- |
| `ls`, `cat`, `cp`, `mv`, `rm`, `mkdir`, `cd`, `echo` | what they do everywhere |
| `grep TEXT FILE`, `find WORDS` | search in a file, search in all files |
| `open FILE` | opens it in its program |
| `history FILE`, `restore FILE [VERSION]` | older versions, and one of them back |
| `view table FILE`, `view chart FILE`, `view compare FILE FILE` | ready views |

| Assistant | |
| --- | --- |
| `ask WISH` | does a clear wish at once: `ask take a note: buy bread` |
| `tell QUESTION`, `? QUESTION` | the language model answers |
| `cat a.txt \| tell - sum this up` | a question about what comes through the pipe |
| `remind` | your reminders |
| `habits` | what the system thinks you will open, and how to delete that |

| Control | |
| --- | --- |
| `rights PROGRAM` | what a program may do |
| `rights PROGRAM net HOST`, `… write no`, `… memory 50`, `… all yes` | [take something away](you-decide.md#limits), and give it back |
| `trail [WORD]`, `trail clear` | who did what, and why |
| `try PROGRAM …`, `try`, `keep`, `drop` | try without changing files |
| `moment hold NAME`, `moment back NAME`, `moment` | all files as they were |
| `ghost [PROGRAM …]` | without a trace |
| `lock`, `lock disk`, `lock password`, `lock off` | the screen, and the encrypted disk |
| `install FILE` | what a program wants, and with your yes, the program |

| System | |
| --- | --- |
| `ps`, `kill NUMBER`, `events`, `status`, `date` | programs, what went wrong, memory and time |
| `kernel`, `kernel try FILE`, `kernel write WISH`, `kernel off`, `kernel start FILE` | [the kernel that changes](kernel.md) |
| `volume up`, `down`, `off`, `0` to `8`, `play FILE.wav`, `play stop`, `play note 440 500` | sound |
| `lang tr`, `lang en`, `off`, `off restart` | language and power |
| `selftest` | tries the system from inside |

| Network | |
| --- | --- |
| `fetch ADDRESS [> FILE]`, `lookup NAME`, `net` | a page, an address, the state of the line |
| `home`, `home add`, `home sync`, `home forget NAME` | [machines at home](home.md) |
