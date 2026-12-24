"""Прошивання плати дисплея (PY32F030x8) по Wi-Fi через ESP8266, без J-Link.

  python puya_ota.py --host IP info                 перевірити зв'язок, нічого не змінює
  python puya_ota.py --host IP backup FILE          зчитати всю пам'ять (64 КБ) у файл
  python puya_ota.py --host IP flash FILE.bin       стерти, записати, перевірити, запустити (налаштування зберігаються)

Спершу в Home Assistant увімкнути "Display update mode" (сам вимкнеться за 15 хв).
Пише той самий алгоритм Puya, що й J-Link: PY32F030xx_64.FLM, його код вкладено сюди.
Цей самий файл працює в Home Assistant: ha/custom_components/ip2366_powerbank.
"""
import argparse
import base64
import os
import re
import socket
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
FLASH, SIZE, PAGE = 0x08000000, 0x10000, 128
SETTINGS = 0xFC00                 # сторінка налаштувань дисплея
SAVED = os.path.join(HERE, "settings-last.bin")
RAM, CODE, BUF, STACK = 0x20000000, 0x20000020, 0x20000800, 0x20001000
DHCSR, DCRSR, DCRDR, DEMCR, AIRCR = 0xE000EDF0, 0xE000EDF4, 0xE000EDF8, 0xE000EDFC, 0xE000ED0C
STATUS = {2: "чип зайнятий", 4: "помилка доступу", 7: "чип не відповідає", 8: "помилка парності",
          9: "відлагодження не ввімкнулося", 10: "алгоритм не завершився вчасно"}

# PY32F030xx_64.FLM: код разом із даними, початок даних, функції
ALGO = base64.b64decode(
    "QLpwR8C6cEcUIUFD40qJGMlpybLiShFgFCFBQ99KiRjJaQkECQ7eShFhFCFBQ9tKiRjJackByQ3ZSlFgFCFBQ9ZKiRgJasmy1UqR"
    "YBQhQUPSSokYCWpJAUkN0UrRYBQhQUPOSokYSWrJA8kLzEpRYRQhQUPJSokYiWrJA8kLyEqRYRQhQUPFSokYyWqJssRK0WEUIUFD"
    "wUqJGMlqCQzAShFicEcAtb9IQGgHIUkDCEC9SUlECGC7SEBoByFJA4hDASHJA0AYt0lIYAhGQGhAC0ADskkJackEyQwIQ7FJSGAA"
    "v7BIAGgBIYkCCECIQvjRBCD/94n/AL2qSEBoByFJA4hDqUlJRAloCEOmSUhgpkhIRABoASFJA0AaKdBAGhvQQBoN0EAaL9GeSEBo"
    "QAtAA5pJCWnJBMkMCEOaSUhgL+CYSEBoQAtAA5RJyWjJBMkMCEOUSUhgI+CSSEBoQAtAA45JiWjJBMkMCEOOSUhgF+CMSEBoQAtA"
    "A4hJSWjJBMkMCEOISUhgC+CGSEBoQAtAA4JJCWjJBMkMCEOCSUhgAL8AvwC/f0gAaAEhiQIIQIhC+NFwRzC1A0YMRhVGe0h8SYhg"
    "fEiIYP/3bf8AIHhJCGAIRgBpASEIQ3VJCGEIRgBqiRQIQAAoBtFzSHRJCGAGIEhgc0iIYAAgML0AtQJG//d7/2tIQGkBIckHCENo"
    "SUhhACAAvWZIAGkBIQhDZEkIYQhGQGkEIQhDYUlIYQhGQGkBIQkGCENeSUhh/yABIckGCGC/80+PAuBeSFxJCGBYSABpASEJBAhA"
    "ACj10VRIQGkEIYhDUklIYQhGQGkBIQkGiENPSUhhCEYAacAHwA8AKAfRCEYAaQEhCENJSQhhASBwRwAg/OcBRkVIAGkBIhBDQ0oQ"
    "YRBGQGnSFBBDQEpQYRBGQGkBIhIGEEM9SlBh/yAIYL/zT48C4D5IPEoQYDhIAGkBIhIEEEAAKPXRNEhAaVIRkEMySlBhEEZAaQEi"
    "EgaQQy9KUGEAIHBHA0YBIHBHMLUDRghGfzDBCckBKEgAaQEkIEMmTCBhPOAlSEBpASQgQyNMYGEgRkBpASQkBiBDH0xgYQAgDuCE"
    "ABRZhQBcUR4oBtEaTGRpASXtBCxDGE1sYUQc4LIgKO7bv/NPjwLgGEgWTCBgEkgAaQEkJAQgQAAo9dEOSEBpQAhAAAxMYGEgRkBp"
    "ASQkBqBDCUxgYYAzgDKAOQApwNEAIDC9AA//HwAhAkAAEAJABAAAACMBZ0UAIAJAq4nvzVVVAAAAMABA/w8AAKqqAAAAAAAAAAAA"
    "AA==")
