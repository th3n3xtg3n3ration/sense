#!/usr/bin/env python3
"""Starts the real system in QEMU and uses it as a person would. Three machines
run at the same time: for the shell and the disk, the desktop, and the mouse.
With a folder as argument, pictures of the desktop are left there."""
import os
import subprocess
import sys
import tempfile
import threading
import traceback

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
from vm import VM, make_disk  # noqa: E402

PICTURES = sys.argv[1] if len(sys.argv) > 1 else None
LETTERS = {" ": ["spc"], ",": ["backslash"], "İ": ["shift", "apostrophe"], "ı": ["i"], "i": ["apostrophe"], "ş": ["semicolon"], "ğ": ["bracket_left"], "ü": ["bracket_right"],
           "ö": ["comma"], "ç": ["dot"], ".": ["slash"], ":": ["shift", "slash"], "*": ["minus"], "+": ["shift", "4"],
           "(": ["shift", "8"], ")": ["shift", "9"], "/": ["shift", "7"], "\n": ["ret"]}


def has(text, *parts):
    for p in parts:
        assert p in text, f"{p!r} is not in:\n{text}"


def shell(disk):
    vm = VM(disk)
    try:
        vm.wait(r"/ > $")
        has(vm.run("sinama"), "hepsi geçti")
        has(vm.run("ls /belgeler"), "hosgeldin.txt")
        vm.run("echo ilk hali > /belgeler/a.txt")
        vm.run("echo 'ikinci | hali' > /belgeler/a.txt")
        vm.run("echo ek >> /belgeler/a.txt")
        has(vm.run("cat /belgeler/a.txt"), "ikinci | hali\nek")
        assert vm.run("gecmis /belgeler/a.txt").count("bayt") == 3
        vm.run("rm /belgeler/a.txt")
        has(vm.run("cat /belgeler/a.txt"), "böyle bir şey yok")
        vm.run("geri /belgeler/a.txt")
        has(vm.run("cat /belgeler/a.txt"), "ek")
        has(vm.run("ls /program | ara kabuk"), "kabuk")
        has(vm.run("cat /belgeler/hosgeldin.txt | ara makinesini | ara hesap"), "hesap makinesini aç")
        has(vm.run("yokboyle"), "böyle bir komut yok")
        has(vm.run("cat < | | >"), "komut eksik")
        has(vm.run("sor 12 * (3 + 4)"), "= 84")
        has(vm.run("sor not al: süt al"), "Not alındı: süt al")
        has(vm.run("cat /belgeler/notlar.txt"), "- süt al")
        has(vm.run("sor hosgeldin dosyası nerede"), "/belgeler/hosgeldin.txt")
        has(vm.run("sor bilgisayarı kapat"), "kapat yeniden yaz")
        vm.serial.sendall(b"bozuk dongu\r")
        vm.wait(r"dongu\n")
        vm.serial.sendall(b"\x03")
        vm.wait(r"/ > $", 5)
        vm.run("mkdir /kalici")
        vm.run("mv /belgeler/a.txt /kalici")
    finally:
        vm.stop()  # The power goes, without a warning.
    vm = VM(disk)
    try:
        vm.wait(r"/ > $")
        has(vm.run("cat /kalici/a.txt"), "ikinci | hali\nek")
        has(vm.run("ls /belgeler"), "notlar.txt")
        vm.serial.sendall(b"kapat\r")
        assert vm.proc.wait(10) == 0
    finally:
        vm.stop()


