#!/usr/bin/env python3
"""Drives the native_sim build: shell commands, touches and screenshots.

    simulator.py build-sim/zephyr/zephyr.exe -o shots

Runs the tour below on a virtual screen and writes one PNG per step. It also
checks what the watch reports, and exits with an error when that is wrong.
Needs Xvfb, xdotool and ImageMagick.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


class Simulator:
    def __init__(self, exe, out):
        self.out = out
        os.makedirs(out, exist_ok=True)
        r, w = os.pipe()
        self.xvfb = subprocess.Popen(
            ["Xvfb", "-displayfd", str(w), "-screen", "0", "600x600x24"],
            pass_fds=[w], stderr=subprocess.DEVNULL)
        os.close(w)
        with os.fdopen(r) as f:
            display = f":{f.readline().strip()}"
        self.env = dict(os.environ, DISPLAY=display, SDL_RENDER_DRIVER="software")
        self.flash = tempfile.NamedTemporaryFile(suffix=".bin")
        self.log = ""
        self.marks = 0
        self.failed = False
        self.proc = subprocess.Popen(
            [exe, f"--flash={self.flash.name}", "--flash_erase"], env=self.env,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        threading.Thread(target=self._read, daemon=True).start()
        self.wait(1.5)
        ids = subprocess.run(["xdotool", "search", "--onlyvisible", "--name", ".*"], env=self.env,
                             check=True, capture_output=True, text=True).stdout.split()
        self.window = ids[-1]

    def _read(self):
        while chunk := self.proc.stdout.read1(4096):
            self.log += re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", chunk.decode(errors="replace"))

    def wait(self, seconds):
        """In the time of the watch, which falls behind on a busy computer"""
        self.marks += 1
        self._type(f"phone wait {int(seconds * 1000)} {self.marks}")
        deadline = time.time() + 60 + 10 * seconds
        while f"waited {self.marks}\r" not in self.log and f"waited {self.marks}\n" not in self.log:
            if time.time() > deadline or self.proc.poll() is not None:
                raise RuntimeError("the watch does not answer")
            time.sleep(0.01)

    def _type(self, line):
        self.proc.stdin.write(line.encode() + b"\n")
        self.proc.stdin.flush()

    def shell(self, line, wait=0.6):
        start = len(self.log)
        self._type(line)
        self.wait(wait)
        return self.log[start:]

    def tap(self, x, y, wait=0.6):
        return self.press(x, y, 0.12, wait)

    def press(self, x, y, seconds, wait=0.6):
        return self.swipe(x, y, x, y, wait, seconds)

    def swipe(self, x1, y1, x2, y2, wait=0.8, seconds=0.16):
        start = len(self.log)
        self._type(f"phone touch {x1} {y1} {x2} {y2} {int(seconds * 1000)}")
        self.wait(wait)
        return self.log[start:]

    def shot(self, name):
        subprocess.run(["import", "-window", self.window, f"{self.out}/{name}.png"],
                       env=self.env, check=True)

    def color(self, name, x, y):
        """Of a pixel of the watch. The window shows it twice as large."""
        return subprocess.run(["convert", f"{self.out}/{name}.png", "-depth", "8", "-crop",
                               f"1x1+{2 * x}+{2 * y}", "rgb:-"], check=True, capture_output=True).stdout

    def area(self, name, x, y, width, height):
        """The pixels of a part of the watch"""
        return subprocess.run(["convert", f"{self.out}/{name}.png", "-depth", "8", "-crop",
                               f"{2 * width}x{2 * height}+{2 * x}+{2 * y}", "rgb:-"],
                              check=True, capture_output=True).stdout

    def count(self, name, color):
        """How many pixels of the window have this color"""
        rgb = subprocess.run(["convert", f"{self.out}/{name}.png", "-depth", "8", "rgb:-"],
                             check=True, capture_output=True).stdout
        return sum(rgb[i:i + 3] == color for i in range(0, len(rgb), 3))

    def check(self, what, ok):
        print(("ok    " if ok else "FAIL  ") + what, flush=True)
        self.failed |= not ok

    def holds(self, count, unread):
        out = self.shell("phone list")
        return f"{count} notifications, {unread} unread" in out

    def close(self):
        self.proc.kill()
        self.xvfb.kill()


ACCENT, YELLOW, TOAST = (bytes.fromhex(c) for c in ("4c8dff", "ffb020", "3a3f47"))
UP, DOWN = (120, 175, 120, 60), (120, 60, 120, 175)
LEFT, RIGHT = (180, 120, 60, 120), (60, 120, 180, 120)


# Each part starts from the watch face after the demo sync, in a simulator of its own
def basics(s):
    s.shot("01-face")
    s.check("the demo sync gives 3 unread", s.holds(3, 3))
    s.wait(1)
    s.shot("34-face-a-second-later")
    first, later = (Path(s.out, f"{n}.png").read_bytes()
                    for n in ("01-face", "34-face-a-second-later"))
    s.check("the clock shows the seconds", first != later)

    s.swipe(*UP)
    s.shot("02-notification-hebrew")
    red, green, blue = s.color("02-notification-hebrew", 107, 94)
    s.check("an emoji has its colours", red > 200 and green > 200 and blue < 100)
    # Between the edge of the demo icon and its white middle
    red, green, blue = s.color("02-notification-hebrew", 78, 24)
    s.check("the icon of the app comes from the phone", red < 60 and green > 190 and 80 < blue < 120)
    s.check("opening the list reads the newest", s.holds(3, 2))
    s.swipe(*LEFT)
    s.shot("03-notification-english")
    s.swipe(*UP)
    s.shot("04-notification-scrolled")
    s.check("swiping up on a long text scrolls and does not delete", s.holds(3, 1))
    s.swipe(*RIGHT)

    s.tap(95, 209)
    s.shot("05-actions")
    s.tap(120, 95)
    s.shot("06-replies")
    log = s.tap(120, 72)
    # REPLY, id 1, action 0, reply 0
    s.check("a canned reply reaches the phone",
          re.search(r"88 01 04 00 01 00 00 00\s+10 01 00 00 11 01 00 00", clean(log)))

    s.swipe(*UP)
    s.shot("07-deleted-undo")
    s.check("a deleted notification disappears at once", s.holds(2, 1))
    s.tap(120, 191)
    s.check("undo brings it back", s.holds(3, 1))
    s.tap(145, 209, wait=0.1)
    start = len(s.log)
    s.wait(4.6)
    s.check("a delete reaches the phone after the undo time",
          "82 01 04 00 01 00 00 00" in clean(s.log[start:]))
    start = len(s.log)
    s.swipe(*UP)  # to the end of the long text
    s.swipe(*UP)
    s.shot("36-removed-from-the-watch")
    s.wait(4.6)
    log = clean(s.log[start:])
    s.check("swiping up removes only from the watch",
            "8a 01 04 00 02 00 00 00" in log and "82 01" not in log)
    s.swipe(*DOWN)
    s.shot("08-face-after")
    s.check("the count of all is hidden while the button says the same",
            not any(s.area("01-face", 132, 20, 50, 30)))
    s.check("the count of all stays after they were read",
            s.holds(1, 0) and any(s.area("08-face-after", 132, 20, 50, 30)))


def quick_and_media(s):
    s.swipe(*DOWN)
    s.shot("09-quick-settings")
    s.tap(60, 82)
    s.shot("10-dnd")
    s.shell('phone notify WhatsApp Dana "quiet please"')
    s.swipe(*UP)
    s.shot("11-face-dnd")
    s.check("do not disturb stores without opening", s.holds(4, 4))
    s.swipe(*DOWN)
    s.tap(60, 82)
    s.wait(1.5)  # the toast of do not disturb goes away
    log = s.tap(120, 82)
    s.check("find phone is sent", "84 0e 01 00 01" in clean(log))
    s.shot("38-find-phone")
    s.check("find phone says that it started", s.color("38-find-phone", 45, 191) == TOAST)
    s.swipe(*UP)

    s.swipe(*LEFT)
    s.shot("12-media")
    log = s.tap(120, 132)
    s.check("play/pause is sent", "86 11 01 00 00" in clean(log))
    log = s.tap(166, 182)
    s.check("volume up is sent", "86 11 01 00 03" in clean(log))
    s.shell("phone volume 100")
    s.shot("33-volume-full")
    s.check("a volume change takes the rim", s.color("33-volume-full", 128, 5) == YELLOW)
    s.wait(3)
    s.shot("35-media-after-volume")
    s.check("the rim goes back to the song", s.color("35-media-after-volume", 128, 5) == ACCENT)
    start = len(s.log)
    s.swipe(*RIGHT)
    s.check("a swipe over a button does not press it", "86 11" not in clean(s.log[start:]))


def alerts_and_menus(s):
    # The shell takes ASCII only. Hebrew is covered by the demo messages.
    s.shell('phone notify Telegram "Dana Levi" "New photo, call 03-1234567"')
    s.shot("13-alert")
    s.shell('phone call "Dana Levi"')
    s.shot("14-call")
    log = s.tap(58, 174)
    s.check("declining a call is sent", "89 01 04 00 4d 00 00 00 11 01 00 01" in clean(log))
    s.shell("pair 48213")
    s.shot("15-pairing")
    s.shell("pair")
    s.shell("phone find on")
    s.shot("16-find-watch")
    s.tap(120, 120)

    # What was chosen goes to the notification it was chosen for, or nowhere
    s.swipe(*DOWN)  # the alert left the list open
    s.shell("phone demo")
    s.swipe(*UP)
    s.tap(95, 209)
    s.shell("phone remove 1")
    log = s.tap(120, 95) + s.tap(120, 72)
    s.check("the menu closes when its notification is gone", "88 01" not in clean(log))
    s.swipe(*DOWN)

    s.shell("phone demo")
    s.swipe(*UP)
    s.tap(95, 209)
    s.shell('phone notify Telegram Someone "in between"')
    s.shot("17-menu-and-new-notification")
    s.tap(120, 95)
    log = s.tap(120, 72)
    s.check("a new notification does not redirect the reply", "88 01 04 00 01 00 00 00" in clean(log))
    s.tap(95, 209)
    s.shell('phone notify Telegram Someone "tap the hint"')
    s.tap(120, 191)
    log = s.tap(120, 95) + s.tap(120, 72)
    s.check("the hint leads out of the menu", "88 01" not in clean(log))
    s.swipe(*DOWN)


def deletes_and_calls(s):
    s.shell("phone demo")
    s.swipe(*UP)
    start = len(s.log)
    s.tap(145, 209)
    s.shell('phone update 1 "written after the delete"')
    s.wait(4.6)
    s.check("a new message survives the delete of the old one",
          "id=1 read=0 Chat | Update" in s.shell("phone list")
          and "82 01" not in clean(s.log[start:]))

    s.swipe(*RIGHT)
    s.shell("phone link off")
    s.tap(95, 209)
    s.tap(120, 95)
    s.tap(120, 72)
    s.shot("18-reply-not-sent")
    s.shell("phone link on")
    s.swipe(*DOWN)

    s.shell('phone call "Dana Levi"')
    start = len(s.log)
    s.swipe(182, 174, 182, 60)
    s.swipe(58, 174, 150, 174)
    s.check("a swipe over a call neither answers nor declines", "89 01" not in clean(s.log[start:]))
    s.shell("phone call")

    s.shell('phone call "Dana Levi"')
    s.shell("phone link off")
    s.tap(58, 174)
    s.shot("24-call-not-sent")
    s.shell("phone link on")
    log = s.tap(58, 174)
    s.check("a call action that failed can be repeated", "89 01 04 00 4d" in clean(log))


def toasts(s):
    # What the toasts do to the page below them
    s.shell("phone demo")
    s.swipe(*UP)
    s.tap(95, 209)
    s.shell('phone notify Telegram Someone "over the menu"')
    s.swipe(120, 195, 120, 110)
    s.check("a swipe on a toast over a menu deletes nothing", s.holds(4, 2) or s.holds(4, 3))
    s.swipe(*LEFT)
    s.swipe(*DOWN)
    s.shell("phone demo")
    s.swipe(*UP)
    s.tap(145, 209, wait=0.2)
    s.shell('phone notify Telegram Someone "during the undo"')
    s.tap(120, 191)
    s.shot("25-hint-after-undo")
    s.swipe(*DOWN)
    s.shot("26-face-without-the-hint")

    s.swipe(*UP)
    start = len(s.log)
    s.press(145, 209, 0.8)
    s.shot("27-delete-all")
    s.check("holding the bin deletes nothing by itself", "4 notifications" in s.shell("phone list"))
    s.tap(120, 68)
    s.check("delete all", s.holds(0, 0) and re.search(r"^\s+83\s", s.log[start:], re.M))
    s.shot("28-all-clear")
    s.swipe(*DOWN)
    s.shot("44-face-nothing-waits")
    s.check("there is no count when the list is empty",
            not any(s.area("44-face-nothing-waits", 132, 20, 50, 30)))
    s.shell("phone demo")
    s.swipe(*UP)
    start = len(s.log)
    s.press(145, 209, 0.8)
    s.tap(120, 120)
    s.check("clear only the watch",
            s.holds(0, 0) and re.search(r"^\s+8b\s", s.log[start:], re.M))
    s.swipe(*DOWN)

    # A removal that waits for its undo keeps its own meaning
    for y, one, everything in (68, "8a", "83"), (120, "82", "8b"):
        s.shell("phone demo")
        s.swipe(*UP)
        start = len(s.log)
        if one == "8a":
            s.swipe(*UP)
        else:
            s.tap(145, 209)
        s.swipe(170, 191, 70, 191)
        s.press(120, 209, 0.8)
        s.tap(120, y)
        s.check(f"{one} is sent before {everything}",
                re.search(rf"^\s+{one} 01 04 00 01 .*^\s+{everything}\s", s.log[start:], re.M | re.S))
        s.swipe(*DOWN)

    s.shell("phone demo")
    s.swipe(*UP)
    s.tap(95, 209)
    s.tap(120, 95)
    start = len(s.log)
    s.shell("phone replies No Yes")
    s.tap(120, 72)
    s.check("replies that changed close their menu, and none is sent",
            not re.search(r"^\s+88\s", s.log[start:], re.M))
    s.swipe(*DOWN)

    # Opened from the clock: the newest, whatever arrived while it was closed
    s.shell("phone demo")
    s.shell('phone notify Chat Silent "one" 2')
    s.shell('phone notify Chat Newest "two" 2')
    s.swipe(*UP)
    s.check("the list opens on the newest", "read=1 Chat | Newest" in s.shell("phone list"))
    s.swipe(*DOWN)


def nobody_there(s):
    # The screen stays on, and nobody is there
    s.swipe(*DOWN)
    for _ in range(3):
        s.tap(87, 186)
    s.shot("19-screen-always-on")
    s.swipe(*UP)
    s.shell("phone demo")
    s.wait(31)
    s.shell('phone notify Chat First "one"')
    s.shell('phone notify Chat Second "two"')
    s.shell("phone motion")
    out = s.shell("phone list")
    s.check("an alert alone is not reading", "read=0 Chat | First" in out and "read=0 Chat | Second" in out)
    s.shot("20-second-alert")
    s.tap(120, 45)
    out = s.shell("phone list")
    s.check("the page shows the last of two alerts",
          "read=0 Chat | First" in out and "read=1 Chat | Second" in out)
    s.swipe(*DOWN)
    s.shell("phone demo")
    s.wait(31)
    s.shell('phone notify Chat Silent "newer" 2')
    s.shell('phone update 1 "older, and alerts"')
    s.tap(120, 45)
    out = s.shell("phone list")
    s.check("an alert opens what alerted", "read=0 Chat | Silent" in out and "read=1 Chat | Update" in out)
    s.swipe(*DOWN)


def crowded_face(s):
    s.swipe(*UP)
    s.swipe(*DOWN)
    s.shot("41-face-one-was-read")
    s.swipe(*UP)
    s.swipe(*LEFT)
    s.swipe(*DOWN)
    s.shot("45-face-two-were-read")
    two_read = s.holds(3, 1)
    s.shell("phone notify Chat Silent one 2")
    s.shot("42-face-one-more")
    one, two, more = (s.area(n, 48, 20, 144, 30) for n in
                      ("41-face-one-was-read", "45-face-two-were-read", "42-face-one-more"))
    s.check("the count on the face is not of the new ones", two_read and one == two)
    s.check("the count on the face follows the list", s.holds(4, 2) and more != two)

    s.swipe(*DOWN)
    s.tap(60, 82)  # do not disturb
    s.swipe(*UP)
    for i in range(8):
        s.shell(f"phone notify Chat Someone {i}", wait=0.1)
    s.shell("signal weak")
    s.shot("43-face-crowded")
    left, right = (any(s.area("43-face-crowded", x, 20, 12, 30)) for x in (52, 176))
    edges = s.area("43-face-crowded", 48, 20, 3, 30) + s.area("43-face-crowded", 189, 20, 3, 30)
    s.check("all the signs fit in the top of the face",
            s.holds(12, 10) and left and right and not any(edges))


def hebrew_and_long_text(s):
    s.swipe(*UP)
    s.swipe(*LEFT)
    s.swipe(*LEFT)
    s.shot("37-flag")
    s.check("an app without an icon has a dot in the color of its category",
            s.color("37-flag", 88, 24) == ACCENT and s.color("37-flag", 78, 24) == bytes(3))
    s.swipe(*DOWN)
    s.shell("signal weak")
    s.shot("29-weak-signal")
    s.shell("phone language he")
    s.shot("21-face-in-hebrew")
    s.swipe(*DOWN)
    s.shot("30-weak-signal-in-hebrew")
    s.shell("signal good")
    s.tap(60, 82)
    s.shot("22-quick-settings-in-hebrew")
    s.tap(60, 82)
    s.swipe(*UP)
    s.shell("pair 48213")
    s.shot("23-pairing-in-hebrew")
    s.shell("pair")

    s.shell('phone notify WhatsApp Dana hello')
    s.shot("39-icon-and-short-name")
    s.swipe(*DOWN)  # what is open is not replaced by what arrives
    s.shell('phone notify WhatsAppBusinessMessenger Dana hello')
    s.shot("40-icon-and-long-name")
    s.swipe(*DOWN)
    green = s.color("39-icon-and-short-name", 78, 24)
    whole, long = (s.count(n, green) for n in ("39-icon-and-short-name", "40-icon-and-long-name"))
    s.check("the round edge does not cut the icon next to a long name", whole == long > 500)
    title = "A title so long that it takes several lines on the small round screen " * 2
    s.shell(f'phone notify News "{title.strip()}" ""')
    s.shot("31-long-title")
    s.swipe(*UP)
    s.shot("32-long-title-scrolled")
    s.check("swiping up on a long title scrolls and does not delete",
          "News | A title" in s.shell("phone list"))
    s.swipe(*UP)
    s.check("swiping up at the end of a long text deletes",
          "News | A title" not in s.shell("phone list"))


PARTS = [basics, quick_and_media, alerts_and_menus, deletes_and_calls, toasts,
         nobody_there, crowded_face, hebrew_and_long_text]


def clean(log):
    """Joins the bytes of a hexdump that the logger wrapped"""
    rows = re.findall(r"^\s+((?:[0-9a-f]{2}\s+)+)\|", log, re.M)
    return " ".join(" ".join(r.split()) for r in rows)


def run(part, args):
    s = Simulator(args.exe, args.out)
    try:
        part(s)
        s.check(f"the watch is still running after {part.__name__}", s.proc.poll() is None)
        s.check(f"no errors in the log of {part.__name__}",
                not re.search(r"<err>|\[Warn\]|\[Error\]", s.log))
    finally:
        s.close()
        Path(args.out, f"log-{part.__name__}.txt").write_text(s.log)
    return s.failed


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("exe")
    p.add_argument("-o", "--out", default="shots")
    args = p.parse_args()

    with ThreadPoolExecutor(len(PARTS)) as pool:
        failed = list(pool.map(lambda part: run(part, args), PARTS))
    sys.exit(1 if any(failed) else 0)


if __name__ == "__main__":
    main()
