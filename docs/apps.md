# Apps

An app is a folder with a description (`app.json`) and a program (`app`). FOS starts the program with one question, reads the answer as JSON from its output, and the program ends. FOS draws everything, so every app looks and moves like the rest of the system, and an app that hangs or crashes never holds up the interface.

## What an app may do

The program runs under a user of its own, without any rights, and with limits for time, memory and files. Its working folder is private and is deleted together with the app. It receives only the settings that the viewer entered for it. It can use the network. This keeps faults of an app away from the system, but it is not a full sandbox: install apps that you trust.

## app.json

| Member | Meaning |
| --- | --- |
| `id` | Lower-case letters, digits and hyphens |
| `version`, `format` | For example `1.0.0`, and `1` for the interface described here. `2` is for apps with the ability `cast`, which need FOS TV 0.9.10, `3` for `history`, which needs 0.9.13, `4` for `disc` and `5` for `games`, which need 0.9.17 |
| `name`, `summary`, `notice` | A text, or an object with `tr`, `en`, `de` and `zh` |
| `icon`, `colors` | `radio`, `film`, `music`, `tv`, `subtitles`, `server`, `globe`, `star`, `play`, `cast`, `disc` or `game`, and two colours for the tile. Without a `logo`, FOS TV 0.9.9 and later show dull colours brighter |
| `logo` | Made by `make-app.py` from a `logo.png` beside `app.json` (up to 256 pixels, transparent). Without it the icon is shown |
| `abilities` | `browse` (pages), `films` (details of films), `sets` (together with `films`: the answer about a film may have `"set": {"id", "name", "poster"}`, the series it belongs to; used from FOS TV 0.9.18, ignored before), `subtitles`, `check` (try the settings), `screen` (draws its own pictures, see below), `cast` (receives the screen of another device), `history` (records what was watched in an account), `disc` (reads DVDs, Blu-ray discs and the like), `games` (runs games, see below) |
| `settings` | Up to four fields with `id`, `name`, `hint`, `secret`, `required` and `limit` |

## Questions

The question is the first argument. The input is a JSON object with `language`, `version`, `settings` and more members for each question. An app that cannot answer prints `{"error":"unreachable"}`, `"refused"`, `"busy"`, `"quota"` or `"inactive"`.

`browse` gets a `path` (empty for the first page), the `country`, and a `query` for a search. It answers with a page:

```json
{"title": "Radio", "search": "Find a Station", "sections": [
  {"title": "Popular", "items": [
    {"kind": "audio", "title": "A Station", "detail": "Jazz", "url": "https://…", "picture": "https://…"},
    {"kind": "folder", "title": "Jazz", "path": "genre/jazz"}]}]}
```

Kinds that FOS does not know are left out, so an app can use later ones. Only `http` and `https` addresses are accepted.

