#!/usr/bin/env python3
# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Films Sense for the README: plays a scene on a real machine and records its screen.

    python3 tools/film.py OUT_DIR SCENE...

Everything in the films happened on that machine. Only waiting is made shorter, and the
films say by how much. Needs ffmpeg, numpy and Pillow, and for the scenes with the assistant a language model.
"""
import os
import subprocess
import sys
import tempfile
import time

import numpy

from vm import H, VM, W, find_model, make_disk

FPS = 12
KEYS = {" ": ["spc"], ".": ["dot"], ",": ["comma"], "-": ["minus"], "/": ["slash"], "?": ["shift", "slash"], ":": ["shift", "semicolon"], "'": ["apostrophe"],
        "+": ["shift", "equal"], "*": ["shift", "8"], "(": ["shift", "9"], ")": ["shift", "0"], "=": ["equal"], "\n": ["ret"], "%": ["shift", "5"]}


class Film(VM):
    """A machine whose screen is recorded while it is used."""

    def __init__(self, disk, out, model=None, cpus=None):
        super().__init__(disk, cpus, model)
        self.out, self.film, self.at = out, None, (640, 400)
        self.shot = os.path.join(self.dir, "f.ppm")

    def begin(self, name):
        self.film = subprocess.Popen(
            ["ffmpeg", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(FPS), "-i", "-",
             "-c:v", "libx264", "-preset", "ultrafast", "-crf", "10", "-pix_fmt", "yuv444p", os.path.join(self.out, name + ".mp4")], stdin=subprocess.PIPE)
        self.start, self.count, self.speed = time.monotonic(), 0, 1
        self.last = None

    def end(self):
        self.film.stdin.close()
        self.film.wait()
        self.film = None

    def fast(self, times):
        """From now on time runs this many times faster in the film."""
        self.see()
        self.start, self.count, self.speed = time.monotonic(), 0, times

    def see(self):
        """Takes a picture, once for each frame that has gone by."""
        due = int((time.monotonic() - self.start) * FPS / self.speed) - self.count
        if self.film and due > 0:
            if self.last and due > 1:
                self.film.stdin.write(self.last * (due - 1))
            self.ask("screendump", filename=self.shot)
            p = numpy.fromfile(self.shot, numpy.uint8)[-4 * W * H * 3:].reshape(2 * H, 2 * W, 3).astype(numpy.uint16)
            p = p[::2] + p[1::2]
            self.last = ((p[:, ::2] + p[:, 1::2] + 2) >> 2).astype(numpy.uint8).tobytes()
            self.film.stdin.write(self.last)
            self.count += due

    def rest_for(self, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.see()
            time.sleep(0.004)

    def glide(self, x, y, seconds=.6):
        """Moves the pointer as a hand does."""
        x0, y0 = self.at
        start = time.monotonic()
        while (k := min(1, (time.monotonic() - start) / seconds)) < 1:
            s = k * k * (3 - 2 * k)
            self.move(round(x0 + (x - x0) * s), round(y0 + (y - y0) * s))
            self.see()
        self.move(x, y)
        self.at = (x, y)
        self.rest_for(.15)

    def press(self, x, y, seconds=.6, which="left"):
        self.glide(x, y, seconds)
        self.click(x, y, which)
        self.rest_for(.3)

    def type(self, text, pause=.055):
        for c in text:
            self.keys(*(KEYS.get(c) or (["shift", c.lower()] if c.isupper() else [c])))
            self.rest_for(pause)

    def until(self, what, seconds=300):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if what():
                return True
            self.rest_for(.5)
        return False


def start(out, model=None, theme=1, cpus=4):
    """A machine with some files of an invented person, an English keyboard, and a theme (1 is dark)."""
    folder = tempfile.mkdtemp()
    make_disk(folder + "/disk")
    vm = Film(folder + "/disk", out, model, cpus)
    vm.wait(r"/ > $", 60)
    vm.run(f"settings --save 1 {int(theme)} 1 0 0 3")
    for name, lines in FILES.items():
        for i, line in enumerate(lines):
            vm.run(f"echo {line} {'>>' if i else '>'} /documents/{name}")
    vm.run("trail clear")
    vm.wait_ms(800)
    return vm


FILES = {
    "rent.txt": ["Rent 900 on the first of each month"],
    "costs.txt": ["Rent 900", "Food 420", "Travel 160", "Books 75", "Music 30"],
}


def say(vm, words, rest=1.6):
    vm.type(words)
    vm.rest_for(.35)
    vm.keys("ret")
    vm.rest_for(rest)


def chat(vm):
    """Wishes that code does at once, without the model."""
    vm.begin("chat")
    vm.rest_for(.6)
    vm.keys("ctrl", "spc")
    vm.rest_for(.5)
    say(vm, "make a folder taxes, move rent.txt to it", 2.4)
    say(vm, "make a table of costs.txt", 2.2)
    say(vm, "as a chart", 2.4)
    say(vm, "switch to light theme", 2)
    say(vm, "turn the volume down", 2.4)
    vm.end()


def decide(vm):
    """The trail, a limit and a trial, in the terminal."""
    vm.begin("decide")
    vm.press(516, 760)
    vm.rest_for(1)
    say(vm, "try rm /documents/rent.txt", 2)
    say(vm, "rights browser net wikipedia.org", 2)
    say(vm, "cat /documents/costs.txt", 1)
    say(vm, "trail", 3)
    vm.end()


def pack(out, name, parts, width=1200, quality=72):
    """Joins recorded parts into one moving picture that a web page shows. A part is a name and its speed."""
    from PIL import Image, ImageDraw, ImageFont
    height, frames, times = width * H // W, [], []
    for part, speed in parts:
        raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", os.path.join(out, part + ".mp4"), "-vf", f"scale={width}:{height}:flags=lanczos",
                              "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], stdout=subprocess.PIPE, check=True).stdout
        size, last = width * height * 3, None
        for at in range(0, len(raw) - size + 1, size):
            b = raw[at:at + size]
            if last and numpy.abs(numpy.frombuffer(b, numpy.uint8).astype(numpy.int16) - numpy.frombuffer(last, numpy.uint8)).max() < 24:
                times[-1] += 1000 // FPS  # Nothing has changed.
                continue
            last = b
            image = Image.frombytes("RGB", (width, height), b)
            if speed > 1:
                d = ImageDraw.Draw(image)
                font = ImageFont.load_default(18)
                d.rounded_rectangle((16, height - 48, 142, height - 16), 16, fill="#F2A541")
                d.text((79, height - 32), f"{speed}x faster", fill="#101522", font=font, anchor="mm")
            frames.append(image)
            times.append(1000 // FPS)
    times[-1] += 1500
    file = os.path.join(out, name + ".webp")
    frames[0].save(file, save_all=True, append_images=frames[1:], duration=times, loop=0, quality=quality, method=4)
    print(f"{file}: {len(frames)} pictures, {sum(times) / 1000:.0f} seconds, {os.path.getsize(file) / 1e6:.1f} MB")


def studio(vm):
    """A sentence becomes an app. The model takes minutes, so the film runs faster in between."""
    vm.begin("studio-1")
    vm.keys("ctrl", "spc")
    vm.rest_for(.5)
    vm.type("build a breathing exercise")
    vm.rest_for(.6)
    vm.keys("ret")
    vm.rest_for(1.5)
    vm.end()
    begun = time.monotonic()
    vm.begin("studio-2")
    vm.fast(16)
    vm.until(lambda: " app " in vm.run("ps"), 600)
    vm.end()
    print(f"the app took {time.monotonic() - begun:.0f} seconds", flush=True)
    vm.begin("studio-3")
    vm.rest_for(8)
    vm.end()


def light(vm):
    """A still picture of the desktop in the light theme."""
    vm.run("write /documents/journey.txt Three days at the lake.")
    for line in ("Friday: train at 9:40, the boat at 14:00", "Saturday: walk to the old bridge, swim", "Sunday: breakfast by the water, home at 18:00", "To pack: a book, the small camera, a jumper"):
        vm.run(f"append /documents/journey.txt {line}")
    for program in ("calendar", "calculator", "editor /documents/journey.txt"):
        vm.run("ask open the " + program if " " not in program else "open /documents/journey.txt", 5)
        vm.wait_ms(900)
    for x, y, to_x, to_y in ((400, 114, 730, 90), (500, 150, 236, 205), (520, 145, 960, 300)):
        vm.move(x, y)
        vm.button(True)
        for k in range(1, 9):
            vm.move(x + (to_x - x) * k // 8, y + (to_y - y) * k // 8)
        vm.button(False)
        vm.wait_ms(300)
    vm.move(1270, 790)
    vm.wait_ms(900)


SCENES = {"chat": chat, "decide": decide, "studio": studio, "light": light}

if __name__ == "__main__":
    for scene in sys.argv[2:]:
        machine = start(sys.argv[1], find_model() if scene in ("studio", "chat") else None, scene != "light")
        try:
            SCENES[scene](machine)
            machine.screenshot(os.path.join(sys.argv[1], scene + ".png"))
            if scene != "light":
                pack(sys.argv[1], scene, [("studio-1", 1), ("studio-2", 16), ("studio-3", 1)] if scene == "studio" else [(scene, 1)])
        finally:
            machine.stop()
