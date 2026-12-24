#!/usr/bin/python3
"""Turns the DejaVu fonts into the picture file that Sezgi's programs use.

The result is kept in assets/fonts.bin, so a build does not need this script.
Usage: tools/font.py FOLDER_WITH_THE_TTF_FILES
"""
import struct
import sys

from PIL import ImageFont

FONTS = [("DejaVuSans.ttf", 14), ("DejaVuSans-Bold.ttf", 14), ("DejaVuSansMono.ttf", 14),
         ("DejaVuSans.ttf", 20), ("DejaVuSans.ttf", 36), ("DejaVuSans.ttf", 12)]
CHARS = sorted(set(list(range(32, 127)) + list(range(0xA0, 0x180)) +
                   [ord(c) for c in "–—‘’“”•…→←↑↓₺€✓×÷√▶■□▲▼│─┌┐└┘├┤┬┴┼█░�"]))

head, glyphs, bits = b"", b"", b""
count = 0
for name, size in FONTS:
    font = ImageFont.truetype(f"{sys.argv[1]}/{name}", size)
    ascent, descent = font.getmetrics()
    head += struct.pack("<hhII", ascent, ascent + descent, count, len(CHARS))
    for cp in CHARS:
        box = font.getbbox(chr(cp))
        mask, offset = font.getmask2(chr(cp), "L")
        w, h = mask.size
        glyphs += struct.pack("<IhhBBHI", cp, offset[0], offset[1], w, h,
                              round(font.getlength(chr(cp)) * 64), len(bits))
        bits += bytes(mask)
        count += 1
start = 12 + len(head)
out = struct.pack("<III", len(FONTS), start, start + len(glyphs)) + head + glyphs + bits
open("assets/fonts.bin", "wb").write(out)
print(len(out), "bytes,", count, "glyphs")
