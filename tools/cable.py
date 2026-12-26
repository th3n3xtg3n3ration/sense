# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""A home network for machines in QEMU: it gives each an address, and carries what they send to each other."""
import os
import socket
import struct
import tempfile
import threading

NET = bytes([192, 168, 1, 0])
ROUTER = NET[:3] + b"\1"


def _sum(b):
    s = sum(struct.unpack(f">{len(b) // 2}H", b))
    while s >> 16:
        s = (s & 0xFFFF) + (s >> 16)
    return ~s & 0xFFFF


class Cable:
    def __init__(self):
        self.path = os.path.join(tempfile.mkdtemp(prefix="sense-"), "cable")
        self.ends, self.lock = [], threading.Lock()
        self.seen = bytearray()  # All that went over the cable, for the tests.
        self.server = socket.socket(socket.AF_UNIX)
        self.server.bind(self.path)
        self.server.listen()
        threading.Thread(target=self._accept, daemon=True).start()

    def _accept(self):
        while True:
            end, _ = self.server.accept()
            with self.lock:
                self.ends.append(end)
            threading.Thread(target=self._carry, args=(end,), daemon=True).start()

    def _carry(self, end):
        f = end.makefile("rb")
        while len(head := f.read(4)) == 4:
            frame = f.read(struct.unpack(">I", head)[0])
            self.seen += frame
            answer = self._dhcp(frame)
            with self.lock:
                for x in [end] if answer else [x for x in self.ends if x is not end]:
                    try:
                        x.sendall(struct.pack(">I", len(answer or frame)) + (answer or frame))
                    except OSError:
                        pass
        with self.lock:
            self.ends.remove(end)

    def _dhcp(self, f):
        """The answer of the router to a machine that asks for an address."""
        if len(f) < 285 or f[12:14] != b"\x08\x00" or f[23] != 17 or f[36:38] != b"\x00\x43":
            return None
        ask, ip = f[42:], NET[:3] + bytes([f[11]])  # The last byte of the number of the card.
        kind = 2 if ask[242] == 1 else 5
        o = bytearray(ask[:236])
        o[0], o[16:20] = 2, ip
        o += b"\x63\x82\x53\x63" + bytes([53, 1, kind, 1, 4, 255, 255, 255, 0, 3, 4]) + ROUTER + b"\x33\4\0\1\0\0\x36\4" + ROUTER + b"\6\4" + ROUTER + b"\xff"
        udp = struct.pack(">HHHH", 67, 68, len(o) + 8, 0) + o
        head = bytearray(struct.pack(">BBHHHBBH4s4s", 0x45, 0, 20 + len(udp), 0, 0, 64, 17, 0, ROUTER, b"\xff" * 4))
        head[10:12] = struct.pack(">H", _sum(bytes(head)))
        return f[6:12] + b"\x52\x54\0\0\0\1\x08\0" + bytes(head) + udp
