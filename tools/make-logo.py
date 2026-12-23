#!/usr/bin/env python3
"""Draw the logo of the start screen: a sunrise plate with a play sign and the words "fos TV" on black."""
import importlib.util
import math
import sys
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw, ImageFont, ImageFilter

HERE = Path(__file__).resolve().parent
SIZE = (1360, 560)  # For a screen of 3840 x 2160. Every other size is scaled down from it.
FINE = 3


def main():
    spec = importlib.util.spec_from_file_location("assets", HERE / "make-assets.py")
    assets = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(assets)
    folder = HERE.parent / "shell" / "assets"
    width, height = SIZE[0] * FINE, SIZE[1] * FINE
    big = ImageFont.truetype(str(folder / "display.otf"), 262 * FINE)
    small = ImageFont.truetype(str(folder / "strong.otf"), 212 * FINE)
    plate, gap, space = 268 * FINE, 74 * FINE, 46 * FINE
    fos, tv = big.getlength("fos"), small.getlength("TV")
    left, middle = (width - plate - gap - fos - space - tv) / 2, height // 2
    top = middle - plate // 2
    x = int(left)

    image = Image.new("RGB", (width, height))
    # A soft light behind the plate.
    glow = Image.new("L", (width // 12, height // 12))
    ImageDraw.Draw(glow).rounded_rectangle([v / 12 for v in (x, top, x + plate, top + plate)], plate / 40, fill=120)
    glow = glow.filter(ImageFilter.GaussianBlur(14)).resize((width, height), Image.BICUBIC)
    image.paste(Image.new("RGB", (width, height), (150, 62, 34)), (0, 0), glow)

    shade = Image.new("RGB", (1, 256))
    for y in range(256):
        shade.putpixel((0, y), tuple(round(a + (b - a) * y / 255) for a, b in zip((255, 190, 92), (238, 84, 58))))
    mask = Image.new("L", (width, height))
    ImageDraw.Draw(mask).rounded_rectangle((x, top, x + plate, top + plate), plate * 0.29, fill=255)
    colour = Image.new("RGB", (width, height))
    colour.paste(shade.resize((plate + 1, plate + 1), Image.BICUBIC), (x, top))
    image.paste(colour, (0, 0), mask)

    # The play sign: a triangle with round corners.
    sign = Image.new("L", (width, height))
    draw = ImageDraw.Draw(sign)
    unit, cx, cy = plate / 48 * 0.62, x + plate / 2 + plate * 0.015, middle
    points = [(cx + px * unit, cy + py * unit) for px, py in ((-9, -15.6), (18, 0), (-9, 15.6))]
    draw.polygon(points, fill=255)
    for a, b in zip(points, points[1:] + points[:1]):
        length = math.dist(a, b)
        dx, dy = (b[1] - a[1]) / length * 3 * unit, (a[0] - b[0]) / length * 3 * unit
        draw.polygon([(a[0] - dx, a[1] - dy), (a[0] + dx, a[1] + dy), (b[0] + dx, b[1] + dy), (b[0] - dx, b[1] - dy)], fill=255)
    for px, py in points:
        draw.ellipse((px - 3 * unit, py - 3 * unit, px + 3 * unit, py + 3 * unit), fill=255)
    image.paste((255, 255, 255), (0, 0), sign)

    draw = ImageDraw.Draw(image)
    base = middle + 92 * FINE
    draw.text((x + plate + gap, base), "fos", font=big, fill=(248, 248, 250), anchor="ls")
    draw.text((x + plate + gap + fos + space, base), "TV", font=small, fill=(255, 176, 96), anchor="ls")

    image = image.resize(SIZE, Image.LANCZOS)
    # The edge must be exactly black, or the picture shows as a box.
    fade = Image.new("L", SIZE)
    ImageDraw.Draw(fade).rectangle((24, 24, SIZE[0] - 25, SIZE[1] - 25), fill=255)
    fade = fade.filter(ImageFilter.GaussianBlur(8))
    ImageDraw.Draw(fade).rectangle((0, 0, SIZE[0] - 1, SIZE[1] - 1), outline=0, width=2)
    image = ImageChops.multiply(image, fade.convert("RGB"))
    (folder / "logo.qoi").write_bytes(assets.qoi(image))
    if len(sys.argv) > 1:
        image.save(sys.argv[1])


if __name__ == "__main__":
    main()
