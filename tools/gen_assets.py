#!/usr/bin/env python3
"""Generate the FM Radio app icon (256x256) and four 320x170 store screenshots.

Run from the repository root:  python3 tools/gen_assets.py
"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
ICON = ROOT / "share" / "images" / "fmradio.png"
SHOTS = ROOT / "store" / "screenshots"

BG     = (10, 16, 30)
PANEL  = (19, 28, 48)
PANEL2 = (34, 48, 78)
BORDER = (42, 58, 92)
TXT    = (238, 243, 250)
DIM    = (141, 155, 184)
FAINT  = (91, 106, 136)
CYAN   = (53, 214, 232)
AMBER  = (251, 188, 74)
GREEN  = (62, 220, 151)
RED    = (248, 113, 113)
SLATE  = (100, 116, 139)

FONT_B = "C:/Windows/Fonts/arialbd.ttf"
FONT_R = "C:/Windows/Fonts/arial.ttf"


def font(path, size):
    return ImageFont.truetype(path, size)


def text_center(draw, y, s, f, fill, w=320):
    box = draw.textbbox((0, 0), s, font=f)
    tw = box[2] - box[0]
    draw.text(((w - tw) / 2, y), s, font=f, fill=fill)


def draw_header(img, mode, chip, chip_col):
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, 319, 21], fill=PANEL)
    d.rectangle([0, 21, 319, 22], fill=BORDER)
    d.rounded_rectangle([6, 3, 32, 18], radius=4, fill=CYAN)
    d.text((10, 4), "FM", font=font(FONT_B, 12), fill=BG)
    d.text((38, 5), mode, font=font(FONT_R, 12), fill=DIM)
    f = font(FONT_B, 11)
    box = d.textbbox((0, 0), chip, font=f)
    cw = box[2] - box[0] + 10
    cx = 320 - 6 - cw
    d.rounded_rectangle([cx, 3, cx + cw, 18], radius=4, fill=chip_col)
    d.text((cx + 5, 4), chip, font=f, fill=BG)


def ruler(d, freq):
    x0, x1, y = 16, 304, 92
    d.rectangle([x0, y, x1, y + 3], fill=PANEL2)
    for f in range(90, 109, 5):
        tx = x0 + int((f - 87.5) / (108.0 - 87.5) * (x1 - x0))
        d.line([tx, y, tx, y + 3], fill=BORDER)
    t = (freq - 87.5) / (108.0 - 87.5)
    mx = x0 + int(t * (x1 - x0))
    d.rectangle([mx - 2, y - 4, mx + 1, y + 7], fill=CYAN)


def shot_main(path, freq, name, mode, chip, chip_col, sig, idx, total, footer):
    img = Image.new("RGB", (320, 170), BG)
    d = ImageDraw.Draw(img)
    draw_header(img, mode, chip, chip_col)

    big = font(FONT_B, 34)
    d.text((0, 26), f"{freq:.2f}", font=big, fill=TXT)
    # center the frequency + MHz label as one block
    fb = d.textbbox((0, 0), f"{freq:.2f}", font=big)
    wf = fb[2] - fb[0]
    mf = font(FONT_B, 13)
    mb = d.textbbox((0, 0), "MHz", font=mf)
    wu = mb[2] - mb[0]
    x0 = (320 - (wf + 6 + wu)) / 2
    d.rectangle([0, 24, 319, 62], fill=BG)
    d.text((x0, 26), f"{freq:.2f}", font=big, fill=TXT)
    d.text((x0 + wf + 6, 44), "MHz", font=mf, fill=CYAN)

    text_center(d, 66, name, font(FONT_B, 13), AMBER)
    ruler(d, freq)

    col = GREEN if sig >= 60 else (AMBER if sig >= 35 else RED)
    d.rounded_rectangle([14, 104, 78, 110], radius=3, fill=PANEL2)
    fw = max(4, int(64 * sig / 100))
    d.rounded_rectangle([14, 104, 14 + fw, 110], radius=3, fill=col)
    d.text((84, 103), f"SIG {sig}%", font=font(FONT_B, 11), fill=col)
    idx_s = f"{idx}/{total}"
    ib = d.textbbox((0, 0), idx_s, font=font(FONT_R, 11))
    d.text((306 - (ib[2] - ib[0]), 103), idx_s, font=font(FONT_R, 11), fill=TXT)

    d.rectangle([0, 139, 319, 140], fill=BORDER)
    d.rectangle([0, 140, 319, 169], fill=PANEL)
    text_center(d, 148, footer, font(FONT_R, 11), DIM)
    img.save(path)


def shot_scan(path, freq, found, progress):
    img = Image.new("RGB", (320, 170), BG)
    d = ImageDraw.Draw(img)
    d.text((12, 8), "SCANNING", font=font(FONT_B, 12), fill=CYAN)
    s = f"FOUND {found}"
    b = d.textbbox((0, 0), s, font=font(FONT_B, 12))
    d.text((308 - (b[2] - b[0]), 8), s, font=font(FONT_B, 12), fill=AMBER)

    text_center(d, 40, f"{freq:.2f}", font(FONT_B, 34), TXT)
    text_center(d, 76, "MHz", font(FONT_B, 12), CYAN)

    d.rounded_rectangle([16, 100, 304, 106], radius=3, fill=PANEL2)
    fw = max(4, int(288 * progress))
    d.rounded_rectangle([16, 100, 16 + fw, 106], radius=3, fill=CYAN)
    text_center(d, 114, f"{int(progress * 100)}%", font(FONT_R, 11), DIM)
    text_center(d, 146, "DEL : stop scanning", font(FONT_R, 11), FAINT)
    img.save(path)


def shot_entry(path, entry):
    img = Image.new("RGB", (320, 170), BG)
    draw_header(img, "SAVED", "STEREO", GREEN)
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([14, 26, 306, 114], radius=8, fill=PANEL)
    d.rectangle([14, 26, 306, 27], fill=CYAN)
    d.rectangle([14, 113, 306, 114], fill=CYAN)
    text_center(d, 32, "TUNE FREQUENCY", font(FONT_B, 12), CYAN)
    text_center(d, 60, f"{entry}_", font(FONT_B, 32), TXT)
    text_center(d, 98, "ENT ok  DEL back  ESC exit", font(FONT_R, 11), DIM)
    img.save(path)


def make_icon():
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

    f = font(FONT_B, 58)
    b = d.textbbox((0, 0), "FM", font=f)
    d.text(((size - (b[2] - b[0])) / 2, 150), "FM", font=f, fill=TXT)

    # frequency ticks along the bottom
    for x in range(36, 220, 22):
        d.rectangle([x, 220, x + 8, 226], fill=PANEL2)
    d.rectangle([120, 216, 128, 230], fill=CYAN)

    ICON.parent.mkdir(parents=True, exist_ok=True)
    img.save(ICON)


def main():
    SHOTS.mkdir(parents=True, exist_ok=True)
    make_icon()

    shot_main(SHOTS / "01-main.png", 97.50, "Music Radio", "SAVED",
              "STEREO", GREEN, 80, 3, 8,
              "/ , list   [ ] seek   d save")
    shot_scan(SHOTS / "02-scan.png", 101.30, 5, 0.62)
    shot_entry(SHOTS / "03-entry.png", "103.")
    shot_main(SHOTS / "04-preset.png", 99.30, "News Radio", "SAVED",
              "MONO", AMBER, 45, 2, 3, "Saved 99.30")

    print("icon:", ICON)
    for p in sorted(SHOTS.glob("*.png")):
        print("shot:", p)


if __name__ == "__main__":
    main()
