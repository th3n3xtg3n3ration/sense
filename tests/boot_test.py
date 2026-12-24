#!/usr/bin/env python3
"""Starts the real system in QEMU and uses it as a person would. Four machines
run at the same time: for the shell and the disk (one processor),
the desktop (four), the mouse (two), and the network (two).
With a folder as argument, pictures of the desktop are left there. Names after it
run only those machines: boot_test.py /tmp/pictures network"""
import http.server
import os
import re
import shutil
import socket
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
    vm = VM(disk, 1)
    try:
        vm.wait(r"/ > $")
        has(vm.run("sinama"), "hepsi geçti")
        has(vm.run("durum"), "1 çekirdek")
        has(vm.run("izin not"), "not: Belgeler, birlikte açılan dosya, pano")
        has(vm.run("rights takvim"), "özel izni yok")
        assert "%" not in vm.run("izin")
        has(vm.run("ls /belgeler"), "karşılama.txt")
        vm.run("echo ilk hali > /belgeler/a.txt")
        vm.run("echo 'ikinci | hali' > /belgeler/a.txt")
        vm.run("echo ek >> /belgeler/a.txt")
        has(vm.run("cat /belgeler/a.txt"), "ikinci | hali\nek")
        assert vm.run("geçmiş /belgeler/a.txt").count("bayt") == 3
        vm.run("rm /belgeler/a.txt")
        has(vm.run("cat /belgeler/a.txt"), "böyle bir şey yok")
        vm.run("geri /belgeler/a.txt")
        has(vm.run("cat /belgeler/a.txt"), "ek")
        has(vm.run("ls /program | ara kabuk"), "kabuk")
        has(vm.run("cat /belgeler/karşılama.txt | ara makinesini | ara hesap"), "hesap makinesini aç")
        has(vm.run("yokboyle"), "böyle bir komut yok")
        has(vm.run("cat < | | >"), "komut eksik")
        has(vm.run("sor 12 * (3 + 4)"), "= 84")
        has(vm.run("sor not al: süt al"), "Not alındı: süt al")
        has(vm.run("cat /belgeler/notlar.txt"), "- süt al")
        has(vm.run("sor karşılama dosyası nerede"), "/belgeler/karşılama.txt")
        has(vm.run("sor bilgisayarı kapat"), "kapat yeniden yaz")
        # Turkish and English names, with and without the Turkish letters.
        has(vm.run("yardım"), "geçmiş", "öldür")
        has(vm.run("süreç"), "çekirdek", "süreç")
        has(vm.run("gecmis /belgeler/notlar.txt"), "bayt")
        vm.run("dil en")
        has(vm.run("help"), "history", "kill")
        has(vm.run("ps"), "running")
        has(vm.run("cat /none"), "no such")
        has(vm.run("ask 5 * 5"), "= 25")
        has(vm.run("nothere"), "no such command")
        vm.run("lang tr")
        has(vm.run("yokboyle"), "böyle bir komut yok")
        # The language model goes on with a text.
        has(vm.run("tamamla örneğin yapay ze", 20), "yapay zeka\n")
        has(vm.run("tamamla"), "METİN")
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
    vm = VM(disk, 4)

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
            if (f" {name} " in vm.run("süreç")) == want:
                return
            vm.wait_ms(100)
        raise AssertionError(f"{name} is {'not ' if want else 'still '}running")

    try:
        vm.wait(r"/ > $")
        has(vm.run("durum"), "4 çekirdek")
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
        # The editor suggests how the text goes on, and Tab takes it.
        write("\nörneğin yapay ze")
        # The model has answered when it waits for the next question, twice in a row.
        idle = 0
        for _ in range(60):
            vm.wait_ms(300)
            idle = idle + 1 if re.search(r" öneri +bekliyor", vm.run("süreç")) else 0
            if idle == 2:
                break
        vm.wait_ms(300)
        picture("suggestion")
        vm.keys("tab")
        vm.keys("ctrl", "s")
        vm.wait_ms(300)
        last = vm.run("cat /belgeler/deneme.txt").strip().split("\n")[-1]
        assert last == "örneğin yapay zeka", last
        # Turned off in the settings, it stops at once in a file that is open.
        vm.run("echo öneri 0 > /ayar/ayarlar.txt")
        write("\nörneğin yapay ze")
        vm.wait_ms(600)
        vm.keys("tab")
        vm.keys("ctrl", "s")
        vm.wait_ms(300)
        last = vm.run("cat /belgeler/deneme.txt").strip().split("\n")[-1]
        assert last.strip() == "örneğin yapay ze", last
        vm.keys("alt", "f4")
        running("not", False)
        # The editor may only write to the documents, and to a file it is opened with.
        ask("yeni bir yazı yazacağım")
        running("not")
        write("gizli")
        vm.keys("ctrl", "s")
        vm.keys("home")
        for _ in range(8):
            vm.keys("delete")
        write("/ayar/x.txt\n")
        vm.wait_ms(200)
        picture("refused")
        assert "x.txt" not in vm.run("ls /ayar")
        vm.keys("alt", "f4")
        vm.wait_ms(200)
        vm.run("öldür not")
        running("not", False)
        vm.run("echo eski > /disarda.txt")
        vm.serial.sendall(b"not /disarda.txt\r")
        vm.wait_ms(500)
        write("yeni ")
        vm.keys("ctrl", "s")
        vm.wait_ms(300)
        vm.keys("alt", "f4")
        vm.wait(r"/ > $", 5)
        has(vm.run("cat /disarda.txt"), "yeni eski")
        # What it does not understand can be asked in the chat.
        ask("bana üç meyve adı söyle")
        running("sohbet")
        vm.wait_ms(2500)
        picture("chat")
        vm.keys("alt", "f4")
        running("sohbet", False)
        ask("terminali aç")
        running("terminal")
        write("ls /belgeler\n")
        write("süreç\n")
        ask("görev yöneticisini aç")
        vm.wait_ms(1200)
        vm.click(340, 356)  # A row in the list. Its rights are shown below.
        vm.wait_ms(200)
        picture("tasks")
        vm.click(759, 570)  # The button that stops it.
        running("terminal", False)
        ask("dosyalarımı göster")
        running("dosyalar")
        vm.wait_ms(300)
        picture("dark")
        # The desktop stops, and comes back with the windows as they were.
        vm.run("öldür masa")
        vm.wait_ms(900)
        running("masa")
        running("dosyalar")
        picture("after")
        ask("açık temaya geç")
        has(vm.run("cat /ayar/ayarlar.txt"), "koyu 0", "dil 0")
        vm.wait_ms(300)
        picture("light")
        # A reminder is told of when its time comes, and only once.
        ask("2 saniye sonra çayı hatırlat")
        has(vm.run("cat /ayar/hatırlatma.txt"), "çay")
        vm.wait_ms(2600)
        picture("reminder")
        assert "çay" not in vm.run("cat /ayar/hatırlatma.txt")
        # Everything changes its language at once, and the sentences do too.
        ask("switch to english")
        has(vm.run("cat /ayar/ayarlar.txt"), "dil 1")
        ask("open the settings")
        running("ayarlar")
        picture("english")
        ask("show me the calendar")
        running("takvim")
        picture("calendar")
        ask("switch to dark theme")
        has(vm.run("cat /ayar/ayarlar.txt"), "koyu 1")
        ask("türkçeye geç")
        has(vm.run("cat /ayar/ayarlar.txt"), "dil 0")
        picture("turkish")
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
    vm = VM(disk, 2)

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
            data = open(p, "rb").read()[-2560 * 1600 * 3:]  # Two dots for each unit.
            return data[(y * 2 * 2560 + x * 2) * 3:][:3]

    def dock(i):
        return 330 + 62 * i

    try:
        vm.wait(r"/ > $")
        vm.wait_ms(300)
        vm.run("echo bir > /belgeler/a.txt")
        vm.run("echo iki > /belgeler/a.txt")
        vm.click(dock(0), 760)  # Files, in the dock.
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
        assert "dosyalar" not in vm.run("süreç")
        # A program that is closed from the keyboard ends.
        vm.click(dock(1), 760)  # The editor.
        vm.wait_ms(300)
        assert " not " in vm.run("süreç")
        # At the left edge a window takes that half, and pulled away it is as before.
        vm.keys("alt", "left")
        vm.wait_ms(200)
        assert pixel(20, 600) != pixel(700, 600)
        vm.keys("alt", "right")
        vm.wait_ms(200)
        assert pixel(1260, 600) != pixel(600, 600)
        vm.keys("alt", "f4")
        vm.wait_ms(200)
        assert " not " not in vm.run("süreç")
        # Draw a line, save the picture, and open it again.
        vm.click(dock(6), 760)
        vm.wait_ms(400)
        assert " çizim " in vm.run("süreç")
        drag(400, 300, 700, 400)
        if PICTURES:
            vm.screenshot(os.path.join(PICTURES, "paint.png"))
        ink = pixel(550, 350)
        assert ink != pixel(550, 300)
        vm.keys("ctrl", "s")
        vm.wait_ms(400)
        has(vm.run("ls /belgeler"), "çizim-1.bmp")
        vm.keys("alt", "f4")
        vm.wait_ms(200)
        assert pixel(550, 350) != ink
        vm.serial.sendall("çizim /belgeler/çizim-1.bmp\r".encode())
        vm.wait_ms(500)
        if PICTURES:
            vm.screenshot(os.path.join(PICTURES, "paint2.png"))
        assert pixel(550 + 36, 350 + 28) == ink  # Each new window opens a bit further on.
        vm.keys("alt", "f4")
        vm.wait(r"/ > $")
    finally:
        vm.stop()


