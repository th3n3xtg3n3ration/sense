# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Makes a model of 1 MB in the same format as the real one, with weights that are
set by hand. It always says the same: a small app with a mistake in it. Once it
has read the word "error", the app runs, but a shape covers its text. And once it has
read "covered", everything is right. So the whole way from
a wish to an app can be tried in seconds."""
import struct

DIM, FFN = 256, 256
MARKS, HEARD = (250, 251), (252, 253)  # The places of the two words, and of having heard them.
SIGNS = ["<pad>", "<eos>", "<bos>", "<start_of_turn>", "<end_of_turn>"]
HEAD = ["```javascript\n", 'app("Lucky", 300, 200)\n', "function draw() {\n", '  clear("#30a46c")\n']
SEVEN = '  text("7", 150, 80, 40, "white", "center")\n'
WRONG, UGLY, RIGHT = ([*HEAD, *body, "}\n", "```"] for body in (["  nope()\n"], [SEVEN, "  rect(100, 60, 100, 100)\n"], [SEVEN]))


def q6(rows):
    """Rows of {place: weight}, each weight a whole number from -31 to 31."""
    out = bytearray()
    for r in rows:
        v = [32 + r.get(i, 0) for i in range(256)]
        lo, hi = bytearray(128), bytearray(64)
        for i, x in enumerate(v):
            half, k = i // 128, i % 128
            lo[half * 64 + k % 64] |= (x & 15) << (4 if k >= 64 else 0)
            hi[half * 32 + k % 32] |= (x >> 4) << (k // 32 * 2)
        out += lo + hi + bytes([1] * 16) + struct.pack("<e", 1.0)
    return bytes(out)


def q4(rows):
    """The same with weights from 0 to 15."""
    out = bytearray()
    for r in rows:
        q = bytearray(128)
        for i, x in r.items():
            q[i // 64 * 32 + i % 32] |= x << (4 if i % 64 >= 32 else 0)
        # The scales are all 1, and the lowest numbers 0.
        out += struct.pack("<ee", 1.0, 0.0) + bytes([1] * 4 + [0] * 4 + [1] * 4) + q
    return bytes(out)


def text(s):
    b = s.encode()
    return struct.pack("<Q", len(b)) + b


def make(path):
    tokens = [(s, 3) for s in SIGNS] + [(f"<0x{i:02X}>", 6) for i in range(256)]
    tokens += [(s, 1) for s in ("er", "err", "erro", "error", "co", "cov", "cove", "cover", "covere", "covered")]
    embed = [{} for _ in tokens]
    embed[-7], embed[-1] = {MARKS[0]: 1}, {MARKS[1]: 1}
    # Pairs of letters, so that a text takes about half as many tokens as it has letters.
    letters = "abcdefghijklmnopqrstuvwxyz"
    tokens += [(a + b, 1) for a in "\u2581" + letters for b in letters if a + b not in ("er", "co")]
    embed += [{} for _ in tokens[len(embed):]]
    places = 0
    down = [{} for _ in range(DIM)]

    def add(s):
        nonlocal places
        places += 1
        tokens.append((s, 1))
        embed.append({places: 1})  # A place of its own for each.
        return places

    begin = add("\n")
    last = {}
    for script, strength in ((WRONG, 1), (UGLY, 3), (RIGHT, 9)):
        before = begin if script is WRONG else HEARD[script is RIGHT]
        for s in script:
            place = add(s)
            down[place][before] = strength
            before, strength = place, 31
        last[place] = 31
    end = 200  # The end of the answer has a place too.
    embed[SIGNS.index("<end_of_turn>")] = {end: 1}
    down[end] = last

    each = [{i: 1} for i in range(FFN)]
    none = [{} for _ in range(256)]
    ones = struct.pack("<f", 1.0)
    tensors = [("token_embd.weight", (DIM, len(tokens)), 14, q6(embed)), ("output_norm.weight", (DIM,), 0, ones * DIM)]
    for name, size, kind, data in (
            ("attn_norm", (DIM,), 0, ones * DIM), ("post_attention_norm", (DIM,), 0, ones * DIM), ("ffn_norm", (DIM,), 0, ones * DIM),
            ("post_ffw_norm", (DIM,), 0, struct.pack("<f", 30.0) * DIM), ("attn_q_norm", (64,), 0, ones * 64), ("attn_k_norm", (64,), 0, ones * 64),
            ("attn_q", (DIM, 256), 12, q4(none)), ("attn_k", (DIM, 64), 12, q4(none[:64])), ("attn_v", (DIM, 64), 12, q4([{MARKS[0]: 15}, {MARKS[1]: 15}, *none[:62]])),
            ("attn_output", (256, DIM), 12, q4([{HEARD.index(i): 15} if i in HEARD else {} for i in range(DIM)])),
            ("ffn_gate", (DIM, FFN), 12, q4(each)), ("ffn_up", (DIM, FFN), 12, q4(each)), ("ffn_down", (FFN, DIM), 14, q6(down))):
        tensors.append((f"blk.0.{name}.weight", size, kind, data))

    keys = [("general.architecture", 8, text("gemma3")), ("general.name", 8, text("Tiny"))]
    for k, v in (("embedding_length", DIM), ("block_count", 1), ("attention.head_count", 4), ("attention.head_count_kv", 1),
                 ("attention.key_length", 64), ("feed_forward_length", FFN), ("attention.sliding_window", 100000)):
        keys.append(("gemma3." + k, 4, struct.pack("<I", v)))
    keys.append(("tokenizer.ggml.tokens", 9, struct.pack("<IQ", 8, len(tokens)) + b"".join(text(s) for s, _ in tokens)))
    keys.append(("tokenizer.ggml.token_type", 9, struct.pack("<IQ", 5, len(tokens)) + b"".join(struct.pack("<i", k) for _, k in tokens)))
    out = bytearray(b"GGUF" + struct.pack("<IQQ", 3, len(tensors), len(keys)))
    for k, kind, data in keys:
        out += text(k) + struct.pack("<I", kind) + data
    at = 0
    for name, size, kind, data in tensors:
        out += text(name) + struct.pack("<I", len(size)) + b"".join(struct.pack("<Q", n) for n in size) + struct.pack("<IQ", kind, at)
        at += (len(data) + 31) // 32 * 32
    out += bytes(-len(out) % 32)
    for *_, data in tensors:
        out += data + bytes(-len(data) % 32)
    with open(path, "wb") as f:
        f.write(out)


if __name__ == "__main__":
    import sys
    make(sys.argv[1])
