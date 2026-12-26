# Twelve ideas, weighed

Twelve ideas were proposed on 26 December 2026. Each was held against the code and against what was
measured here. No papers were read for this. "Taken" means that it is in [ROADMAP.md](../ROADMAP.md).

| Idea | Verdict | What is taken, and what is not |
|---|---|---|
| Shadow run, and a way back for the whole system | **Taken, first** | A plan runs in a layer over the files, and becomes real as a whole or not at all. Not before every step: what can be undone needs no question |
| Ghost mode | **Taken, with the first** | The same layer, thrown away instead of kept. "No trace" is promised only for what Sense itself holds |
| A trail of what was read, sent and why | **Taken, second** | The kernel notes it. The reason is a link to the sentence that began the work, not a reason that the model makes up |
| Rights in plain words | **Taken, third** | The model turns the sentence into a fixed form, the person sees that form, and the kernel keeps it |
| Windows for one question | **Taken, changed** | Views that are part of the system, filled by the model. The model does not write a program for each question |
| A spinal cord and a brain | **Half** | Half of it is there. Preparing ahead is taken, acting unasked is not |
| A web shield | **Half** | The caged go-between is there. A page made short stays beside its own words. "The pure truth" is refused |
| Sense at home on several machines | **Later** | After a real computer, users and an encrypted disk |
| Learning at night | **Later, changed** | First a list of habits that can be read and deleted. Weights only for the small model, and only with a test |
| A system that repairs itself | **Changed** | Parts with a trial and a way back, in more places. No rewriting of its own source |
| No files and folders | **Refused as the only way** | Search by meaning and links on top. The files stay visible |
| An endless canvas without windows | **Refused for now** | Groups of windows that belong together. A canvas only if a trial with people speaks for it |

## One layer for two ideas

The shadow run and the ghost mode need the same thing: a set of programs that sees all files, while
what it writes goes to memory and not to the disk. At the end there are two buttons. *Keep* writes
all of it to the log as one record, so a power cut leaves all or nothing. *Throw away* wipes the
memory. Today a plan changes the files one after the other, and others can see it half done
(`docs/design.md`, the row on Cordon).

- **The whole system at a moment.** The disk is a log with numbers, so a moment is just a number, and
  going back is a new change at the end. But a cleaning keeps only five versions of a file. A moment
  must therefore be held until the person lets it go, and it costs space.
- **Not everything goes back.** A page that was fetched, a program that was closed and what was typed
  into it stay as they are. The preview has to say so.
- **Against a preview each time.** `docs/one-chat.md` has the evidence: asking at each step was among
  the worst rules. The preview comes when something would be lost, or when many files change.
- **What a ghost still leaves.** The other end of a connection sees it. In QEMU the Mac may write the
  machine's memory to its own disk. The index, the events, the reminders and the model's memory of
  the chat must be left out one by one, and a test has to read the whole disk for a secret word.

## The trail

The kernel notes 64 events, and only what went wrong: crashes, refusals, limits. Nothing is noted
when a program reads a file that it may read. What is missing is who read what, how many bytes went
to which address, and **which sentence began it**. The kernel cannot know why. It can carry a number
from the sentence to every program that the work starts, and then the answer to "why did it open
this?" is the person's own sentence, or "no sentence, the program did it by itself". It is a part of
the kernel and not of the hardware, and it must not become a diary against its owner: it is kept in
memory, it can be emptied, and a ghost leaves none.

## Rights in plain words

The rights are a table inside the kernel, and the person cannot change it. That is a known gap. The
sentence becomes a few fixed lines, such as `net wikipedia.org`, `documents no`, `memory 50`. Code
says them back in its own words, and those are what the person agrees to: a small model mixed up two
weights in one of six kernel parts, and a right that is the wrong way round is worse than none.

- Only the person widens a right. No sentence from a file or a page can.
- **A host is harder than it looks.** The kernel knows addresses and not names, and many sites share
  one address. The name must be held by the program that does TLS, which then has to be the only way
  out for the others.
