#!/usr/bin/env python3
# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Compares the ciphers of the disk with the published examples, with Python and with openssl."""
import hashlib
import os
import random
import shutil
import subprocess
import sys

BIN = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "secret_test")
P = (1 << 130) - 5
rnd = random.Random(5)


def rounds(x):
    def q(a, b, c, d):
        for up, by, k in ((a, d, 16), (c, b, 12), (a, d, 8), (c, b, 7)):
            x[up] = (x[up] + x[b if up == a else d]) & 0xFFFFFFFF
            v = x[by] ^ x[up]
            x[by] = (v << k | v >> (32 - k)) & 0xFFFFFFFF
    for _ in range(10):
        for i in range(4):
            q(i, i + 4, i + 8, i + 12)
        for i in range(4):
            q(i, (i + 1) % 4 + 4, (i + 2) % 4 + 8, (i + 3) % 4 + 12)
    return x


def words(b):
    return [int.from_bytes(b[i:i + 4], "little") for i in range(0, len(b), 4)]


def xchacha(key, nonce, data):
    x = rounds(words(b"expand 32-byte k" + key + nonce[:16]))
    key = x[:4] + x[12:]
    out = b""
    for i in range(0, len(data), 64):
        s = words(b"expand 32-byte k") + key + [i // 64, 0] + words(nonce[16:])
        out += b"".join(((a + b) & 0xFFFFFFFF).to_bytes(4, "little") for a, b in zip(rounds(s[:]), s))
    return bytes(a ^ b for a, b in zip(data, out))


def poly(k, d):
    r, h = int.from_bytes(k[:16], "little") & 0x0FFFFFFC0FFFFFFC0FFFFFFC0FFFFFFF, 0
    for i in range(0, len(d), 16):
        h = (h + int.from_bytes(d[i:i + 16] + b"\1", "little")) * r % P
    return ((h + int.from_bytes(k[16:32], "little")) & (1 << 128) - 1).to_bytes(16, "little")


def main():
    asks, wants = [], []

    def ask(line, want):
        asks.append(line), wants.append(want.hex())
    key = bytes(range(0x80, 0xA0))  # The example of the draft for XChaCha20.
    nonce = bytes(range(0x40, 0x58))
    text = (b"Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.")
    assert xchacha(key, nonce, b"\0" * 64 + text)[64:].hex().startswith("bd6d179d3e83d43b9576579493c0e939")
    for n in [1, 15, 16, 17, 63, 64, 65, 480, 512, 1000, 4096] + [rnd.randrange(1, 600) for _ in range(60)]:
        k, d = rnd.randbytes(56), rnd.choice((rnd.randbytes(n), b"\xff" * n, b"\0" * n))
        ask(f"chacha {k.hex()} {d.hex()}", xchacha(k[:32], k[32:], d))
        ask(f"tag {k.hex()} {d.hex()}", poly(xchacha(k[:32], k[32:], b"\0" * 32), d))
        size = rnd.randrange(1, 65)
        ask(f"blake {size} {d.hex()}", hashlib.blake2b(d, digest_size=size).digest())
    ssl = next((s for s in ("/opt/homebrew/bin/openssl", "/usr/local/bin/openssl", shutil.which("openssl")) if s and os.path.exists(s) and
                b"ARGON2ID" in subprocess.run([s, "list", "-kdf-algorithms"], capture_output=True).stdout.upper()), None)
    count = 0
    for kb, turns in [(8, 1), (8, 3), (12, 2), (64, 1), (512, 1), (516, 3), (1024, 4), (4096, 2)] * 3 if ssl else ():
        word, salt = rnd.randbytes(rnd.choice((1, 8, 20, 200))), rnd.randbytes(16)
        r = subprocess.run([ssl, "kdf", "-keylen", "32", "-kdfopt", f"hexpass:{word.hex()}", "-kdfopt", f"hexsalt:{salt.hex()}", "-kdfopt", f"iter:{turns}",
                            "-kdfopt", f"memcost:{kb}", "-kdfopt", "lanes:1", "ARGON2ID"], capture_output=True, text=True, check=True)
        ask(f"argon {turns} {kb} {word.hex()} {salt.hex()}", bytes.fromhex(r.stdout.strip().replace(":", "")))
        count += 1
    r = subprocess.run([BIN], input="\n".join(asks) + "\n", capture_output=True, text=True, timeout=120)
    assert not r.returncode and not r.stderr, r.stderr
    got = r.stdout.split()
    assert len(got) == len(wants), (len(got), len(wants))
    for a, g, w in zip(asks, got, wants):
        assert g == w, f"{a[:60]}: {g[:64]} instead of {w[:64]}"
    print(f"secret: ok, {len(asks) - count} cases by Python and {count} of Argon2id by {ssl}")


main()
