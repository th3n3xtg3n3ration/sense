# The assistant

There is one chat, and it can do what the system can do. Open it with **Ctrl+Space**, with the bar at the top, or with
the logo in the title of any window. From there it knows which window and which file you mean.

## What you can say

| You write | What happens |
| --- | --- |
| `how much is my rent` | it looks through your files and answers |
| `make a folder taxes, move invoice.txt to it` | both steps are tried first, done as one, and have an **Undo** |
| `what changed between old.txt and new.txt` | both texts, side by side |
| `make a table of costs.txt`, then `as a chart` | a table, a chart |
| `build a tip calculator` | it writes the app, tries it and opens it |
| `turn the volume down` | done, and the card with the volume is there |
| `remind me to call Ada tomorrow at 9` | a reminder, which rings |
| `who read my files?` | the trail of the kernel |
| `the browser may only reach wikipedia.org` | a limit that the kernel keeps |
| `why did the calculator close?` | the kernel's own record, in words |
| `change the kernel: the window I look at goes first` | a small program for the kernel, on trial |

Several wishes in one sentence, joined with commas, are one plan. It speaks English and Turkish.

## Three speeds

1. **Code**, at once: clear wishes such as the theme, the volume, notes, folders and reminders need no model.
2. **A tiny network** of 165 KB guesses what is meant when the words are not quite clear. Of 144 sentences that it had
   never seen it got 138 right, and would have done the wrong thing for 5.
3. **The language model**, for everything else. The first answer took about 12 seconds in our measurements,
   later ones 1 to 4, on a Mac with enough free memory.

## What stands between it and your files

The model has no rights at all. It is a program that gets words and gives words. When it wants something done, it writes
a line, and code that it cannot change decides:

| | |
| --- | --- |
| **Done at once** | what you asked for, when nothing is lost by it. There is an Undo |
| **Waits for your yes** | what loses something, what you did not ask for, and every change after it has read a web page |
| **Refused** | anything outside your documents. The kernel refuses it once more by itself |

A plan with several steps is tried in a layer over the files first. If a step fails there, nothing is begun. When it
waits for you, it says how many files would be new, moved, changed and gone.

## What it cannot do

- It sees your files and the state of the system. It does not see the screen, and cannot use the windows of programs.
- It has four billion weights. It is wrong more often than the large models you may know, above all in Turkish and
  with long tasks.
- Deleting a folder, stopping a program and turning off cannot be taken back. It asks before.