- Until programs can be installed there are few programs to use it on. So it comes with them.

## Windows for one question

An app by the model took between one and a half and five and a half minutes here, and the first dice
game had two buttons, one of which did nothing. Nobody waits that long to compare two texts, and
nobody could trust the marks. Comparing is arithmetic, and code does it at once and without a
mistake. So there will be ready views: two texts side by side, a table, a chart, a calendar strip.
The model only chooses the view and the files. An app may use one file today, so a view needs a
list of exactly the files that it was opened with.

## Search by meaning, measured

Qwen 3 Embedding 0.6B was written for this system and gives nearly the same numbers as llama.cpp (the
cosine is 0.9991 to 0.9997 for three texts). A short text takes about 0.1 s on the Mac. Then it had to
find the right one of 12 short notes, for 16 questions, nearly all Turkish, that mostly do not share a
word with the note:

| | right note first | right note in the first three |
|---|---|---|
| The first way that was tried | 9 of 16 | 13 of 16 |
| The best of 32 ways | 12 of 16 | 13 of 16 |

The best way was chosen with the same 16 questions, so on new ones it is likely to be worse. And it
cannot say "nothing": questions that no note is about scored 0.25 to 0.30, and half of the right answers
scored less than 0.36. For 609 MB of memory that is not enough, so it is not in the system. The code is
on the branch `meaning`. It is worth another look with a model that knows Turkish better, or with
questions and notes of a real person.

## A spinal cord and a brain

Everyday wishes are already done by code, a network of 165 KB guesses the others, and the large model
wakes for the rest. The small language model suggests words in the editor at 0.7 ms a token. But after
a space its first word is right in 63 % of the few places where it dares to suggest, and in the chat
it writes nonsense. Something that is wrong in one of three cases may prepare, it may not act.

- Taken: having the likely file, program or sentence ready, where a wrong guess costs nothing. A
  table of what the person did at this point before is tried first. The model has to beat it.
- Refused: catching faults by a language model. The kernel sees a crash with certainty.

## A system that repairs itself

"All tests pass" does not prove that a change is right, least of all when the writer also sees the
tests. There is no compiler for the whole system inside Sense, and a model of four billion weights
does not mend a driver. What works is what is there: a small checked language, a dry run, a trial
beside the old behaviour, and no trust. That goes to more places. A whole kernel comes last, with the
old one watching. **The table of rights, the judge and the trial itself are never open to it.**

## No files and folders

Hiding the files takes away the one thing that is certain. When the model does not find the rent
contract, a person must be able to look for themselves, copy it and give it to somebody. So: search
by meaning, links between notes, pages and talks, and a chat that shows where each answer came from.
Whoever never wants to see a folder will not need to.

## A web shield

The browser shows words and links only, with no scripts and no cookies. The program that talks to the
internet has no right to files or the clipboard, and a page cannot make the assistant act without a
yes. A model that makes a page short can leave out or invent something, and a page can try to talk it
into that. It cannot know what is true. So a summary shows from which lines it was made, and the page
is one click away. Many pages are empty without their scripts, and this does not change that.

## Learning at night

Gemma is read from a file that belongs to somebody else and is never written. There is no training
code in the system. Above all, what has gone into weights cannot be looked at or taken out: a secret,
a mistake or a line from a hostile page would stay. A list says "writes dates as 26.12.", can be read
in the editor, and forgets when the line is deleted. If that is not enough, the small model may learn
from it, and the new weights are used only when they do better on texts that were kept aside.

## Home

Between machines there is nothing yet: the kernel only calls out. It needs a second machine, a key for
each, and rules for a file that was changed on both. Copying versions fits the log well. For the
model, whole questions go to the stronger machine. Splitting one model over a home network is not
planned.

## An endless canvas

In the measurement of ten tasks a window was the quicker way in most of them, and people find things
where they put them. A screen that arranges itself takes that away. Nothing here was tried with people, so this
is a judgment and not a result. Groups are cheap: the notes, pages and tools of one matter open, move
and close together. If that is used, the canvas gets its trial.
