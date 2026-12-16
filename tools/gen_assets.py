#!/usr/bin/env python3
"""Generate the FM Radio app icon (256x256) and capture the four 320x170 store
screenshots from the real host renderer.

Run from the repository root after `make host`:
    python3 tools/gen_assets.py
"""
import os
import subprocess
import tempfile
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
ICON = ROOT / "share" / "images" / "fmradio.png"
SHOTS = ROOT / "store" / "screenshots"
HOST = ROOT / "build" / "fmradio-host"

BG     = (8, 13, 24)
PANEL2 = (34, 48, 78)
CYAN   = (53, 214, 232)
AMBER  = (251, 188, 74)
FAINT  = (78, 92, 120)
TXT    = (238, 243, 250)


def _find_font(names):
    candidates = []
    for n in names:
        candidates += [f"C:/Windows/Fonts/{n}", f"/usr/share/fonts/truetype/dejavu/{n}"]
    for c in candidates:
        if os.path.exists(c):
            return c
    return None


def make_icon():
    path_b = _find_font(["arialbd.ttf", "DejaVuSans-Bold.ttf"])
    if path_b is None:
        print("icon: skipped (no bold font found)")
        return
    size = 256
    img = Image.new("RGB", (size, size), BG)
    d = ImageDraw.Draw(img)

    # broadcast waves
    cx, cy = 128, 150
    for i, r in enumerate((34, 58, 82)):
        col = CYAN if i < 2 else FAINT
        d.arc([cx - r, cy - r, cx + r, cy + r], start=210, end=330,
              fill=col, width=10 - i * 2)

    # antenna dot and stem
    d.line([cx, cy, cx, 92], fill=CYAN, width=8)
    d.ellipse([cx - 10, 82, cx + 10, 102], fill=AMBER)

    f = ImageFont.truetype(path_b, 58)
    b = d.textbbox((0, 0), "FM", font=f)
    d.text(((size - (b[2] - b[0])) / 2, 150), "FM", font=f, fill=TXT)

    for x in range(36, 220, 22):
        d.rectangle([x, 220, x + 8, 226], fill=PANEL2)
    d.rectangle([120, 216, 128, 230], fill=CYAN)

    ICON.parent.mkdir(parents=True, exist_ok=True)
    img.save(ICON)


def capture_shots():
    if not HOST.exists():
        raise SystemExit("build/fmradio-host not found - run `make host` first")
    SHOTS.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as td:
        sta = Path(td) / "RadioSta.txt"
        sta.write_text("97.50,News Radio\n99.30,Music Radio\n103.60,Traffic Radio\n", encoding="utf-8")
        for demo, out in (("main", "01-main.png"), ("scan", "02-scan.png"),
                          ("entry", "03-entry.png"), ("menu", "04-sound.png")):
            ppm = Path(td) / f"{demo}.ppm"
            subprocess.run([str(HOST), "--fb", "none", "--stations", str(sta),
                            "--no-scan", "--demo", demo, "--shot", str(ppm)],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
            Image.open(ppm).convert("RGB").save(SHOTS / out)
            print("shot:", SHOTS / out)


def main():
    make_icon()
    capture_shots()


if __name__ == "__main__":
    main()
