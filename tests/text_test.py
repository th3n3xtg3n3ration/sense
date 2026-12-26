#!/usr/bin/env python3
# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Checks that every Turkish text on the screen has its English text."""
import glob
import re
import sys

STRING = r'"((?:[^"\\]|\\.)*)"'
pairs = re.findall(r"\{" + STRING + r",\s*" + STRING + r"\}", open("user/en.h").read())
english, bad = dict(pairs), []
used = set()
for name in glob.glob("user/*.c") + ["user/gfx.h"]:
    text = open(name).read()
    used |= set(re.findall(r"\bL\(" + STRING, text)) | set(re.findall(r"\bN\(" + STRING, text))
    for s in re.findall(r"\bL\([^()\"]*\? " + STRING + " : " + STRING, text):
        used |= set(s)
bad += [f"no English text: {s}" for s in used - set(english)]
if len(english) != len(pairs):
    bad.append("a text is there twice: " + str([a for a, _ in pairs if [p[0] for p in pairs].count(a) > 1]))
for tr, en in pairs:
    kinds = [re.findall(r"%0?\d*(l?[sdux])", s.replace("%%", "")) for s in (tr, en)]
    if kinds[0] != kinds[1]:
        bad.append(f"the %-signs differ: {tr}")
print("\n".join(bad) or f"text: ok, {len(pairs)} texts in two languages")
sys.exit(bool(bad))
