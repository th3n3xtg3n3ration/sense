#!/usr/bin/env python3
# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Ten everyday tasks: by a sentence in the bar at the top, by its first letters, and by windows.

Each way is really carried out in the system, and its result is looked up afterwards. The
time a person needs is not measured, there is no person here. It is reckoned from the steps
with the keystroke-level model (Card, Moran and Newell, 1980): a key 0.28 s, pointing 1.1 s,
a click 0.2 s, a hand to the other device 0.4 s, a decision 1.35 s. What the system itself
takes until the result is there is measured, and added."""
import os
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vm import VM, make_disk

KEY, POINT, CLICK, HAND, THINK = 0.28, 1.1, 0.2, 0.4, 1.35
DOCK = {n: (330 + 62 * i, 760) for i, n in enumerate("studio files editor terminal tasks calculator calendar paint browser chat settings".split())}
# The Turkish keyboard, by the names of the American keys at these places.
SPECIAL = {" ": ["spc"], "*": ["minus"], ".": ["slash"], "ı": ["i"], "i": ["apostrophe"], "ş": ["semicolon"], "ç": ["dot"], "ö": ["comma"],
           "ğ": ["bracket_left"], "ü": ["bracket_right"]}

# The paint program may hold a picture that is not saved, so there the chat asks.
YES = {"çizimi kapat": [(748, 485)]}
# What of the sentence is enough, where the bar knows the rest.
SHORT = {"açık temaya geç": "açık", "takvimi aç": "tak", "belgelerimde ne var": "bel"}

# The sentence, the steps by windows, and a command with what it shows when the task is done.
TASKS = [
    ("Light theme", "açık temaya geç", [DOCK["settings"], (759, 279)], "cat /settings/settings.txt", "dark 0"),
    ("What time is it", "saat kaç", [], None, None),
    ("Write a note", "not al süt ve ekmek", [DOCK["editor"], "süt ve ekmek", ["ctrl", "s"], ["ret"]], "grep ekmek /documents/notes.txt", "süt ve"),
    ("Reminder for tomorrow", "yarın saat 9 da toplantıyı hatırlat", None, "remind", "toplant"),
    ("Open the calendar", "takvimi aç", [DOCK["calendar"]], "ps", " calendar "),
    ("12 * 34", "12 * 34", [DOCK["calculator"], "12*34", ["ret"]], None, None),
    ("See my documents", "belgelerimde ne var", [DOCK["files"]], None, None),
    ("New folder", "toplantı klasörü aç", [DOCK["files"], (828, 138), "toplantı", ["ret"]], "ls /documents", "toplantı"),
    ("Delete a file", "butce.txt dosyasını sil", [DOCK["files"], (283, 185), ["delete"]], "ls /documents", None),
    ("Stop a program", "çizimi kapat", [(945, 57)], "ps", None),
]


def type_text(vm, s):
    for c in s:
        vm.keys(*SPECIAL.get(c, [c]))


def reckon(steps):
    """Seconds a person needs for steps, with the hand on the mouse at first."""
    t, mouse, clicks, keys = THINK if steps else 0, True, 0, 0
    for s in steps:
        if isinstance(s, tuple):
            t += (0 if mouse else HAND) + POINT + CLICK
            mouse, clicks = True, clicks + 1
        else:
            t += (HAND if mouse else 0) + KEY * len(s)
            mouse, keys = False, keys + len(s)
    return t, clicks, keys


def done(vm, look, want, was, seconds=6):
    """How long until the result is there. None when it does not come."""
    start = time.time()
    while time.time() - start < seconds:
        out = vm.run(look)
        if (want in out) if want else (was not in out):
            return time.time() - start
        vm.wait_ms(30)
    return None


def way(steps, sentence, look, want, pictures, n):
    """A new machine for each task, so that none helps the next."""
    with tempfile.TemporaryDirectory() as d:
        disk = os.path.join(d, "m.img")
        make_disk(disk)
        vm = VM(disk, 2)
        try:
            vm.wait(r"/ > $")
            vm.run("lang tr")
            vm.run("write /documents/butce.txt kira")
            was = "butce.txt"
            if n == len(TASKS) - 1:
                was = " paint "
                vm.click(*DOCK["paint"])
                vm.wait_ms(1200)
            for s in (steps if sentence is None else [["ctrl", "spc"], sentence, ["ret"]] + YES.get(sentence, [])):
                if isinstance(s, tuple):
                    vm.click(*s)
                    vm.wait_ms(1000)
                elif isinstance(s, list):
                    vm.keys(*s)
                    if s != ["ret"] or sentence in YES:
                        vm.wait_ms(500 if s != ["ret"] else 1500)
                else:
                    type_text(vm, s)
            took = done(vm, look, want, was) if look else 0
            if not look:
                vm.wait_ms(1500)
            if pictures:
                vm.screenshot(os.path.join(pictures, f"{'chat' if sentence else 'window'}{n}.png"))
            return took
        finally:
            vm.stop()


def main():
    pictures = sys.argv[1] if len(sys.argv) > 1 else None
    only = [int(a) for a in sys.argv[2:]] or range(len(TASKS))
    for n in only:
        name, sentence, steps, look, want = TASKS[n]
        a = way(None, sentence, look, want, pictures, n)
        ta, _, keys = reckon([["ctrl", "spc"], sentence, ["ret"]] + YES.get(sentence, []))
        short = SHORT.get(sentence)
        c = way(None, short, look, want, None, n) if short else None
        line = f"{name:22} sentence: {ta + (a or 0):5.1f} s, {keys} keys{'' if a is not None else ' FAILED'}"
        if short:
            line += f" | first letters: {reckon([['ctrl', 'spc'], short, ['ret']])[0] + (c or 0):5.1f} s, {len(short) + 3} keys{'' if c is not None else ' FAILED'}"
        if steps is None:
            line += " | windows: not possible"
        else:
            b = way(steps, None, look.replace("notes", "yeni") if look else look, want, pictures, n)
            tb, clicks, keys = reckon(steps)
            line += f" | windows: {tb + (b or 0):5.1f} s, {clicks} clicks, {keys} keys{'' if b is not None else ' FAILED'}"
        print(line, flush=True)


if __name__ == "__main__":
    main()
