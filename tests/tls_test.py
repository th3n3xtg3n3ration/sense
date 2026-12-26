#!/usr/bin/env python3
# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Tests TLS and certificates against the servers of openssl: what is right has to
work, and what is wrong in any way has to be refused."""
import hashlib
import os
import random
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
from roots import from_pem, pack  # noqa: E402

BIN = os.path.join(HERE, "..", "build", "tls_test")
SSL = next((p for p in ("/opt/homebrew/bin/openssl", "/usr/local/bin/openssl") if os.path.exists(p)), shutil.which("openssl"))
E_CERT, E_TLS, NOW = 23, 22, int(time.time()) + 3600  # The certificates are made in a moment.
CA = "basicConstraints=critical,CA:TRUE\nkeyUsage=critical,keyCertSign\n"
LEAF = "basicConstraints=CA:FALSE\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:sense.test,DNS:*.wild.test\n"


def ssl(*a, cwd):
    r = subprocess.run([SSL, *a], cwd=cwd, capture_output=True, text=True)
    assert not r.returncode, r.stderr


def make(d, name, key, by, ext, days=("-days", "30"), md="-sha256"):
    kind = ["genrsa", "-out", f"{name}.key", key[4:]] if key.startswith("rsa:") else ["ecparam", "-name", key, "-genkey", "-noout", "-out", f"{name}.key"]
    ssl(*kind, cwd=d)
    with open(f"{d}/{name}.ext", "w") as f:
        f.write(ext)
    ssl("req", "-new", "-key", f"{name}.key", "-subj", f"/CN={name}", "-out", f"{name}.csr", "-sha256", cwd=d)
    sign = ["-signkey", f"{name}.key"] if by == name else ["-CA", f"{by}.pem", "-CAkey", f"{by}.key", "-set_serial", str(random.getrandbits(60))]
    ssl("x509", "-req", "-in", f"{name}.csr", *sign, md, *days, "-extfile", f"{name}.ext", "-out", f"{name}.pem", cwd=d)


def fetch(port, name, roots, now=NOW, more=()):
    r = subprocess.run([BIN, str(port), name, roots, str(now), *more], capture_output=True, timeout=40)
    assert b"Sanitizer" not in r.stderr and b"runtime error" not in r.stderr, r.stderr.decode()
    assert r.returncode >= 0, f"it crashed: {r.returncode}"
    return r.returncode, r.stdout


class Server:
    def __init__(self, d, leaf, chain=(), extra=(), version="-tls1_3"):
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            self.port = s.getsockname()[1]
        with open(f"{d}/{leaf}.chain{self.port}", "w") as f:
            f.write("".join(open(f"{d}/{c}.pem").read() for c in chain))
        more = ["-cert_chain", f"{leaf}.chain{self.port}"] if chain else []
        self.p = subprocess.Popen([SSL, "s_server", "-accept", str(self.port), "-cert", f"{leaf}.pem", "-key", f"{leaf}.key", *more,
                                   *[version][:bool(version)], "-HTTP", *extra], cwd=d, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(100):
            with socket.socket() as s:
                if not s.connect_ex(("127.0.0.1", self.port)):
                    return
            time.sleep(0.05)
        raise RuntimeError("openssl did not start")

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.p.kill()
        self.p.wait()


def damaged(port, at, bit):
    """A way to the server that turns one bit around in what the server says. The list is empty when it said less."""
    s = socket.create_server(("127.0.0.1", 0))
    hit = []

    def run():
        a, _ = s.accept()
        b = socket.create_connection(("127.0.0.1", port))

        def up():
            try:
                while (x := a.recv(4096)):
                    b.sendall(x)
            except OSError:
                pass
        threading.Thread(target=up, daemon=True).start()
        n = 0
        try:
            while (x := bytearray(b.recv(4096))):
                if n <= at < n + len(x):
                    x[at - n] ^= 1 << bit
                    hit.append(at)
                n += len(x)
                a.sendall(x)
        except OSError:
            pass
        for c in (a, b, s):
            c.close()
    threading.Thread(target=run, daemon=True).start()
    return s.getsockname()[1], hit


def pretender(port):
    """A way to the server that says for the client that it knows no TLS 1.3. Counts what the client says afterwards."""
    s = socket.create_server(("127.0.0.1", 0))
    after = []

    def run():
        a, _ = s.accept()
        b = socket.create_connection(("127.0.0.1", port))
        first = a.recv(4096)
        assert first.count(bytes.fromhex("002b00050403040303")) == 1
        b.sendall(first.replace(bytes.fromhex("002b00050403040303"), bytes.fromhex("002b00050403030303")))
        a.sendall(b.recv(4096))
        a.settimeout(5)
        after.append(a.recv(4096))
        for c in (a, b, s):
            c.close()
    t = threading.Thread(target=run, daemon=True)
    t.start()
    return s.getsockname()[1], after, t


def main():
    assert not subprocess.run([BIN]).returncode, "a published value is wrong"
    text = bytes(i % 256 for i in range(300))
    want = b"".join(hashlib.new(f"sha{bits}", text[:n]).digest() for n in range(301) for bits in (256, 384, 512))
    assert subprocess.run([BIN, "hashes"], capture_output=True).stdout == want, "a hash is wrong"
    if not SSL:
        print("tls: only the published values, there is no openssl here")
        return
    with tempfile.TemporaryDirectory() as d, ThreadPoolExecutor(6) as pool:
        data = random.randbytes(1500000)
        with open(f"{d}/file", "wb") as f:
            f.write(data)
        make(d, "root", "secp384r1", "root", CA, md="-sha384")
        make(d, "other", "prime256v1", "other", CA)
        jobs = [("mid", "rsa:2048", "root", CA), ("mid2", "prime256v1", "root", CA), ("narrow", "prime256v1", "root", CA.replace("TRUE", "TRUE,pathlen:0")),
                ("limited", "prime256v1", "root", CA + "nameConstraints=permitted;DNS:sense.test\n"),
                ("noca", "prime256v1", "root", "basicConstraints=CA:FALSE\n"), ("nosign", "prime256v1", "root", CA.replace("keyCertSign", "digitalSignature"))]
        list(pool.map(lambda j: make(d, *j), jobs))
        make(d, "below", "prime256v1", "narrow", CA)
        old = ("-days", "1")
        jobs = [("ec", "prime256v1", "mid", LEAF), ("ec384", "secp384r1", "mid2", LEAF), ("rsa", "rsa:3072", "mid", LEAF, ("-days", "30"), "-sha512"),
                ("short", "prime256v1", "mid2", LEAF, old), ("nonames", "prime256v1", "mid2", LEAF.split("subjectAlt")[0]),
                ("client", "prime256v1", "mid2", LEAF.replace("serverAuth", "clientAuth")), ("stranger", "prime256v1", "other", LEAF),
                ("byleaf", "prime256v1", "noca", LEAF), ("bynosign", "prime256v1", "nosign", LEAF), ("deep", "prime256v1", "below", LEAF),
                ("bylimited", "prime256v1", "limited", LEAF), ("odd", "prime256v1", "mid2", LEAF + "1.2.3.4=critical,ASN1:NULL\n"),
                ("self", "prime256v1", "self", LEAF)]
        list(pool.map(lambda j: make(d, *j), jobs))
        roots = f"{d}/roots.bin"
        with open(roots, "wb") as f:
            f.write(pack(from_pem(open(f"{d}/root.pem").read()), NOW)[0])
        # The same certificate with one bit of its signature turned.
        for leaf, name in (("ec384", "forged"), ("ec", "forged2")):
            der = bytearray(from_pem(open(f"{d}/{leaf}.pem").read())[0])
            der[-9] ^= 4
            with open(f"{d}/x.der", "wb") as f:
                f.write(der)
            ssl("x509", "-inform", "DER", "-in", "x.der", "-out", f"{name}.pem", cwd=d)
            shutil.copy(f"{d}/{leaf}.key", f"{d}/{name}.key")

        good = [("ec", ["mid"], ["-ciphersuites", "TLS_CHACHA20_POLY1305_SHA256"]), ("ec384", ["mid2"], ["-ciphersuites", "TLS_AES_128_GCM_SHA256"]),
                ("rsa", ["mid", "other"], []), ("ec", ["other", "mid2", "mid"], ["-verify", "1"]), ("ec", ["mid"], ["-groups", "P-256"])]
        # TLS 1.2: each cipher, both groups, each kind of signature, with and without the bound key, and one that asks who we are.
        for leaf, chain, cipher, *more in (
                ("ec", ["mid"], "ECDHE-ECDSA-AES128-GCM-SHA256"), ("rsa", ["mid"], "ECDHE-RSA-AES128-GCM-SHA256", "-groups", "P-256"),
                ("ec", ["mid"], "ECDHE-ECDSA-AES256-GCM-SHA384", "-groups", "P-256"), ("rsa", ["mid"], "ECDHE-RSA-AES256-GCM-SHA384", "-verify", "1"),
                ("ec", ["other", "mid"], "ECDHE-ECDSA-CHACHA20-POLY1305", "-verify", "1"), ("rsa", ["mid"], "ECDHE-RSA-CHACHA20-POLY1305", "-groups", "P-256"),
                ("rsa", ["mid"], "ECDHE-RSA-AES256-GCM-SHA384", "-sigalgs", "RSA+SHA256"), ("rsa", ["mid"], "ECDHE-RSA-CHACHA20-POLY1305", "-sigalgs", "RSA+SHA512"),
                ("ec", ["mid"], "ECDHE-ECDSA-AES128-GCM-SHA256", "-sigalgs", "ECDSA+SHA384"),
                ("rsa", ["mid"], "ECDHE-RSA-AES128-GCM-SHA256", "-no_ems"), ("ec", ["mid"], "ECDHE-ECDSA-AES256-GCM-SHA384", "-no_ems")):
            good.append((leaf, chain, ["-cipher", cipher, *more], "-tls1_2"))

        def works(g):
            with Server(d, *g) as s:
                code, got = fetch(s.port, "sense.test", roots)
                assert not code and got.endswith(data), f"{g}: {code}, {len(got)} bytes"
                assert fetch(s.port, "a.WILD.test", roots)[0] == 0, "the star"
                # On a processor without AES. A server that speaks nothing else is refused, and not trusted with less.
                code, got = fetch(s.port, "sense.test", roots, more=("GET /file HTTP/1.0\r\n\r\n", "plain"))
                only_aes = any("AES" in x for x in g[2])
                assert bool(code) == only_aes and got.endswith(data) != only_aes, f"{g} without AES: {code}, {len(got)} bytes"
                for name in ("wild.test", "a.b.wild.test", "sense.tes", "sense.testx", "xsense.test", "ec"):
                    assert fetch(s.port, name, roots)[0] == E_CERT, f"{g}: it took {name}"
                assert fetch(s.port, "sense.test", roots, NOW - 86400 * 3)[0] == E_CERT, "not valid yet"
                assert fetch(s.port, "sense.test", roots, NOW + 86400 * 40)[0] == E_CERT, "too old"
        list(pool.map(works, good))

        def refused(b):
            with Server(d, b[0], b[1], (), b[2]) as s:
                code, got = fetch(s.port, "sense.test", roots, NOW + (86400 * 2 if b[0] == "short" else 0))
                assert code == E_CERT and not got, f"{b[0]} was not refused: {code}"
        bad = [("short", ["mid2"]), ("nonames", ["mid2"]), ("client", ["mid2"]), ("stranger", ["other"]), ("byleaf", ["noca"]), ("bynosign", ["nosign"]),
               ("deep", ["below", "narrow"]), ("bylimited", ["limited"]), ("odd", ["mid2"]), ("self", []), ("forged2", ["mid"]), ("ec", [])]
        list(pool.map(refused, [(*b, v) for b in bad for v in ("-tls1_3", "-tls1_2")] + [("forged", ["mid2"], "-tls1_3")]))

        # What is weak in the old versions is not even offered.
        def weak(w):
            with Server(d, "rsa", ["mid"], w[1:], w[0]) as s:
                code, got = fetch(s.port, "sense.test", roots)
                assert code == E_TLS and not got, f"{w} was not refused: {code}"
        weaks = [("-tls1_2", "-cipher", "AES128-GCM-SHA256"), ("-tls1_2", "-cipher", "ECDHE-RSA-AES128-SHA256"), ("-tls1_2", "-cipher", "DHE-RSA-AES128-GCM-SHA256"),
                 ("-tls1_2", "-groups", "P-384"), ("-tls1_1", "-cipher", "ALL:@SECLEVEL=0")]
        list(pool.map(weak, weaks))
        # A server that knows both gives the new one. Who takes that away on the way is found out at the first answer.
        with Server(d, "ec", ["mid"], (), "") as s:
            assert fetch(s.port, "sense.test", roots)[1].endswith(data)
            port, after, thread = pretender(s.port)
            code, got = fetch(port, "sense.test", roots)
            thread.join(10)
            assert code == E_TLS and not got and after == [bytes.fromhex("1503030002022f")], (code, after)

        with open(f"{d}/file", "wb") as f:
            f.write(data[:3000])
        with Server(d, "ec", ["mid"]) as s, Server(d, "ec", ["mid"], (), "-tls1_2") as old:
            # The answers of the server are about 2 KB, then the file comes.
            def turn(i):
                port, hit = damaged((old if i % 2 else s).port, i * 53 % 4500, i % 8)
                code, got = fetch(port, "sense.test", roots)
                assert code or not hit, f"byte {i * 53 % 4500} was changed, and nobody saw it"
                return bool(hit)
            hits = sum(pool.map(turn, range(170)))
            assert hits > 160, hits
    print(f"tls: ok, with {SSL}: {len(good)} good servers, {2 * len(bad) + 1 + len(weaks)} bad ones, a hidden version, {hits} damaged answers")


main()
