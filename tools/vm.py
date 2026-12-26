# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Starts Sense in QEMU, and drives it for the tests."""
import atexit
import codecs
import json
import os
import platform
import re
import signal
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W, H = 1280, 800


def find_model():
    """The file of the language model, or None. It is the one that SENSE_MODEL names,
    or the Gemma 3 4B that Ollama has on this computer. Sense downloads nothing."""
    path = os.environ.get("SENSE_MODEL")
    if path is not None:
        return path or None
    home = os.environ.get("OLLAMA_MODELS", os.path.expanduser("~/.ollama/models"))
    for tag in ("4b", "latest", "4b-it-q4_K_M"):
        try:
            with open(f"{home}/manifests/registry.ollama.ai/library/gemma3/{tag}") as f:
                layers = json.load(f)["layers"]
        except OSError:
            continue
        for x in layers:
            path = f"{home}/blobs/" + x["digest"].replace(":", "-")
            if x["mediaType"].endswith(".model") and os.path.exists(path):
                return path
    return None


def model_memory(path):
    """The machine sees the file as memory that starts at its second gigabyte. The
    size of memory is a round number, so it gets a copy of its own. On a Mac the
    copy takes no space, and the model itself is never touched."""
    size = (os.path.getsize(path) + (2 << 20) - 1) >> 21 << 21
    mine = f"{ROOT}/build/model-{os.path.basename(path)[-16:]}" if size > 1 << 30 else path + ".ram"
    if not os.path.exists(mine) or os.path.getsize(mine) != size:
        part = f"{mine}.{os.getpid()}"
        subprocess.run(["cp", "-c" if platform.system() == "Darwin" else "--reflink=auto", path, part], check=True)
        os.chmod(part, 0o600)
        os.truncate(part, size)
        os.replace(part, mine)
    return ["-m", str((1 << 10) + (size >> 20)), "-object", "memory-backend-ram,id=ram,size=1G",
            "-object", f"memory-backend-file,id=model,size={size},mem-path={mine},share=off,readonly=off",
            "-numa", "node,memdev=ram", "-numa", "node,memdev=model"]


def cable(home):
    """The way out, or the home network (cable.py): its path, and the last number of the address."""
    if not home:
        return ["-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n"]
    return ["-netdev", f"stream,id=n,server=off,addr.type=unix,addr.path={home[0]}", "-device", f"virtio-net-device,netdev=n,mac=52:54:00:12:34:{home[1]:02x}"]


def sound(way):
    """A sound card, of which nothing is heard unless `way` says how. Only a way out: a microphone would make a Mac ask."""
    return ["-audiodev", (way or "none") + ",id=a", "-device", "virtio-sound-device,audiodev=a,streams=1"]


def command(disk, extra, cpus=None, model=None, pi=False, usb=None, home=None, way=None):
    if pi:  # A Raspberry Pi 4. QEMU plays its processor too, so it is slow.
        return ["qemu-system-aarch64", "-M", "raspi4b", "-kernel", f"{ROOT}/build/kernel8.img", "-drive", f"file={disk},format=raw,if=sd", *extra]
    mac = platform.system() == "Darwin" and platform.machine() == "arm64"
    kvm = os.access("/dev/kvm", os.W_OK) and platform.machine() == "aarch64"
    fast = ["-accel", "hvf", "-cpu", "host"] if mac else ["-accel", "kvm", "-cpu", "host"] if kvm else ["-cpu", "max"]
    if usb is None:
        hands = ["-device", "virtio-keyboard-device", "-device", "virtio-tablet-device"]
    else:  # The same as things that are plugged in. The list says what, and where.
        hands = ["-device", "qemu-xhci,id=usb"]
        for x in usb:
            hands += ["-device", x]
    return ["qemu-system-aarch64", "-M", "virt,gic-version=2" + ("" if usb is None else ",highmem-ecam=off"), *fast,
            *(model_memory(model) if model else ["-m", "512"]),
            "-smp", str(cpus or max(1, min(6 if model else 4, (os.cpu_count() or 1) - 1))),
            "-kernel", f"{ROOT}/build/sense.elf", "-global", "virtio-mmio.force-legacy=false",
            "-drive", f"file={disk},format=raw,if=none,id=d", "-device", "virtio-blk-device,drive=d",
            "-device", "ramfb", *hands,
            *cable(home), *sound(way), "-device", "virtio-rng-device", *extra]


def make_disk(path, mb=128):
    with open(path, "xb") as f:
        f.truncate(mb << 20)


_machines = []


def _stop_all(*_):
    for m in _machines:
        if m.proc.poll() is None:
            m.proc.kill()