def desktop(disk):
    vm = VM(disk)

    def write(text):
        for c in text:
            vm.keys(*LETTERS.get(c, [c.lower()] if c == c.lower() else ["shift", c.lower()]))

    def picture(name):
        if PICTURES:
            vm.screenshot(os.path.join(PICTURES, name + ".png"))

    def ask(text):
        vm.keys("ctrl", "spc")
        write(text)
        vm.wait_ms(80)
        picture("ask")
        vm.keys("ret")
        vm.wait_ms(250)

    def running(name, want=True):
        for _ in range(20):
            if (f" {name} " in vm.run("surec")) == want:
                return
            vm.wait_ms(100)
        raise AssertionError(f"{name} is {'not ' if want else 'still '}running")

    try:
        vm.wait(r"/ > $")
        vm.wait_ms(300)
        # Ask for things in one's own words.
        ask("not al: ekmek al")
        has(vm.run("cat /belgeler/notlar.txt"), "- ekmek al")
        ask("hesap makinesini açar mısın")
        running("hesap")
        write("12*(3+4)")
        picture("calculator")
        vm.keys("alt", "f4")
        running("hesap", False)
        ask("yeni bir yazı yazacağım")
        running("not")
        write("Merhaba dünya, bu ilk yazım.\nİkinci satır.")
        vm.keys("ctrl", "s")
        vm.keys("home")
        for _ in range(8):
            vm.keys("delete")
        write("deneme.txt\n")
        vm.wait_ms(200)
        assert "Merhaba dünya, bu ilk yazım." in vm.run("cat /belgeler/deneme.txt")
        ask("terminali aç")
        running("terminal")
        write("ls /belgeler\n")
        write("surec\n")
        ask("görev yöneticisini aç")
        ask("dosyalarımı göster")
        running("dosyalar")
        vm.wait_ms(300)
        picture("dark")
        # The desktop stops, and comes back with the windows as they were.
        vm.run("oldur masa")
        vm.wait_ms(900)
        running("masa")
        running("dosyalar")
        picture("after")
        ask("açık temaya geç")
        assert vm.run("cat /ayar/tema").startswith("1") is False
        vm.wait_ms(300)
        picture("light")
        has(vm.run("sinama"), "hepsi geçti")
        # Turning the machine off asks twice.
        ask("bilgisayarı kapat")
        assert vm.proc.poll() is None
        picture("confirm")
        # Only the press: the machine is off before the key could come up again.
        vm.events({"type": "key", "data": {"down": True, "key": {"type": "qcode", "data": "ret"}}})
        assert vm.proc.wait(10) == 0
    finally:
        vm.stop()


def mouse(disk):
    """The first window opens at (210, 74), 680 wide and 460 + 34 high."""
    vm = VM(disk)

    def drag(x0, y0, x1, y1):
        vm.move(x0, y0)
        vm.button(True)
        for k in range(1, 7):
            vm.move(x0 + (x1 - x0) * k // 6, y0 + (y1 - y0) * k // 6)
        vm.button(False)
        vm.wait_ms(200)

    def pixel(x, y):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "p.ppm")
            vm.wait_ms(150)
            vm.ask("screendump", filename=p)
            data = open(p, "rb").read()[-1280 * 800 * 3:]
            return data[(y * 1280 + x) * 3:][:3]

    try:
        vm.wait(r"/ > $")
        vm.wait_ms(300)
        vm.run("echo bir > /belgeler/a.txt")
        vm.run("echo iki > /belgeler/a.txt")
        vm.click(485, 760)  # Files, in the dock.
        vm.wait_ms(400)
        window = pixel(500, 480)
        # Bring back the older version of a.txt, with the mouse only.
        vm.click(300, 74 + 34 + 70)
        vm.wait_ms(100)
        vm.click(210 + 12 + 68 + 118 + 130 + 30, 74 + 34 + 460 - 28)
        vm.wait_ms(200)
        vm.click(210 + 680 - 80, 74 + 34 + 52 + 36 + 38 + 15)
        vm.wait_ms(200)
        has(vm.run("cat /belgeler/a.txt"), "bir")
        # Move the window, make it larger, then as large as the screen, and close it.
        assert pixel(1000, 640) != window
        drag(400, 90, 520, 190)
        assert pixel(1000, 640) == window != pixel(300, 400)
        drag(330 + 676, 174 + 34 + 456, 1186, 704)
        assert pixel(1150, 600) == window
        vm.click(330 + 860 - 32 - 30 + 13, 174 + 17)
        vm.wait_ms(300)
        assert pixel(20, 500) == window == pixel(1260, 600)
        vm.click(1280 - 32 + 13, 30 + 17)
        vm.wait_ms(300)
        assert "dosyalar" not in vm.run("surec")
        # A program that is closed from the keyboard ends.
        vm.click(547, 760)  # The editor.
        vm.wait_ms(300)
        assert " not " in vm.run("surec")
        vm.keys("alt", "f4")
        vm.wait_ms(200)
        assert " not " not in vm.run("surec")
    finally:
        vm.stop()


def main():
    failed = []

    def job(f):
        with tempfile.TemporaryDirectory() as d:
            disk = os.path.join(d, "disk.img")
            make_disk(disk)
            try:
                f(disk)
                print(f"{f.__name__}: ok", flush=True)
            except (AssertionError, TimeoutError, OSError, RuntimeError, subprocess.TimeoutExpired):
                failed.append(f.__name__)
                print(f"{f.__name__}: FAILED\n{traceback.format_exc()}", flush=True)

    jobs = [threading.Thread(target=job, args=(f,)) for f in (shell, desktop, mouse)]
    for j in jobs:
        j.start()
    for j in jobs:
        j.join()
    sys.exit(bool(failed))


main()
