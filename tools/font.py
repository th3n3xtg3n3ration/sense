#!/usr/bin/env python3
# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Turns the fonts Inter, Geist Mono and DejaVu into the pictures that Sense draws.

The result is kept in assets/fonts.bin, so a build does not need this script.
Usage: tools/font.py FOLDER_OF_INTER FOLDER_OF_GEIST_MONO FOLDER_OF_DEJAVU
Needs Pillow with Raqm (for the distances between letters) and fontTools.
"""
import glob
import io
import struct
import sys

from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont
from PIL import ImageFont

SCALE = 2  # Pictures are made for a screen with two dots for each unit.
inter, geist, dejavu = sys.argv[1:4]


def parts(weight):
    """Geist Mono comes in pieces of the alphabet, each in all weights at once."""
    out = []
    for p in ("latin", "latin-ext", "cyrillic", "symbols2"):
        f = TTFont(glob.glob(f"{geist}/geist-mono-{p}-wght-normal-*.woff2")[0])
        f = instantiateVariableFont(f, {"wght": weight})
        f.flavor = None
        b = io.BytesIO()
        f.save(b)
        out.append(b.getvalue())
    return out


def file(path):
    return open(path, "rb").read()


SANS, MONO = file(f"{dejavu}/DejaVuSans.ttf"), file(f"{dejavu}/DejaVuSansMono.ttf")
# The files to look in, in this order, the size, and the width of all letters if it is one.
FONTS = [([file(f"{inter}/Inter-Regular.ttf"), SANS], 13.5, 0),
         ([file(f"{inter}/Inter-SemiBold.ttf"), SANS], 13.5, 0),
         ([*parts(420), MONO], 8 / 0.6, 8),
         ([file(f"{inter}/Inter-Medium.ttf"), SANS], 20, 0),
         ([file(f"{inter}/Inter-Light.ttf"), SANS], 38, 0),
         ([file(f"{inter}/Inter-Regular.ttf"), SANS], 11.5, 0)]
CHARS = sorted(set(list(range(32, 127)) + list(range(0xA0, 0x180)) + list(range(0x386, 0x3CF)) + list(range(0x400, 0x460)) +
                   [ord(c) for c in "ƏəẞȘșȚț–—‘’‚“”„•…‹›→←↑↓₺€✓×÷√≈≠≤≥∞▶■□▲▼│─┌┐└┘├┤┬┴┼█░�"]))
PAIRS = [ord(c) for c in "ABCÇDEFGĞHIİJKLMNOÖPQRSŞTUÜVWXYZabcçdefgğhıijklmnoöpqrsştuüvwxyz0123456789.,:;-'\"()/"]

head, glyphs, bits, kerns = b"", b"", b"", b""
count = pairs = 0
for files, size, cell in FONTS:
    fonts = [ImageFont.truetype(io.BytesIO(f), size * SCALE, layout_engine=ImageFont.Layout.BASIC) for f in files]
    maps = [TTFont(io.BytesIO(f)).getBestCmap() for f in files]
    ascent, descent = fonts[0].getmetrics()
    height = ascent + descent + (ascent + descent) % SCALE
    chars, first = [], count
    for cp in CHARS:
        i = next((i for i, m in enumerate(maps) if cp in m), None)
        if i is None:
            continue
        font, c = fonts[i], chr(cp)
        mask, offset = font.getmask2(c, "L")
        w, h = mask.size
        adv = cell * SCALE * 64 if cell else round(font.getlength(c) * 64)
        x = offset[0] + (round((adv / 64 - font.getlength(c)) / 2) if cell else 0)
        y = offset[1] + ascent - font.getmetrics()[0]
        glyphs += struct.pack("<IhhBBHI", cp, x, y, w, h, adv, len(bits))
        bits += bytes(mask)
        chars.append(cp)
        count += 1
    begin = pairs
    if not cell:  # A big size gives exact distances. They are kept in 1/1024 of the size.
        big = ImageFont.truetype(io.BytesIO(files[0]), 1024, layout_engine=ImageFont.Layout.RAQM)
        long = {a: big.getlength(chr(a), features=["-calt"]) for a in PAIRS}
        for a in sorted(PAIRS):
            for b in sorted(PAIRS):
                k = round((big.getlength(chr(a) + chr(b), features=["-calt", "-liga"]) - long[a] - long[b]) * size * SCALE / 16)
                if abs(k) >= 12:  # In 1/64 of a dot.
                    kerns += struct.pack("<HHi", b, a, k)
                    pairs += 1
    head += struct.pack("<hhIIII", ascent, height, first, len(chars), begin, pairs - begin)
start = 16 + len(head)
out = struct.pack("<IIII", len(FONTS), start, start + len(glyphs), start + len(glyphs) + len(kerns)) + head + glyphs + kerns + bits
open("assets/fonts.bin", "wb").write(out)
print(len(out), "bytes,", count, "glyphs,", pairs, "pairs")
