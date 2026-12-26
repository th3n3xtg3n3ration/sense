#!/usr/bin/env python3
# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Makes a file that Sense can install from a program.

    python3 tools/pack.py build/calculator.elf sums.sense name=sums memory=64
    python3 tools/pack.py weather.elf weather.sense name=weather net=wttr.in documents=read

The words are those of kernel/install.c, and the person sees them before the program is installed.
"""
import sys


def pack(program, **wants):
    if not program.startswith(b"\x7fELF"):
        raise ValueError("this is not a program")
    lines = ["sense program 1", *(f"{k} {v}" for k, v in wants.items()), "---", ""]
    return "\n".join(lines).encode() + program


if __name__ == "__main__":
    if len(sys.argv) < 4 or not all("=" in a for a in sys.argv[3:]):
        sys.exit(__doc__)
    with open(sys.argv[1], "rb") as f:
        made = pack(f.read(), **dict(a.split("=", 1) for a in sys.argv[3:]))
    with open(sys.argv[2], "wb") as f:
        f.write(made)
