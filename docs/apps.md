# Apps

## Having one made

Write what you want: `build a quiz about capitals`. The Studio shows the code while it is written. Before you see the app,
the system plays with it for a moment, with random clicks and keys, and looks at its pictures for texts that are
cut off or on top of each other. What it finds goes back to the model. Then say what you want changed: `make it blue`.

A small model writes small apps. Expect one of a page, and expect to ask twice. It takes from one and a half to five
and a half minutes on the computer it was measured on, and longer when that was busy.

## Writing one yourself

An app is one file of JavaScript in `/documents/apps`. This is a whole one:

```javascript
app("Counter", 300, 200)

let n = load(0)

function draw() {
  clear("#101522")
  title("" + n)
  const b = buttons(["Less", "More"], 120)
  if (b == "More") { n++; note(660, 80) }
  if (b == "Less") n--
  if (b) save(n)
}
```

| Functions | |
| --- | --- |
| `app(name, width, height)` | the first line of every app |
| `draw()`, `tap(x, y)`, `key(k)` | yours to write. `draw` runs 30 times a second |
| `clear`, `rect`, `circle`, `line`, `text`, `box`, `title` | drawing. `title` and `box` find the place of the text themselves |
| `button`, `buttons`, `input` | things to click and to write in |
| `save(value)`, `load(first)` | one value, kept in the last line of the app's own file |
| `note(hz, ms)` | a sound |
| `random`, `shuffle`, `clock`, `dt`, `mouseX`, `mouseY`, `mouseDown`, `down(k)` | the rest |

An app can draw, make a sound and use its own file. It has no internet and sees no other file, so it does not matter
who wrote it. `assets/apps` has some to read.

## Installing a program

Programs in C come as a `.sense` file, whose first lines say what it wants:

```
sense program 1
name weather
net wttr.in
documents read
memory 64
---
```

`install weather.sense` reads these lines to you, and with your yes the kernel gives it just that. There is no
word for "all files" or "the whole internet". `tools/pack.py` makes such a file. Nobody signs it: it says what the
program can do, not who made it.
