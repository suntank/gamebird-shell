#!/usr/bin/env python3
"""Verify and arrange the untouched 240x240 captures from console_art_test.

From the checkout, run:
  ./build/console_art_test build/carousel
  python3 tools/console_art_sheet.py build/carousel
"""

import argparse
import csv
from hashlib import sha256
from pathlib import Path
import struct

from PIL import Image, ImageDraw, ImageFont

from kit.console_art import ICONS


def frame(folder, name):
    """Verify PPM expansion against the native RGB565 bytes before display."""
    raw = (folder / f"{name}.rgb565").read_bytes()
    if len(raw) != 240 * 240 * 2:
        raise ValueError(f"{name} has an unexpected frame size")
    expanded = bytearray()
    for (p,) in struct.iter_unpack("<H", raw):
        expanded.extend(((p >> 11) * 255 // 31, (p >> 5 & 63) * 255 // 63, (p & 31) * 255 // 31))
    with Image.open(folder / f"{name}.ppm") as image:
        if image.size != (240, 240) or image.tobytes() != expanded:
            raise ValueError(f"{name} preview differs from the framebuffer")
        return image.copy()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    folder = parser.parse_args().directory
    source = Path(__file__).resolve().parents[1] / "assets/system-art"
    for name, digest in ICONS.items():
        if sha256((source / name).read_bytes()).hexdigest() != digest:
            parser.error(f"Artwork mismatch for {name}")
    with (folder / "geometry.tsv").open() as report:
        cards = list(csv.DictReader(report, delimiter="\t"))
    if len(cards) != 9 or {c["id"] for c in cards} != {"apps"} | {p[:-9] for p in ICONS}:
        parser.error("Expected GAMEBIRD plus all eight console frames")
    frame(folder, "apps-embedded")
    # Native pixels only. Labels and spacing sit entirely outside the screens.
    gap, label = 16, 28
    sheet = Image.new("RGB", (3 * 240 + 4 * gap, 3 * (240 + label) + 4 * gap), "#091526")
    draw = ImageDraw.Draw(sheet)
    try:
        font = ImageFont.truetype("DejaVuSans-Bold.ttf", 13)
    except OSError:
        font = ImageFont.load_default()
    for i, card in enumerate(cards):
        x = gap + (i % 3) * (240 + gap)
        y = gap + (i // 3) * (240 + label + gap)
        draw.text((x, y + 4), f"{i + 1:02d}", font=font, fill="#75d9f0")
        draw.text((x + 28, y + 4), card["name"], font=font, fill="#eef6ff")
        sheet.paste(frame(folder, card["id"]), (x, y + label))
    sheet.save(folder / "carousel.png")
    print("PASS eight approved source hashes, ten RGB565 captures, nine native-size carousel tiles")


if __name__ == "__main__":
    main()
