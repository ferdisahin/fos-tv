#!/usr/bin/env python3
"""Build the embedded home screen assets: a QOI wallpaper and subset Inter fonts."""
import subprocess
import sys
from pathlib import Path
from PIL import Image

SIZE = (1280, 720)
UNICODES = "U+0020-024F,U+02C6-02DD,U+0300-036F,U+0370-052F,U+1E00-1EFF,U+2010-2044,U+20A0-20BF,U+2116,U+2122,U+2190-2193,U+2212,U+00D7,U+FB01-FB02"


def qoi(image):
    width, height = image.size
    out = bytearray(b"qoif" + width.to_bytes(4, "big") + height.to_bytes(4, "big") + b"\x03\x00")
    data = image.tobytes()
    table = [None] * 64
    previous, run = (0, 0, 0), 0
    for offset in range(0, len(data), 3):
        pixel = tuple(data[offset:offset + 3])
        if pixel == previous:
            run += 1
            if run == 62:
                out.append(0xC0 | run - 1)
                run = 0
            continue
        if run:
            out.append(0xC0 | run - 1)
            run = 0
        r, g, b = pixel
        slot = (r * 3 + g * 5 + b * 7 + 255 * 11) % 64
        if table[slot] == pixel:
            out.append(slot)
        else:
            table[slot] = pixel
            dr, dg, db = ((c - p + 128) % 256 - 128 for c, p in zip(pixel, previous))
            if all(-2 <= d <= 1 for d in (dr, dg, db)):
                out.append(0x40 | dr + 2 << 4 | dg + 2 << 2 | db + 2)
            elif -32 <= dg <= 31 and -8 <= dr - dg <= 7 and -8 <= db - dg <= 7:
                out += bytes((0x80 | dg + 32, dr - dg + 8 << 4 | db - dg + 8))
            else:
                out += bytes((0xFE, r, g, b))
        previous = pixel
    if run:
        out.append(0xC0 | run - 1)
    return bytes(out + b"\0" * 7 + b"\x01")


def main():
    if len(sys.argv) != 4:
        sys.exit("Usage: make-assets.py wallpaper.png inter-font-directory output-directory")
    source, fonts, output = map(Path, sys.argv[1:])
    image = Image.open(source).convert("RGB")
    if image.size != SIZE:
        sys.exit("The wallpaper must be %d x %d pixels." % SIZE)
    (output / "wallpaper.qoi").write_bytes(qoi(image))
    for name, target in (("Inter-Regular", "text"), ("Inter-SemiBold", "strong"), ("InterDisplay-Bold", "display")):
        subprocess.run([sys.executable, "-m", "fontTools.subset", str(fonts / f"{name}.otf"), f"--unicodes={UNICODES}",
                        "--layout-features=kern,mark,mkmk,ccmp,locl,tnum", f"--output-file={output / target}.otf"], check=True)


if __name__ == "__main__":
    main()