def _ended(number, _frame):
    # A test that is ended from outside must not leave its emulator running.
    _stop_all()
    sys.exit(128 + number)


atexit.register(_stop_all)
for _signal in (signal.SIGTERM, signal.SIGALRM, signal.SIGHUP):
    signal.signal(_signal, _ended)


class VM:
    """A machine without a window. The shell answers on its serial port."""

    def __init__(self, disk, cpus=None, model=None, pi=False, usb=None, home=None, way=None):
        self.dir = tempfile.mkdtemp(prefix="sense-")
        self.log, self.rest = "", ""
        self.decoder = codecs.getincrementaldecoder("utf-8")("replace")
        self.proc = subprocess.Popen(command(disk, [
            "-display", "none", "-serial", f"unix:{self.dir}/s,server,wait=on",
            "-qmp", f"unix:{self.dir}/q,server,wait=off"], cpus, model, pi, usb, home, way), stderr=subprocess.PIPE)
        _machines.append(self)
        self.serial = self._connect("s")
        self.qmp = self._connect("q").makefile("rw")
        self.qmp.readline()
        self.ask("qmp_capabilities")

    def _connect(self, name):
        for _ in range(200):
            try:
                s = socket.socket(socket.AF_UNIX)
                s.connect(f"{self.dir}/{name}")
                return s
            except OSError:
                if self.proc.poll() is not None:
                    raise RuntimeError(self.proc.stderr.read().decode())
                time.sleep(0.05)
        raise TimeoutError(name)

    def ask(self, what, **args):
        self.qmp.write(json.dumps({"execute": what, "arguments": args}) + "\n")
        self.qmp.flush()
        while True:
            r = json.loads(self.qmp.readline())
            if "error" in r:
                raise RuntimeError(r["error"])
            if "return" in r:
                return r["return"]

    def wait(self, pattern, seconds=10):
        """Reads the serial port until the pattern shows up. Returns the text up to
        its end, and keeps the rest for the next call."""
        end = time.time() + seconds * self.slow()
        while True:
            text = re.sub(r"\x1b\[[0-9;]*[A-Za-z]|\r", "", self.rest)
            m = re.search(pattern, text)
            if m:
                self.rest = text[m.end():]
                self.log += text[:m.end()]
                return text[:m.end()]
            self.serial.settimeout(max(0.05, end - time.time()))
            try:
                b = self.serial.recv(4096)
            except socket.timeout:
                b = b""
            if not b:
                raise TimeoutError(f"{pattern!r} did not come. The last output:\n{(self.log + text)[-1500:]}")
            self.rest += self.decoder.decode(b)

    def run(self, line, seconds=10):
        self.serial.sendall(line.encode() + b"\r")
        self.wait(re.escape(line[-20:]) + r"\n", seconds)
        said = ""
        while True:  # A line such as "fetch URL > FILE" looks like the prompt when it has come only in part.
            said += self.wait(r"/\S* > $", seconds)
            if re.search(r"(^|\n)/\S* > $", said):  # A whole prompt. What comes now is of a program behind it.
                return re.sub(r"/\S* > $", "", said)
            self.serial.settimeout(0.03)
            try:
                self.rest += self.decoder.decode(self.serial.recv(4096))
            except socket.timeout:
                return re.sub(r"/\S* > $", "", said)

    @staticmethod
    def slow():
        """How much longer things take now, from 1 to 3: other programs may want more processors than there are."""
        return min(max(os.getloadavg()[0] / (os.cpu_count() or 1), 1), 3)

    def wait_ms(self, ms):
        # The short ones are a part of a gesture, and the long ones wait for a clock.
        time.sleep(ms / 1000 * (self.slow() if 300 <= ms <= 3000 else 1))

    def events(self, *ev):
        self.ask("input-send-event", events=list(ev))

    def move(self, x, y):
        self.events(*({"type": "abs", "data": {"axis": a, "value": (v * 32768 + n - 1) // n}}
                      for a, v, n in (("x", x, W), ("y", y, H))))
        time.sleep(0.03)

    def button(self, down, which="left"):
        self.events({"type": "btn", "data": {"down": down, "button": which}})
        time.sleep(0.03)

    def click(self, x, y, which="left"):
        self.move(x, y)
        self.button(True, which)
        self.button(False, which)

    def keys(self, *names):
        for down in (True, False):
            for n in names if down else reversed(names):
                self.events({"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": n}}})
        time.sleep(0.02)

    def screenshot(self, path):
        time.sleep(0.3)
        self.ask("screendump", filename=path, format="png")

    def stop(self):
        self.proc.kill()
        self.proc.wait()
