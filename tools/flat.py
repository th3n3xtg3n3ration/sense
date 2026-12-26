#!/usr/bin/env python3
# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Writes the parts of an ELF file as they lie in the memory: flat.py sense.elf sense.bin"""
import struct
import sys

elf = open(sys.argv[1], "rb").read()
at, count = struct.unpack_from("<Q", elf, 32)[0], struct.unpack_from("<H", elf, 56)[0]
parts = [struct.unpack_from("<IIQQQQQQ", elf, at + 56 * i) for i in range(count)]
parts = [(pa, elf[off:off + size]) for kind, _, off, _, pa, size, _, _ in parts if kind == 1 and size]
first = min(pa for pa, _ in parts)
out = bytearray(max(pa + len(b) for pa, b in parts) - first)
for pa, b in parts:
    out[pa - first:pa - first + len(b)] = b
open(sys.argv[2], "wb").write(out)
