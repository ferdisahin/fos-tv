#!/usr/bin/env python3
"""Pack apps for the store, and write its list.

    make-app.py pack   <app folder> <built program> <output folder>
    make-app.py list   <store folder> <app folder>=<package> ...  [--base URL]

A package is a plain tar file with app.json and the program. The list names each package with its size and
SHA-256, and carries the description, so the store page needs one request only.
"""
import hashlib, io, json, pathlib, sys, tarfile

OWNER = "https://github.com/ferdisahin/"


def facts(folder):
    data = json.loads((pathlib.Path(folder) / "app.json").read_text("utf-8"))
    for field in ("id", "version", "format", "name", "summary", "abilities"):
        if field not in data: sys.exit(f"{folder}/app.json has no {field}")
    return data


def pack(folder, program, output):
    data = facts(folder)
    name = pathlib.Path(output) / f"{data['id']}-{data['version']}.tar"
    with tarfile.open(name, "w", format=tarfile.USTAR_FORMAT) as tar:
        for member, content, mode in (("app.json", (pathlib.Path(folder) / "app.json").read_bytes(), 0o644),
                                      ("app", pathlib.Path(program).read_bytes(), 0o755)):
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
    if len(arguments) == 4 and arguments[0] == "pack": pack(*arguments[1:])
    elif len(arguments) >= 3 and arguments[0] == "list": catalog(arguments[1], arguments[2:], base)
    else: sys.exit(__doc__)