ALGO_DATA = 968
ALGO_FUNCS = {'Init': 437, 'UnInit': 507, 'EraseChip': 533, 'ProgramPage': 769}


class Error(Exception):
    pass


class Link:
    def __init__(self, host, port):
        try:
            self.s = socket.create_connection((host, port), 5)
        except OSError as e:
            raise Error(f"немає з'єднання з {host}:{port} ({e}). Чи ввімкнено Display update mode?")
        self.s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.s.settimeout(10)

    def recv(self, n):
        out = b""
        while len(out) < n:
            part = self.s.recv(n - len(out))
            if not part:
                raise Error("ESP закрив з'єднання")
            out += part
        return out

    def many(self, reqs):
        """reqs: (op, addr, words, data). Один пакет запитів, потім усі відповіді."""
        self.s.sendall(b"".join(struct.pack("<BIH", ord(o), a, n) + d for o, a, n, d in reqs))
        out, bad = [], None
        for o, a, n, _ in reqs:
            st = self.recv(1)[0]
            out.append(self.recv(4 if o == "I" else 4 * n if o == "R" else 0))
            if st != 1 and bad is None:
                bad = f"{STATUS.get(st, 'код %d' % st)} ({o} {a:08X})"
        if bad:
            raise Error(bad)
        return out

    def read(self, addr, size):
        out, chunk = b"", 512
        for i in range(0, size, chunk):
            n = min(chunk, size - i)
            out += self.many([("R", addr + i, n // 4, b"")])[0]
        return out

    def word(self, addr):
        return struct.unpack("<I", self.read(addr, 4))[0]


def w(addr, *words):
    return ("W", addr, len(words), struct.pack(f"<{len(words)}I", *words))


def blocks(addr, data):
    data += b"\xff" * (-len(data) % 4)
    return [("W", addr + i, len(data[i:i + 512]) // 4, data[i:i + 512]) for i in range(0, len(data), 512)]


def connect(link):
    for attempt in range(5):
        try:
            idr = struct.unpack("<I", link.many([("I", 0, 0, b"")])[0])[0]
            break
        except Error as e:
            if attempt == 4:
                raise
            time.sleep(0.3)
    if idr != 0x0BC11477:
        raise Error(f"несподіваний чип, IDCODE {idr:08X} (для Cortex-M0+ має бути 0BC11477)")
    return idr


def halt_after_reset(link):
    link.many([w(DHCSR, 0xA05F0003), w(DEMCR, 1), w(AIRCR, 0x05FA0004)])
    time.sleep(0.1)
    connect(link)
    link.many([w(DHCSR, 0xA05F0003), ("H", 500, 0, b""), w(DEMCR, 0)])


def start(link):
    """Звичайний перезапуск: скинути чип, зняти зупинку, відпустити лінії."""
    link.many([w(DEMCR, 0), w(AIRCR, 0x05FA0004)])
    time.sleep(0.1)
    connect(link)
    link.many([w(DHCSR, 0xA05F0000), ("Z", 0, 0, b"")])


class Algo:
    def __init__(self, link):
        self.link = link
        image, self.data, self.f = ALGO, ALGO_DATA, ALGO_FUNCS
        assert CODE + len(image) <= BUF
        head = struct.pack("<I", 0xBE00BE00)          # BKPT: сюди повертається кожна функція
        link.many(blocks(RAM, head) + blocks(CODE, image))
        if link.read(CODE, len(image) + 3 & ~3)[:len(image)] != image:
            raise Error("алгоритм записався в RAM з помилкою")

    def call(self, name, *args, wait=1):
        regs = list(enumerate(args)) + [(9, CODE + self.data), (13, STACK), (14, RAM | 1),
                                        (15, CODE + (self.f[name] & ~1)), (16, 0x01000000)]
        req = []
        for r, v in regs:
            req += [w(DCRDR, v), w(DCRSR, 0x10000 | r)]
        # маска переривань, щоб нічого не втрутилося; потім пуск
        req += [w(DHCSR, 0xA05F000B), w(DHCSR, 0xA05F0009)]
        return req + [("H", 500, 0, b"")] * wait + [w(DCRSR, 0), ("R", DCRDR, 1, b""),
                                                    w(DCRSR, 15), ("R", DCRDR, 1, b"")]

    def check(self, name, out):
        r0, pc = struct.unpack("<I", out[-3])[0], struct.unpack("<I", out[-1])[0]
        if pc != RAM or r0 != 0:
            raise Error(f"{name}: помилка, r0={r0:X}, pc={pc:08X}")

    def run(self, name, *args):
        self.check(name, self.link.many(self.call(name, *args)))

    def erase(self):
        req = self.call("EraseChip")
        i = next(k for k, q in enumerate(req) if q[0] == "H")
        self.link.many(req[:i])
        for attempt in range(20):                     # до 10 с
            try:
                self.link.many([req[i]])
                break
            except Error as e:
                if "вчасно" not in str(e) or attempt == 19:
                    raise
        self.check("EraseChip", self.link.many(req[i + 1:]))


def check_image(data):
    if not 1024 < len(data) <= SETTINGS:
        raise Error(f"дивний розмір файлу: {len(data)}")
    sp, reset = struct.unpack_from("<II", data)
    if not (0x20000000 < sp <= 0x20002000 and reset & 1 and FLASH < reset < FLASH + len(data)):
        raise Error("це не прошивка для плати дисплея (.bin від 0x08000000)")


def version(data):
    """Версія нашої прошивки або None, якщо файл не наш."""
    found = set(re.findall(rb"(?<=\0)\d{1,3}\.\d{1,3}\.\d{1,3}(?:-[a-z0-9]{1,8})?(?=\0)", data))
    return found.pop().decode() if len(found) == 1 and b"IP2366 " in data else None


def show(text, percent=None):
    print(f"\r{text}" + ("" if percent is None else f" {percent}%"), end="" if percent not in (None, 100) else "\n", flush=True)


def backup(link):
    data = b""
    for i in range(0, SIZE, 4096):
        data += link.read(FLASH + i, 4096)
        print(f"\rчитаю {100 * len(data) // SIZE}%", end="", flush=True)
    print()
    return data


def keep_settings(link, saved):
    """Стирання чистить усю пам'ять, тому сторінку налаштувань треба повернути.

    Поряд із копією лежить позначка .pending, доки запис не завершено: якщо спроба обірвалася
    після стирання, наступна бере налаштування з копії.
    """
    pending = saved + ".pending"
    page = link.read(FLASH + SETTINGS, PAGE)
    if page == b"\xff" * PAGE:
        if not os.path.exists(pending) or not os.path.exists(saved):
            return None
        with open(saved, "rb") as f:
            page = f.read()
        return page if len(page) == PAGE else None
    with open(saved, "wb") as f:
        f.write(page)
        f.flush()
        os.fsync(f.fileno())
    open(pending, "wb").close()
    return page


def flash(link, data, say=show, saved=SAVED):
    check_image(data)
    data += b"\xff" * (-len(data) % PAGE)
    t = time.time()
    halt_after_reset(link)
    page = keep_settings(link, saved)
    algo = Algo(link)
    algo.run("Init", FLASH, 24000000, 1)
    say("стираю")
    algo.erase()
    algo.run("UnInit", 1)
    algo.run("Init", FLASH, 24000000, 2)
    if page:                                          # спершу налаштування: обрив далі їм не зашкодить
        out = link.many(blocks(BUF, page) + algo.call("ProgramPage", FLASH + SETTINGS, PAGE, BUF))
        algo.check("налаштування", out)
    last = -1
    for i in range(0, len(data), PAGE):
        out = link.many(blocks(BUF, data[i:i + PAGE]) + algo.call("ProgramPage", FLASH + i, PAGE, BUF))
        algo.check(f"сторінка {FLASH + i:08X}", out)
        percent = 100 * (i + PAGE) // len(data)
        if percent != last:
            say("пишу", percent)
            last = percent
    algo.run("UnInit", 2)
    say("перевіряю")
    if link.read(FLASH, len(data)) != data:
        raise Error("перевірка не пройшла: записане відрізняється від файлу")
    if page and link.read(FLASH + SETTINGS, PAGE) != page:
        raise Error(f"налаштування записалися з помилкою, копія у {saved}")
    if os.path.exists(saved + ".pending"):
        os.remove(saved + ".pending")
    say("налаштування збережено" if page else "налаштувань у пам'яті не було")
    say(f"перевірено {len(data)} байтів, {time.time() - t:.0f} с")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("cmd", choices=["info", "backup", "flash"])
    p.add_argument("file", nargs="?")
    p.add_argument("--host", required=True, help="ESP address")
    p.add_argument("--port", type=int, default=2366)
    a = p.parse_args()
    if a.cmd != "info" and not a.file:
        p.error("потрібен файл")
    try:
        link = Link(a.host, a.port)
        print(f"чип знайдено, IDCODE {connect(link):08X}")
        if a.cmd == "info":
            print("початок пам'яті:", link.read(FLASH, 16).hex(" ", 4))
            link.many([("Z", 0, 0, b"")])
        elif a.cmd == "backup":
            data = backup(link)
            link.many([("Z", 0, 0, b"")])
            open(a.file, "wb").write(data)
            print("збережено", a.file)
        else:
            with open(a.file, "rb") as f:
                data = f.read()
            print("версія файлу:", version(data) or "не наша прошивка")
            flash(link, data)
            start(link)
            print("готово, плату перезапущено")
    except (Error, OSError) as e:
        print("\nПОМИЛКА:", e)
        if a.cmd == "flash":
            print("ESP працює незалежно від дисплея: просто запусти ще раз.")
        return 1
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
