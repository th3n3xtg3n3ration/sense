#!/usr/bin/env python3
# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Turns a checkpoint of the Anka language model into assets/anka.bin.

    python3 tools/anka.py CHECKPOINT_FOLDER TOKENIZER.model [OUT]

It needs PyTorch and sentencepiece, and only reads the two inputs. The format:
twelve 32-bit numbers, the cosine and sine of one step of each rotation, the
pieces of the tokenizer, then the weights. A matrix is one scale for each row
and then its rows as 8-bit numbers. Every part begins at a multiple of 16.
"""
import math
import re
import struct
import sys

import sentencepiece
import torch

folder, tokenizer = sys.argv[1:3]
out = sys.argv[3] if len(sys.argv) > 3 else "assets/anka.bin"
conf = dict(re.findall(r"^(\w+): (\S+)$", open(folder + "/config.yaml").read(), re.M))
weights = torch.load(folder + "/model.pt", map_location="cpu", weights_only=True)
sp = sentencepiece.SentencePieceProcessor(model_file=tokenizer)
vocab, dim, layers, heads, kv, ffn = (int(conf[k]) for k in (
    "vocab_size", "hidden_dim", "num_layers", "num_heads", "num_kv_heads", "intermediate_dim"))
assert sp.get_piece_size() == vocab and conf["tie_word_embeddings"] == "true"

data = bytearray()


def part(b):
    data.extend(b)
    data.extend(bytes(-len(data) % 16))


def floats(t):
    part(struct.pack(f"<{t.numel()}f", *t.flatten().tolist()))


def matrix(name, rows, cols):
    w = weights.pop(name).float()
    assert tuple(w.shape) == (rows, cols), name
    scale = (w.abs().amax(1) / 127).clamp(min=1e-12)
    floats(scale)
    part((w / scale[:, None]).round().clamp(-127, 127).to(torch.int8).numpy().tobytes())


def special(name):
    i = sp.piece_to_id(f"<|{name}|>")
    assert i != sp.unk_id(), name
    return i


part(struct.pack("<4s7If3I", b"ANK1", vocab, dim, layers, heads, kv, ffn, sp.piece_to_id("<0x00>"),
                 float(conf["norm_eps"]), sp.bos_id(), 0, 0) +
     struct.pack("<6I", special("anka"), special("user"), special("/user"), special("assistant"),
                 special("/assistant"), special("/anka")))
half = dim // heads // 2
steps = [float(conf["rope_theta"]) ** (-i / half) for i in range(half)]
part(struct.pack(f"<{half * 2}d", *map(math.cos, steps), *map(math.sin, steps)))
# Pieces that are not text (control marks and bytes) are left empty.
pieces = [b"" if sp.is_control(i) or sp.is_unknown(i) or sp.is_byte(i) or sp.id_to_piece(i).startswith("<|")
          else sp.id_to_piece(i).replace("\u2581", " ").encode() for i in range(vocab)]
at = [0]
for p in pieces:
    at.append(at[-1] + len(p))
part(struct.pack(f"<{vocab + 1}I", *at))
part(b"".join(pieces))
matrix("token_embedding.embedding.weight", vocab, dim)
weights.pop("lm_head.weight", None)
head = dim // heads
for n in range(layers):
    p = f"layers.{n}."
    floats(weights.pop(p + "attention_norm.weight"))
    matrix(p + "attention.q_proj.weight", dim, dim)
    matrix(p + "attention.k_proj.weight", kv * head, dim)
    matrix(p + "attention.v_proj.weight", kv * head, dim)
    matrix(p + "attention.o_proj.weight", dim, dim)
    floats(weights.pop(p + "ffn_norm.weight"))
    matrix(p + "feed_forward.w_gate.weight", ffn, dim)
    matrix(p + "feed_forward.w_up.weight", ffn, dim)
    matrix(p + "feed_forward.w_down.weight", dim, ffn)
floats(weights.pop("norm.weight"))
assert not weights, list(weights)
open(out, "wb").write(data)
print(f"{out}: {len(data) / 1e6:.1f} MB")
