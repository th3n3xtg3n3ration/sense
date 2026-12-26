# One chat for the whole system

A decision, the reasons for it, and what speaks against it. Written on 26 December 2026,
before the code. What is not built yet is marked so in the list at the end.

## The decision

1. **There is one chat.** Every question and every wish goes there: from the bar at the top,
   from the keyboard, and from any window. No other window has a place to talk.
2. **Each window has the logo of Sense in its title**, and nothing more. It opens the one chat,
   which then knows which window, and which file in it, is meant. The person can take that away.
3. **The chat shows live cards, not descriptions.** Who wants another look gets the switch for
   it, in the chat, and not a sentence about where to find it. A card and the window of the
   settings are drawn by the same code, so they cannot differ.
4. **The windows stay.** The chat is the first way, not the only one. What can be pointed at can
   be clicked, dragged, or done from its menu, without the model.
5. **Code opens the cards, not the model**, whenever the words are clear. The model may only
   choose from the list of cards. So a setting opens at once, and also without a model.
6. **The model may go into the kernel, on trial.** This was first decided the other way, and
   changed after an objection: the aim is a system that may do nearly everything, with a few
   simple guards. What it writes for the kernel is checked, tried, compared and taken back by the
   kernel itself. See "The model in the kernel" in `ARCHITECTURE.md`.
7. **It asks seldom and early.** Before something that cannot be taken back, always. For what can
   be taken back, there is "Undo". Code decides this, not the model.
8. **It does the thing, and if it cannot, it shows the way.** No window has to be opened for what
   can be said in the chat or typed in the terminal. A clear wish is done by code at once, even
   while the model still thinks. What the assistant may not do comes with the command for the
   person to type, but never after it has read a web page. A slip in the terminal gets "Did you mean".
9. **What is done is told in one line, in the past tense.** "✓ Switched to the light theme", as in a
   terminal, with "Undo" at the end of the line. It is no card and it does not repeat the order.
   Only steps that wait for a yes are a card. The terminal prints the same line.
10. **Apps are wished for in the chat too.** The Studio has no field for it any more. "Make me a snake
    game" starts the Studio, and a wish from the logo of the Studio or of the app itself changes that
    app. The Studio shows how far it is. What the model proposes by itself waits for a yes.

## What speaks for it, and what against it

| Found | What follows |
|---|---|
| People and a model preferred a made interface to plain chat in 84 of 100 cases against one model and 69 against another. With real users it was 51 to 41, and for simple questions they preferred chat (Generative Interfaces, 2508.19227) | Cards for choices, plain sentences for answers. No card where a sentence is enough |
| Making that interface took minutes (the same) | Cards are part of the system, never written by the model |
| 12 people who could point at things were about twice as fast as with chat alone, and wrote half as many prompts. For wishes about the whole, chat alone did as well (DirectGPT, 2310.03691) | Against chat as the only way. Menus and windows stay |
| To say what one wants, one must know what is possible (Gulf of Envisioning, 2309.14459, an argument, not an experiment) | The chat shows what it can do, with examples that can be clicked |
| A system that puts one chat in place of the desktop was proposed, without any experiment (AgentOS, 2603.08938) | No evidence that it works. We do not remove the desktop |
| Of 48 people, 81 % wanted to be asked in between rather than only at the end; tasks took 13.5 % less time. Early mistakes gain most from it (2510.05307) | The plan is shown before it runs, not after |
| With one to three questions for a task, 86 to 94 % of the result remained, and the burden fell by 36 to 73 % (simulated users, 2610.24411) | At most one question in an answer, and never for what can be looked up |
| Asking at each step was among the worst rules for when to step in (2602.17588) | No "are you sure" for what can be undone |
| Small models wrote valid calls in 0 to 7 % of cases without examples; the best one got 85 % right after training for it (2504.19277) | The model's words are checked by code, and there are few commands |
| Showing only the tools that fit the question halved the prompt and raised the success from 78.9 to 80.1 % (TinyAgent, 2409.00608) | Idea for later: show the model only the commands that fit |
| When to speak up unasked was decided better, and 4 to 7 times faster, by a small graph model than by a language model (2605.30152) | Hints come from code that watches events, as the notice of a stopped program does |
| Moving the check of each action out of the model brought successful attacks from about 40 % to 4 %, in a simulated phone (Aura, 2602.10915) | As here already: rights in the kernel, text from pages is marked |

## How well these were read

Not all papers on this were read; there are far too many. Of fourteen opened for this, AgentOS, LUMOS
(2606.30697), Aura without its appendices, 2602.17588 and 2504.19277 were read whole. Of
2508.19227, 2310.03691, 2309.14459 and 2510.05307 the first two thirds or so were read, and the
rest as a summary. Of TinyAgent, 2610.24411 and 2605.30152 the results and conclusions were
read. AIOS (2403.16971) was read without its appendix. Jelly (2503.04084) had only 8
participants and no comparison. Most are preprints. **None of them tested what is decided here**:
one chat with cards for a whole system. That is a bet, and must be measured.

## Ten everyday tasks

`tools/measure.py` carries out each task both ways in the system and looks up whether it is done.
Nobody was watched: the time of a person is reckoned from the steps with the keystroke-level model
(Card, Moran and Newell, 1980), and what the system itself takes is measured and added.

| Task | Sentence | First letters | Windows |
|---|---|---|---|
| Light theme | 6.8 s | 3.7 s | 4.0 s |
| What time is it | 4.8 s | | 0 s, it is at the top |
| Write a note | 7.9 s | | 7.3 s |
| Reminder for tomorrow | 12.4 s | | not possible |
| Open the calendar | 5.4 s | 3.4 s | 2.7 s |
| 12 * 34 | 4.6 s | | 4.7 s |
| See my documents | 7.9 s | 3.4 s | 2.7 s |
| New folder | 7.9 s | | 7.0 s |
| Delete a file | 9.2 s | | 4.6 s |
| Stop a program | 7.7 s | | 2.7 s |

**For small things the whole sentence is slower than the window in eight of nine.** It wins where
there is no window for the wish, and it should win where a task has many steps, which these ten do
not show. The model also counts only the hands of somebody who knows where everything is. Finding a
button for the first time is not in it, and that is what a sentence saves. So the desktop stays, and
the bar completes a wish from its first letters.

The first run found more than times: "make a folder", "delete budget.txt" and "close the paint
program" were not understood without the large model. Code does them now.

## Not built yet

- [x] The settings as cards in the chat, by the same code as the window (`user/cards.c`)
- [x] The logo in the title of each window, which opens the one chat with what is meant
- [x] The bar at the top hands sentences to the chat
- [x] The text box of the editor is gone; what the model can do with a text is in its menu
- [x] The text box of the studio goes; wishes for an app are said in the chat
- [x] The running programs and the reminders as live lists in the chat, and `remind` in the terminal
- [x] The files as a list in the chat: a click opens a file or goes into a folder
- [x] A part of the kernel, written by the model, with its code and its trial
- [x] Examples to click in an empty chat
- [x] A measurement: ten everyday tasks, by chat and by window, in time and clicks (below)
- [x] Several clear wishes in one sentence, joined with commas, are one plan by code. With the real model the same
  sentence once left out the folder and once turned its name into English; the trial stopped it before a file was touched
- [x] A plan with a step that is not possible goes back to the model once, and is not shown as half a plan
- [x] Folders, deleting a named file and closing a program by code, and the first letters of a wish in the bar
