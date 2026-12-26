#!/usr/bin/env python3
# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Writes assets/roots.bin: the names and keys of those who may say who a server
on the internet is. They are the ones that this Mac trusts. Nothing is downloaded.
Each has the lengths of the name and the key (2 bytes each), the last second at
which it counts (8 bytes), the name and the key."""
import base64
import calendar
import re
import struct
import subprocess
import sys
import time

GOOD = [bytes.fromhex(h) for h in ("06092a864886f70d010101", "06082a8648ce3d030107", "06052b81040022")]


def take(b, at):
    """The kind of the piece at `at`, where its inside starts, and where it ends."""
    n, start = b[at + 1], at + 2
    if n & 0x80:
        k = n & 0x7F
        n, start = int.from_bytes(b[start:start + k], "big"), start + k
    return b[at], start, start + n


def root(der):
    at = take(der, take(der, 0)[1])[1]
    parts = []
    while len(parts) < 7:
        _, _, end = take(der, at)
        parts.append(der[at:end])
        at = end
    _, _, _, _, when, name, key = parts
    a = take(when, take(when, 0)[1])[2]
    kind, s, e = take(when, a)
    text = when[s:e].decode()
    if kind == 0x17:
        text = ("20" if text < "50" else "19") + text
    return name, key, calendar.timegm(time.strptime(text, "%Y%m%d%H%M%SZ"))


def pack(ders, now):
    out, n = b"", 0
    for der in ders:
        name, key, until = root(der)
        if until > now and any(g in key[:40] for g in GOOD) and len(key) >= 88:
            out += struct.pack("<HHQ", len(name), len(key), until) + name + key
            n += 1
    return out, n


def from_pem(text):
    return [base64.b64decode(m) for m in re.findall(r"-----BEGIN CERTIFICATE-----(.*?)-----END", text, re.S)]


if __name__ == "__main__":
    pem = subprocess.run(["security", "find-certificate", "-a", "-p", "/System/Library/Keychains/SystemRootCertificates.keychain"],
                         check=True, capture_output=True, text=True).stdout
    data, n = pack(sorted(set(from_pem(pem))), time.time())
    with open(sys.argv[1] if len(sys.argv) > 1 else "assets/roots.bin", "wb") as f:
        f.write(data)
    print(f"{n} roots, {len(data)} bytes")
