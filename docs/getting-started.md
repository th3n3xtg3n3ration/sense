# Getting started

## What you need

- A **Mac with Apple silicon**. It is what Sense is made and tested on. A 64-bit ARM Linux with KVM should work as
  well, and any other computer slowly, since QEMU then plays the processor. Neither has been tried.
- **QEMU**, **clang**, **lld** (LLVM's, or the one that comes with Rust) and **Python 3**.

```bash
brew install qemu lld
```

## Build and start

```bash
make run
```

This builds the system in some seconds and opens it in a window. The disk is the file `disk.img` in the same folder.
Delete it to begin anew.

## Give it a language model

Everything works without one, except for the assistant's answers and the apps it makes. Sense uses Google's
**Gemma 3 4B**, which is not a part of this repository and has [its own terms](https://ai.google.dev/gemma/terms).
If you have [Ollama](https://ollama.com), this gets it (3.3 GB), and Sense finds it by itself:

```bash
ollama pull gemma3:4b
```

You can also name a file:

```bash
SENSE_MODEL=/path/to/gemma-3-4b-it-q4_k_m.gguf make run
```

It needs about **4 GB of free memory**. With less, the computer reads the model from its disk again and again, and
an answer takes minutes. The file is only read. Nothing that you write leaves the computer.

## The first five minutes

Press **Ctrl+Space** and write:

1. `switch to light theme`
2. `take a note: buy bread`, then `what did I write down?`
3. `build a breathing exercise`, and watch it being written
4. `who read my files?`
5. `türkçeye geç`, and `switch to english` to come back

The keyboard is Turkish Q at first. Write `show keyboard` to choose the English one.

## When something does not work

| What you see | What it is |
| --- | --- |
| "Sense was started without the language model" | No model was found. See above |
| The first answer takes minutes | There is too little free memory. Close something large |
| Letters come out wrong | The keyboard. Write `show keyboard` |
| A page looks empty | It needs scripts, and the browser has none |
| A page does not open | The server may know only old and weak ways to be secure, which Sense refuses |