def network(disk):
    """The servers are here on this computer, which the machine sees as 10.0.2.2."""
    asked = []
    big = "".join(f"satir {i} son\n" for i in range(150000)).encode()

    class Pages(http.server.BaseHTTPRequestHandler):
        def do_GET(self):  # noqa: N802
            asked.append(self.path)
            pages = {"/bir": b"<title>Bir</title><h1>Bir</h1><p><a href=/iki>ikinci sayfaya giden uzun yol</a>", "/iki": b"<title>Iki</title>ikinci\n",
                     "/buyuk": big}
            self.send_response(302 if self.path == "/git" else 200 if self.path in pages else 404)
            if self.path == "/git":
                self.send_header("Location", "/iki")
            self.send_header("Content-Type", "text/html")
            self.end_headers()
            self.wfile.write(pages.get(self.path, b""))

        def log_message(self, *_):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Pages)
    server.handle_error = lambda *_: None
    threading.Thread(target=server.serve_forever, daemon=True).start()

    def until(what):
        for _ in range(50):
            if asked and asked[-1] == what:
                return
            vm.wait_ms(100)
        raise AssertionError(f"nobody asked for {what}: {asked}")

    at = f"http://10.0.2.2:{server.server_port}"
    vm = VM(disk, 2)
    try:
        vm.wait(r"/ > $")
        has(vm.run("ağ"), "10.0.2.15", "10.0.2.3")
        has(vm.run(f"getir {at}/iki"), "ikinci")
        has(vm.run(f"fetch {at}/git"), "ikinci")
        has(vm.run(f"getir {at}/yok"), "404")
        vm.run(f"getir {at}/buyuk > /belgeler/b.txt", 30)
        has(vm.run("cat /belgeler/b.txt | ara 'satir 77777 '"), "satir 77777 son")
        has(vm.run("cat /belgeler/b.txt | ara 'satir 149999 '"), "satir 149999 son")
        has(vm.run("ls /belgeler"), f"{len(big) / (1 << 20):.1f}".replace(".", ",") + " MB")
        has(vm.run("getir http://10.0.2.2:1/"), "kabul etmedi")
        has(vm.run("getir http://"), "geçersiz istek")
        if shutil.which("openssl"):  # A server that nobody vouches for.
            pem = disk + ".pem"
            with socket.socket() as s:
                s.bind(("127.0.0.1", 0))
                port = s.getsockname()[1]
            subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=10.0.2.2", "-days", "9", "-keyout", pem,
                            "-out", pem + "2"], check=True, capture_output=True)
            p = subprocess.Popen(["openssl", "s_server", "-accept", str(port), "-key", pem, "-cert", pem + "2", "-tls1_3", "-www"],
                                 stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            try:
                vm.wait_ms(500)
                has(vm.run(f"getir https://10.0.2.2:{port}/"), "kimliği doğrulanamadı")
            finally:
                p.kill()
                p.wait()
        # The browser follows a link, goes back, and ends.
        vm.wait_ms(300)
        vm.serial.sendall(f"gezgin {at}/bir\r".encode())
        until("/bir")
        vm.wait_ms(600)
        if PICTURES:
            vm.screenshot(os.path.join(PICTURES, "browser.png"))
        vm.click(120 + 90, 38 + 34 + 48 + 67)
        until("/iki")
        vm.wait_ms(400)
        vm.keys("backspace")
        until("/bir")
        vm.keys("alt", "f4")
        vm.wait(r"/ > $")
        assert "getir" not in vm.run("süreç")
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

    jobs = [threading.Thread(target=job, args=(f,)) for f in (shell, desktop, mouse, network)
            if f.__name__ in (sys.argv[2:] or f.__name__)]
    for j in jobs:
        j.start()
    for j in jobs:
        j.join()
    sys.exit(bool(failed))


main()
