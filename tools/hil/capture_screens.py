#!/usr/bin/env python3
"""Reference captures of every screen in every theme, from a running board over HTTP.

GUI refactor stage 0 (architecture/gui-lvgl/03-migration-roadmap.md): the set later stages are compared against for
theme character. For each theme it shows every page of the ring (/page), every app (/cmd app), every on-device settings
item (/cmd menu), every weather sky (/cmd sky) and the system pages (/text, /page info), reads GET /screen and writes a
PNG to <out>/<theme>/<name>.png. Pages that animate get three captures one second apart (<name>-1.png .. -3.png).
<out>/index.json records the firmware version, board revision, date and what was captured.

Only HTTP is used: opening the board's USB serial port resets it. The script reads /cmd state and /status first and
puts the theme, the page and the sky back at the end. It does not start the radio, an alarm or a timer, so the radio
and timer pages show their idle state. Visiting a page can mark its first-visit hint as seen (NVS gadget/hints2);
the index records hints_seen before and after.

  python3 tools/hil/capture_screens.py --host 192.168.1.14 [--out architecture/gui-lvgl/reference] [--themes vfd,c64]

Exit status 0 when every capture succeeded, 1 otherwise (each failure is listed).
"""

import argparse
import datetime
import json
import struct
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import zlib
from pathlib import Path

W, H = 640, 172
FRAME_BYTES = W * H * 2

THEMES = ["vfd", "c64", "amiga", "atari"]
# The ring and the menus, as named by /page (core/net.cpp MODE_NAMES). "message", "image" and "app" are reached
# through /text, /image and /cmd app instead.
PAGES = ["clock", "info", "aquarium", "aquarium-night", "radio", "weather", "timer", "snow", "fire", "sea", "study",
         "wave", "lava", "hourglass", "settings", "tools", "play"]
# Pages that draw on a frame period below one second (Gadget.cpp Gadget_FrameMs): three captures each.
ANIMATED = {"clock", "aquarium", "aquarium-night", "radio", "weather", "snow", "fire", "sea", "study", "wave", "lava",
            "hourglass"}
APPS = ["level", "coin", "breathe", "score", "lamp", "fener", "blackjack", "runner"]
ANIMATED_APPS = {"level", "coin", "breathe", "lamp", "fener", "runner"}
SETTINGS_ITEMS = 13  # SettingsUi.cpp Item, THEME .. ABOUT
SKIES = [str(i) for i in range(1, 10)] + [f"{i}n" for i in range(1, 10)]
SETTLE_S = 1.2  # after a switch: the next frame period plus the push


class Board:
    def __init__(self, host, timeout=10):
        self.base = f"http://{host}"
        self.timeout = timeout

    def _req(self, path, data=None, headers=None):
        body = urllib.parse.urlencode(data).encode() if isinstance(data, dict) else data
        req = urllib.request.Request(self.base + path, data=body, headers=headers or {})
        with urllib.request.urlopen(req, timeout=self.timeout) as r:
            return r.status, r.read()

    def get_json(self, path):
        return json.loads(self._req(path)[1].decode())

    def cmd(self, name, arg=""):
        return self._req("/cmd", {"name": name, "arg": arg})[1].decode(errors="replace")

    def page(self, name):
        return self._req("/page", {"name": name})

    def text(self, text, title):
        return self._req("/text", {"text": text, "title": title})

    def screen(self):
        status, data = self._req("/screen")
        if status != 200 or len(data) != FRAME_BYTES:
            raise RuntimeError(f"/screen: status {status}, {len(data)} bytes")
        return data


def png_from_rgb565(frame):
    """RGB565 little endian, row major -> PNG bytes (8-bit RGB, no external library)."""
    raw = bytearray()
    for y in range(H):
        raw.append(0)  # filter: none
        row = frame[y * W * 2:(y + 1) * W * 2]
        for (v,) in struct.iter_unpack("<H", row):
            r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
            raw += bytes(((r * 527 + 23) >> 6, (g * 259 + 33) >> 6, (b * 527 + 23) >> 6))

    def chunk(kind, payload):
        c = struct.pack(">I", len(payload)) + kind + payload
        return c + struct.pack(">I", zlib.crc32(kind + payload) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--host", required=True, help="board address, e.g. 192.168.1.14 or phosphor-1a2b.local")
    ap.add_argument("--out", default="architecture/gui-lvgl/reference")
    ap.add_argument("--themes", default=",".join(THEMES))
    ap.add_argument("--board-rev-note", default="", help="free text for the index, e.g. 'V2, USB powered'")
    args = ap.parse_args()

    b = Board(args.host)
    out = Path(args.out)
    status = b.get_json("/status")
    before = json.loads(b.cmd("state"))
    hints_before = json.loads(b.cmd("hints")).get("hints_seen")
    index = {
        "firmware": status.get("fw"), "board_rev": status.get("board_rev"), "model": status.get("model"),
        "note": args.board_rev_note, "date": datetime.datetime.now().astimezone().isoformat(timespec="seconds"),
        "hints_seen_before": hints_before, "captures": [], "failures": [],
    }
    failures = index["failures"]

    def grab(theme, name, frames=1):
        for k in range(frames):
            if k:
                time.sleep(1.0)
            file = f"{name}-{k + 1}.png" if frames > 1 else f"{name}.png"
            try:
                data = b.screen()
                (out / theme).mkdir(parents=True, exist_ok=True)
                (out / theme / file).write_bytes(png_from_rgb565(data))
                index["captures"].append(f"{theme}/{file}")
            except (OSError, RuntimeError, urllib.error.URLError) as e:
                failures.append(f"{theme}/{file}: {e}")
                print(f"FAIL {theme}/{file}: {e}", file=sys.stderr)

    try:
        for theme in [t for t in args.themes.split(",") if t]:
            b.cmd("theme", theme)
            time.sleep(SETTLE_S)
            for p in PAGES:
                b.page(p)
                time.sleep(SETTLE_S)
                grab(theme, p, 3 if p in ANIMATED else 1)
            for a in APPS:
                b.cmd("app", a)
                time.sleep(SETTLE_S)
                grab(theme, f"app-{a}", 3 if a in ANIMATED_APPS else 1)
            b.cmd("app", "close")
            for i in range(SETTINGS_ITEMS):
                b.cmd("menu", str(i))
                time.sleep(SETTLE_S)
                grab(theme, f"menu-{i:02d}")
            b.page("weather")
            for s in SKIES:
                b.cmd("sky", s)
                time.sleep(SETTLE_S)
                grab(theme, f"sky-{s}")
            b.cmd("sky", "-1")
            b.text("Reference capture: a message page with two lines of text.", "Phosphor")
            time.sleep(SETTLE_S)
            grab(theme, "message")
    finally:
        # put back what the board showed before
        b.cmd("sky", "-1")
        b.cmd("app", "close")
        b.cmd("theme", before.get("theme", ""))
        b.page(status.get("mode", "clock"))
        index["hints_seen_after"] = json.loads(b.cmd("hints")).get("hints_seen")
        out.mkdir(parents=True, exist_ok=True)
        (out / "index.json").write_text(json.dumps(index, indent=1) + "\n")

    print(f"{len(index['captures'])} captures, {len(failures)} failures -> {out}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
