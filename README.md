# FOS TV

A small Linux TV operating system for the Raspberry Pi 4. It starts in seconds, moves smoothly and plays films, live TV, radio and discs. The interface is written in C with SDL2, GStreamer plays the media, and no desktop runs underneath.

I started FOS because I wanted a TV system that could run on inexpensive hardware and still feel responsive.

![FOS TV home screen with its apps](docs/screenshots/fos-0.9.17-home.png)

**Status:** an early development version. Finished images are on the [releases page](https://github.com/ferdisahin/fos-tv/releases). The source in this branch is version 0.9.18.

[What it does](#what-it-does) · [Install](#install) · [Pictures](#pictures) · [Documentation](#documentation) · [Known limits](#known-limits) · [Licence](#licence)

## What it does

| | |
| --- | --- |
| **Films and series** | A library from the device, USB drives and network folders (SMB), with posters, summaries, cast, genres, film series, seasons and episodes |
| **Playback** | Up to 4K HEVC with HDR10, subtitles, a choice of sound language, 5.1 sound, skipping the intro, and going on where you stopped |
| **Live TV** | About 1,800 free channels from 132 countries and your own M3U lists, with a programme guide, pause and recording |
| **Discs** | Plays and copies DVD, Blu-ray, audio CD and ISO with the Player app. Protected discs are not opened |
| **Apps** | Browser, Player, Game Center, Radio, FOS Cast (AirPlay and Miracast), TMDB, OpenSubtitles and Trakt from a store |
| **Music** | A full-screen app with playlists, covers and lyrics, that keeps playing in the menus |
| **Photos** | Albums, slideshows and a screen saver |
| **Profiles** | Up to six, with a child lock |
| **Control** | Bluetooth and USB remotes, a keyboard, or a phone after scanning a code. The screen keyboard follows the language |
| **Interface** | Turkish, English, German and Chinese, with a dark and a light look |

The [guide](docs/guide.md) describes each part, including what it sends over the internet.

## Install

You need a Raspberry Pi 4, a microSD card of 2 GB or more, and a TV on HDMI.

1. Download `fos-tv-<version>-rpi4.img.xz` from the [releases page](https://github.com/ferdisahin/fos-tv/releases).
2. Write it to the card, for example with Raspberry Pi Imager (*Use custom*, no customisation). **This erases the card.**
3. Connect the TV and switch on. The first screens pair a Bluetooth remote and ask for the language, Wi-Fi and time zone. A keyboard or USB remote works too.

The image contains no accounts with passwords, networks or keys. SSH and the remote display stay off until you supply your own key, as described in `fos/README.txt` on the boot partition.

Later versions are installed under *Settings > System > Check for updates*. Settings and files are kept. Versions before 0.9.4 need the image. [More about updates](docs/guide.md#updates)

## Pictures

<table>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.7-film.png" alt="Page of the film Sintel with its cast"><br><sub>A film with its director and cast</sub></td>
    <td><img src="docs/screenshots/fos-0.9.7-library.png" alt="The library with posters of films"><br><sub>The library</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.7-subtitles.png" alt="Subtitle and sound language settings over a film"><br><sub>Subtitle and sound language</sub></td>
    <td><img src="docs/screenshots/fos-0.9.7-live.png" alt="A live channel with its bar"><br><sub>Live TV</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.9-store.png" alt="The page of apps with the store"><br><sub>Apps and the store</sub></td>
    <td><img src="docs/screenshots/fos-0.9.17-keyboard.png" alt="The screen keyboard with the Turkish Q layout"><br><sub>The screen keyboard, here Turkish Q</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.7-radio.png" alt="Rows of radio stations"><br><sub>Radio</sub></td>
    <td><img src="docs/screenshots/fos-0.9.9-settings.png" alt="The settings of FOS TV"><br><sub>Settings</sub></td>
  </tr>
</table>

Taken on a Raspberry Pi 4 with versions 0.9.7, 0.9.9 and 0.9.17. The films are open films of the Blender Foundation under [CC BY](https://creativecommons.org/licenses/by/3.0/): *Sintel* (© Blender Foundation, [durian.blender.org](https://durian.blender.org)), *Big Buck Bunny* ([peach.blender.org](https://peach.blender.org)), *Elephants Dream* ([orange.blender.org](https://orange.blender.org)), *Tears of Steel* ([mango.blender.org](https://mango.blender.org)) and *Cosmos Laundromat* ([gooseberry.blender.org](https://gooseberry.blender.org)).

## Documentation

| | |
| --- | --- |
| [Guide](docs/guide.md) | Using FOS TV: keys, films, live TV, apps, profiles, updates |
| [Development](docs/development.md) | Building the shell and the images, running without a TV, publishing a release |
| [Apps](docs/apps.md) | How apps work and how to write one |
| [Boot image](platform/boot-dev/README.md) | The development image in detail |

To try the shell on Raspberry Pi OS Lite or Debian on ARM64, install the [packages](docs/development.md#build-and-run-the-shell), then:

```sh
make
make test
./fos-shell
```

## Known limits

- Services with copy protection, such as Netflix or Disney+, do not play in the browser, and protected DVDs and Blu-ray discs are refused.
- The picture leaves the Pi at 1080 lines; a 4K film is scaled down.
- Not yet tried with real devices: a DVD or Blu-ray drive, 5.1 sound systems, and phones with FOS Cast. These were tested with disc images, a simulated output and a simulated phone.
- HDR colours, Bluetooth speakers and more remotes still need checking by eye and hand. The keys of a TV's own remote (HDMI-CEC) did not arrive from the one TV tried.

Next come these checks, then more apps, and better storage, recovery and separation of apps.

## Licence

FOS TV is under the [MIT licence](LICENSE): anyone may use, change and share it, also in their own products, as long as the copyright notice with the name *Ferdi Sahin* and the licence text stay with it. A link to this repository is welcome.

This covers the code of this repository. The fonts (OFL), the films in the pictures, the logos of other services, the data that FOS shows and the open-source programs in the image keep their own licences and owners; `COMPONENTS.txt` of each release lists the programs. The apps have repositories of their own, and FOS Cast and Player are under the GPL.
