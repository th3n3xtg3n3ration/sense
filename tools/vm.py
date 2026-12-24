"""Starts Sezgi in QEMU, and drives it for the tests."""
import codecs
import json
import os
import platform
import re
import socket
import subprocess
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W, H = 1280, 800


def command(disk, extra, cpus=None):
    mac = platform.system() == "Darwin" and platform.machine() == "arm64"
    kvm = os.access("/dev/kvm", os.W_OK) and platform.machine() == "aarch64"
    fast = ["-accel", "hvf", "-cpu", "host"] if mac else ["-accel", "kvm", "-cpu", "host"] if kvm else ["-cpu", "max"]
    return ["qemu-system-aarch64", "-M", "virt,gic-version=2", *fast, "-m", "512",
            "-smp", str(cpus or min(4, os.cpu_count() or 1)),
            "-kernel", f"{ROOT}/build/sezgi.elf", "-global", "virtio-mmio.force-legacy=false",
            "-drive", f"file={disk},format=raw,if=none,id=d", "-device", "virtio-blk-device,drive=d",
            "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device",
            "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n", "-device", "virtio-rng-device", *extra]


def make_disk(path, mb=128):
    with open(path, "xb") as f:
        f.truncate(mb << 20)


class VM:
    """A machine without a window. The shell answers on its serial port."""

    def __init__(self, disk, cpus=None):
        self.dir = tempfile.mkdtemp(prefix="sezgi-")
        self.log, self.rest = "", ""
        self.decoder = codecs.getincrementaldecoder("utf-8")("replace")
        self.proc = subprocess.Popen(command(disk, [
            "-display", "none", "-serial", f"unix:{self.dir}/s,server,wait=on",
            "-qmp", f"unix:{self.dir}/q,server,wait=off"], cpus), stderr=subprocess.PIPE)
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
        end = time.time() + seconds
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
        return re.sub(r"/\S* > $", "", self.wait(r"/\S* > $", seconds))

    @staticmethod
    def wait_ms(ms):
        time.sleep(ms / 1000)

    def events(self, *ev):
        self.ask("input-send-event", events=list(ev))

    def move(self, x, y):
        self.events(*({"type": "abs", "data": {"axis": a, "value": (v * 32768 + n - 1) // n}}
                      for a, v, n in (("x", x, W), ("y", y, H))))
        time.sleep(0.03)

    def button(self, down):
        self.events({"type": "btn", "data": {"down": down, "button": "left"}})
        time.sleep(0.03)

    def click(self, x, y):
        self.move(x, y)
        self.button(True)
        self.button(False)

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