`sdk/fos_app.h` has the frame of a program in C, with requests over HTTPS and JSON. The [radio app](https://github.com/ferdisahin/fos-app-radio) is a complete example.

## Apps that record what was watched

An app with the ability `history` connects an account of the viewer. FOS keeps the account, one for each profile, and passes it with each question; the app stores nothing.

| Question | Input | Answer |
|---|---|---|
| `connect` | | `code` and `address` to show, `device` for the next question, `interval` and `expires` in seconds |
| `wait` | `device` | `{"waiting":true}`, with `"slower":true` when asked too often, or `account`, a text without line breaks that only the app understands |
| `watched` | `account`, `items` with `kind` (`film`, `series`), `name`, `other`, `year`, `season`, `episode`, `tmdb` (0 when unknown), `at` (seconds since 1970, 0 when unknown), `again` | `sent`, the number of recorded items |
| `leave` | `account` | `{}`, after the access was ended |

Any answer, also an error, can have a new `account`, which replaces the old one. `refused` means that the viewer has to connect again. `again` marks an item that was sent before without an answer, so the app has to look whether it had arrived. FOS sends up to five items at once and repeats what failed.

## Apps that read discs

An app with the ability `disc` is the engine behind the pages for discs, such as [Player](https://github.com/ferdisahin/fos-app-player). FOS watches the drives, asks what to do, plays, chooses names and folders, and shows the progress. The app reads the disc. Another app with the same commands can take its place, for other media or with other libraries.

FOS starts it as a user without rights. Descriptor 3 is the disc or image, open for reading only, and descriptor 4 the file to write or a pipe for notes. The app never gets the path of the target.

| Command | What it does |
|---|---|
| `probe PATH` | Prints JSON: `kind` (`dvd`, `bluray`, `audio`, `data` or `none`), `label`, `protected` (empty when it is not), `megabytes`, `mark` (tells discs apart), `series`, `main` and `titles` with `number`, `name`, `seconds`, `megabytes`, `chapters`, `chosen`, `width`, `height`, `sounds` and `subtitles` |
| `play NUMBER MS PATH` | Writes the title from that moment on to the standard output as Matroska, and `start SECONDS` with the real start to descriptor 4 |
| `copy NUMBER NAME PATH` | Writes the title into descriptor 4, a film as Matroska and a track of a CD as FLAC |
| `image PATH` | Writes the whole disc into descriptor 4 |

`PATH` is only needed for audio CDs. While it copies, the app prints `P 0.1234` for the progress, and at the end `OK` or `E` with `damaged`, `protected`, `full` or `failed`. FOS ends it with a signal when the viewer cancels, and removes the unfinished file itself.

An app must report protected discs and must not remove the protection. FOS shows a message for them and offers neither playing nor copying.

## Apps that draw

An app with the ability `screen`, such as the [browser](https://github.com/ferdisahin/fos-app-browser), keeps running and draws its own pictures. Its package has a `system.img` (squashfs, zstd) instead of `app`: a small system of its own with everything the program needs, and the program at `/usr/bin/fos-screen`. FOS mounts it without unpacking it.

The program sees nothing but that image, a private folder at `/data`, the graphics processor and the video decoder. It has its own user, processes and temporary files, and reaches neither the files of the device nor the remote control, the screen or the sound output. It does have the network. It hands over finished pictures and sound through sockets, and FOS puts its menus above them. `sdk/fos_screen.h` describes the packets. The words that FOS and the program exchange belong to one app each: the ability `screen` to the browser, `cast` to [FOS Cast](https://github.com/ferdisahin/fos-app-cast), and `games` to the [Game Center](https://github.com/ferdisahin/fos-app-games). For Android and Windows, FOS makes the Wi-Fi Direct connection itself (`shell/direct.h`), because an app has no access to the Wi-Fi, and tells the app the address of the device. Another app of this kind needs some work in the interface as well.

Pictures can be RGB, or the YUV pictures of the video decoder as they are (`YU12`, `NV12`). `ScreenColors` after the planes tells their matrix and range.

An app for a single site names it in `app.json` as `address`, with `http` or `https`. FOS then opens it at once in full screen, without the first page, the address and the menu of the browser, and passes the arrow keys, OK, Back and the media keys on as `SCREEN_KEY`. The app ends itself when the viewer leaves the site.

A package can have up to 400 MB. It is stored on the data partition and removed completely with the app.

## The store

The store is one file, `catalog.json` in [fos-store](https://github.com/ferdisahin/fos-store). It has the description, address, size and SHA-256 of each package. FOS downloads a package over HTTPS and installs it only if size and SHA-256 match. Packages are not signed separately.

```
make app && make test
tools/make-app.py pack ../fos-app-radio ../fos-app-radio/app out/
tools/make-app.py list ../fos-store ../fos-app-radio=out/radio-1.0.0.tar
```

A package may have more files beside the program, named at the end of `pack`, such as `covers.txt` of the Game Center.

To try a package on a device before it is published, put it and the `catalog.json` into `/var/lib/fos/store` as root. FOS looks there when the address does not answer.
