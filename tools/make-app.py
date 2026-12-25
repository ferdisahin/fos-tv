#!/usr/bin/env python3
"""Pack apps for the store, and write its list.

    make-app.py pack   <app folder> <built program> <output folder> [<more files> ...]
    make-app.py list   <store folder> <app folder>=<package> ...  [--base URL]

A logo.png in the app folder (8 bits a channel, up to 256 pixels) goes into app.json and the list.
A package is a plain tar file with app.json and the program. An app with the ability "screen", "cast" or "games" has
the image of its system in place of the program. More files go beside it. The list names each package with its size and
SHA-256, and carries the description, so the store page needs one request only.
"""
import base64, hashlib, io, json, pathlib, sys, tarfile, zlib

OWNER = "https://github.com/ferdisahin/"


def pixels(data):
    """The size and the RGBA pixels of a plain PNG file."""
    at, packed = 8, b""
    while at < len(data):
        size, kind = int.from_bytes(data[at:at + 4], "big"), data[at + 4:at + 8]
        body = data[at + 8:at + 8 + size]
        if kind == b"IHDR": width, height, head = int.from_bytes(body[:4], "big"), int.from_bytes(body[4:8], "big"), body[8:]
        if kind == b"IDAT": packed += body
        at += size + 12
    if head not in (b"\x08\x02\0\0\0", b"\x08\x06\0\0\0") or max(width, height) > 256:
        sys.exit("logo.png has to be RGB or RGBA with 8 bits a channel, not interlaced, and up to 256 pixels")
    step = 4 if head[1] == 6 else 3
    raw, line, out = zlib.decompress(packed), bytearray(width * step), []
    for y in range(height):
        start = y * (width * step + 1)
        kind, above, line = raw[start], line, bytearray(raw[start + 1:start + 1 + width * step])
        for i in range(len(line)):
            a, b, c = line[i - step] if i >= step else 0, above[i], above[i - step] if i >= step else 0
            if kind == 4:
                p = a + b - c
                guess = min((abs(p - a), 0, a), (abs(p - b), 1, b), (abs(p - c), 2, c))[2]
            else: guess = (0, a, b, (a + b) // 2)[kind]
            line[i] = (line[i] + guess) & 255
        for x in range(0, len(line), step): out.append(tuple(line[x:x + step]) + (() if step == 4 else (255,)))
    return width, height, [p if p[3] else (0, 0, 0, 0) for p in out]


def qoi(width, height, picture):
    out = bytearray(b"qoif" + width.to_bytes(4, "big") + height.to_bytes(4, "big") + b"\x04\0")
    table, last, run = [(0, 0, 0, 0)] * 64, (0, 0, 0, 255), 0
    for pixel in picture:
        if pixel == last:
            run += 1
            if run == 62: out.append(0xc0 | 61); run = 0
            continue
        if run: out.append(0xc0 | run - 1); run = 0
        slot = (pixel[0] * 3 + pixel[1] * 5 + pixel[2] * 7 + pixel[3] * 11) % 64
        red, green, blue = ((pixel[i] - last[i] + 128) % 256 - 128 for i in range(3))
        if table[slot] == pixel: out.append(slot)
        elif pixel[3] != last[3]: out += bytes((0xff,) + pixel)
        elif max(red, green, blue) < 2 and min(red, green, blue) > -3: out.append(0x40 | red + 2 << 4 | green + 2 << 2 | blue + 2)
        elif -33 < green < 32 and -9 < red - green < 8 and -9 < blue - green < 8: out += bytes((0x80 | green + 32, red - green + 8 << 4 | blue - green + 8))
        else: out += bytes((0xfe,) + pixel[:3])
        table[slot] = last = pixel
    if run: out.append(0xc0 | run - 1)
    return bytes(out + b"\0\0\0\0\0\0\0\1")


def facts(folder):
    data = json.loads((pathlib.Path(folder) / "app.json").read_text("utf-8"))
    logo = pathlib.Path(folder) / "logo.png"
    if logo.exists(): data["logo"] = base64.b64encode(qoi(*pixels(logo.read_bytes()))).decode().rstrip("=")
    for field in ("id", "version", "format", "name", "summary", "abilities"):
        if field not in data: sys.exit(f"{folder}/app.json has no {field}")
    return data


def pack(folder, program, output, *more):
    data = facts(folder)
    name = pathlib.Path(output) / f"{data['id']}-{data['version']}.tar"
    with tarfile.open(name, "w", format=tarfile.USTAR_FORMAT) as tar:
        for member, content, mode in (("app.json", (json.dumps(data, ensure_ascii=False, indent=2) + "\n").encode(), 0o644),
                                      ("system.img", pathlib.Path(program).read_bytes(), 0o644) if {"screen", "cast", "games"} & set(data["abilities"]) else
                                      ("app", pathlib.Path(program).read_bytes(), 0o755),
                                      *((pathlib.Path(file).name, pathlib.Path(file).read_bytes(), 0o644) for file in more)):
            info = tarfile.TarInfo(member)
            info.size, info.mode = len(content), mode
            tar.addfile(info, io.BytesIO(content))
    print(name)


def catalog(store, entries, base):
    apps = []
    for entry in entries:
        folder, package = entry.split("=", 1)
        data, content = facts(folder), pathlib.Path(package).read_bytes()
        file = pathlib.Path(package).name
        data["url"] = f"{base}{file}" if base else f"{OWNER}fos-app-{data['id']}/releases/download/v{data['version']}/{file}"
        data["size"], data["sha256"] = len(content), hashlib.sha256(content).hexdigest()
        apps.append(data)
    text = json.dumps({"format": 1, "apps": apps}, ensure_ascii=False, indent=2) + "\n"
    (pathlib.Path(store) / "catalog.json").write_text(text, "utf-8")
    print(f"{len(apps)} apps")


if __name__ == "__main__":
    arguments = sys.argv[1:]
    base = ""
    if "--base" in arguments:
        at = arguments.index("--base")
        base = arguments[at + 1]
        del arguments[at:at + 2]
    if len(arguments) >= 4 and arguments[0] == "pack": pack(*arguments[1:])
    elif len(arguments) >= 3 and arguments[0] == "list": catalog(arguments[1], arguments[2:], base)
    else: sys.exit(__doc__)
