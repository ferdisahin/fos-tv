# FOS TV

I started FOS because I wanted a TV system that could run on inexpensive hardware and still feel responsive. I wanted to spend as little time as possible waiting for the device to turn on, move through menus, or start playing a video.

FOS TV is an experimental Linux TV operating system, starting with the Raspberry Pi 4. The shell is written in C with SDL2, and GStreamer handles media playback.

![FOS TV home screen with the film Sintel](docs/screenshots/fos-0.9.7-home.png)

## Where things stand

The project is at version **0.9.16**, an early development milestone. The independent BusyBox-based system now boots on a Raspberry Pi 4 from microSD, with a native launcher and local media playback. The interface is available in Turkish, English, German and Chinese.

Here is what I have running on the Pi so far.

- A home screen that belongs to the picture: a film fills the screen, the apps sit on one glass shelf, and the page bar only appears when the focus goes up to it. Rows of posters follow below.
- Apps from a store. They are separate programs that run without rights, and can be switched off, updated or removed. There are seven so far: Browser, FOS Cast, Player, Radio, TMDB, OpenSubtitles and Trakt.
- DVDs, Blu-ray discs, audio CDs and disc images with the [Player](https://github.com/ferdisahin/fos-app-player) app. When a disc is inserted, FOS asks whether to play or copy it. Copies are MKV files without compressing anything again, FLAC files or an image of the whole disc, on the device, a USB drive or a network folder. Protected discs, which most films from a shop are, are recognised and refused: FOS does not remove any protection. Tested with discs made for the purpose as image files, not yet with a real drive.
- A web browser for the remote control, as an app: films from web pages fill the screen with one key, and pop-up windows stay closed.
- Internet radio and music that keep playing while you move through the menus.
- A page for each film with its director, cast and similar titles from your library.
- A first setup on the screen: a Bluetooth remote, language, internet, time zone and a last page, all with a remote. It can be opened again from the settings.
- Rows of posters for new and unfinished films. The background changes to a picture of the film or series under the focus.
- A message when a new version is out, and updates from the settings, with a checked download and an automatic return to the last version when the new one does not run.
- A choice of display mode, and a free edge for TVs that cut off the picture.
- USB drives shown with their own names, a message when they come and go, and a safe way to remove them.
- Film summaries in the language of the interface, where Wikipedia has them, and otherwise in English or Turkish.
- Several films take turns on the home screen. Going up from the shelf shows the summary, with buttons to watch the film or read more.
- A film archive built from local, USB and network videos, with posters, summaries, search, and series sorted into seasons and episodes.
- 4K, 10-bit and HDR10 films in HEVC, decoded by the Pi's video hardware and shown without copying the pictures. HDR reaches a TV that supports it, and is converted for others.
- Dolby Digital, Dolby Digital Plus, DTS and TrueHD sound, mixed to stereo. For a sound system on the TV, *Settings > Sound > 5.1 Sound for Films* sends every film as Dolby Digital 5.1 instead. It is offered when the TV says that it takes this. The signal has been checked with a simulated output, not yet with a real sound system.
- A button that skips the opening of an episode. While nothing plays, FOS listens to the first ten minutes of the episodes you are about to watch and finds the music that they share, all on the device. It also uses chapters named "Intro" or "Opening". An opening that changes with every episode is not found.
- Subtitles from the file or beside it, also the picture subtitles of Blu-ray discs, a choice of sound language, subtitle size and timing, and automatic start of the next episode.
- Shared folders of a computer or NAS (SMB), with a user name and password when needed.
- Playback that resumes where it stopped, with a "continue watching" row on the home screen.
- Live TV from M3U lists, with groups, search, favourites, logos, a programme guide and automatic reconnection. A channel can be paused, wound back and recorded.
- A complete settings section: network, Bluetooth, sound, display, general, storage, system and power.
- Wi-Fi setup on the screen: nearby networks, passwords typed on an on-screen keyboard (with a row of Turkish and other letters for names and searches), saved networks and region.
- Bluetooth setup for speakers, headphones, keyboards and remotes, with a choice of audio output.
- Bluetooth remotes, such as those of Google TV and Android TV: the first start asks for the two pairing keys and connects the remote by itself. Later ones are added under *Settings > Bluetooth > Add a Remote*. Tried with the remote of a realme TV stick.
- Up to six profiles, each with its own history, favourites and home screen. A child profile only shows the films, channels and apps that an adult allowed, and leaving it needs a PIN.
- A dark and a light look, or both by the time of day. Films and their pages stay dark.
- One search for everything: films and series, live TV channels, apps, settings and photo albums, typed with the remote, a keyboard or a phone.
- Photos from USB drives and network folders as albums and as a slideshow. JPEG, PNG and the HEIC of iPhones are supported, WebP is not yet.
- The weather beside the clock and on the screen saver, from [Open-Meteo](https://open-meteo.com) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)). The town is estimated from the address of the internet connection with [GeoJS](https://www.geojs.io), or chosen under *Settings > General > Weather*. The place is rounded to about a kilometre before it is sent. Switched off, neither service is asked.
- A screen saver that moves slowly through your photos, or shows a clock, a sleep timer, time zones, a device name and a settings reset.
- Automatic, light, and standard performance modes with persistent settings.
- An *About* page in the settings with the source code, the open-source software inside, and whose data is shown.
- Real system, memory, temperature, network, and storage information.
- A local file browser and video playback with pause and seek controls.
- A native remote display that sends frames directly from FOS over VNC through an SSH tunnel. With a TV connected it shows a copy of the TV.
- Physical HDMI output, USB keyboard navigation and safe power controls.
- A phone as remote control and keyboard: scan the code under *Settings > General > Phone Remote*, or the one beside the keyboard on the screen. It opens a page that the TV serves on the home network; there is no app and no account. Keys and text are encrypted with a key that is only in the code. The page itself comes without a certificate, so this protects against listening on the home network, not against somebody who can change its traffic.
- Support for USB remotes, including their media, channel, information and power keys.
- Support for the TV's own remote over HDMI-CEC. The one real TV tried so far answers FOS but does not pass on its keys. *Settings > Display* shows whether the TV answers.
- Output at 1080 lines and 60 Hz on a TV, with pictures shown at the moment they are due. Optionally the TV switches to the frame rate of the film.
- A film pauses while the TV drops the connection, for example when it changes its input, and continues after it.
- Sounds for keys in the menus, which can be switched off.
- A logo instead of text while the system starts. On the Pi here the home screen appears about 6 seconds after Linux starts, with the films of the last time, and Wi-Fi is ready after about 7.
- Persistent volume, automatic network time synchronization, USB drives mounted read-only, except while a disc is copied to one, and authenticated remote runtime updates.

The headless display uses a shared framebuffer. The renderer and the remote display server are separate processes, which means I can restart the shell after changing the code without closing the Mac's live connection.

<table>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.7-film.png" alt="Page of the film Sintel with its cast"><br><sub>A film with its director and cast</sub></td>
    <td><img src="docs/screenshots/fos-0.9.9-store.png" alt="The page of apps with the store"><br><sub>Apps and the store</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.9-light-home.png" alt="Home screen with the light look and no films yet"><br><sub>The light look, before any film is added</sub></td>
    <td><img src="docs/screenshots/fos-0.9.9-light-store.png" alt="Apps and the store with the light look"><br><sub>Apps with the light look</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.7-browser.png" alt="Start page of the browser with favourites"><br><sub>Start page of the browser</sub></td>
    <td><img src="docs/screenshots/fos-0.9.7-page.png" alt="A web page with a frame around the chosen film"><br><sub>Moving through a page with the arrow keys</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.7-radio.png" alt="Rows of radio stations"><br><sub>Radio</sub></td>
    <td><img src="docs/screenshots/fos-0.9.7-subtitles.png" alt="Subtitle and sound language settings over a film"><br><sub>Subtitle and sound language</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.7-library.png" alt="The library with posters of films"><br><sub>The library</sub></td>
    <td><img src="docs/screenshots/fos-0.9.7-wifi.png" alt="Wi-Fi settings on FOS TV"><br><sub>Wi-Fi settings, shown with made-up networks</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.7-live.png" alt="A live channel with its bar"><br><sub>Live TV</sub></td>
    <td><img src="docs/screenshots/fos-0.9.7-radio-playing.png" alt="A radio station with the song it plays"><br><sub>A station with the song it plays</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.7-keyboard.png" alt="On-screen keyboard for a Wi-Fi password"><br><sub>On-screen keyboard</sub></td>
    <td><img src="docs/screenshots/fos-0.9.7-bluetooth.png" alt="Bluetooth settings on FOS TV"><br><sub>Bluetooth settings, shown with made-up devices</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/fos-0.9.6-remote.png" alt="Pairing a remote at the first start"><br><sub>First start: pairing the remote</sub></td>
    <td><img src="docs/screenshots/fos-0.9.2-setup.png" alt="Choosing a network during the first setup"><br><sub>First setup, with made-up networks</sub></td>
  </tr>
</table>

![The settings of FOS TV](docs/screenshots/fos-0.9.9-settings.png)

![The film Sintel playing in FOS TV](docs/screenshots/fos-0.9.7-playback.png)

![Newly added films below the apps](docs/screenshots/fos-0.9.7-films.png)

The pictures come from FOS TV on a Raspberry Pi 4. Those with films, radio and live TV are from version 0.9.7, with its older icons, and the page of apps is from 0.9.9. There are none of the search, the photos, the profiles and FOS Cast yet. Only the pages for Wi-Fi, Bluetooth and the first setup were taken in its ARM64 build container with made-up networks and devices, so that no real ones are published.

The films are open films of the Blender Foundation under [CC BY](https://creativecommons.org/licenses/by/3.0/): *Sintel* (© Blender Foundation, [durian.blender.org](https://durian.blender.org)), *Big Buck Bunny* ([peach.blender.org](https://peach.blender.org)), *Elephants Dream* ([orange.blender.org](https://orange.blender.org)), *Tears of Steel* ([mango.blender.org](https://mango.blender.org)) and *Cosmos Laundromat* ([gooseberry.blender.org](https://gooseberry.blender.org)).

## Fast on modest hardware

The shell draws when something changes. It uses cached text and shape textures and disables transitions automatically on lower-memory devices. The headless display also animates, at around 60 frames per second on a Raspberry Pi 4. The automatic profile reacts when frame times get too high.

In a headless Raspberry Pi 4 development session, the shell logged an 18 ms first frame and settled at around 18 MiB of RSS (version 0.4; version 0.5 uses around 27 MiB with an empty library). The separate remote display server used around 13 MiB. These are measurements of the application processes. After the boot fixes, a headless FOS session reached its first usable frame around 2.6 seconds after Linux started on the Pi. The complete power-on time and full-resolution HDMI playback still need measurement.

## How it fits together

```text
Linux
  |
  +-- BusyBox init
      |
      +-- FOS shell (C / SDL2)
      |   +-- DRM/KMS display
      |   +-- GStreamer media playback
      |   +-- Shared framebuffer (headless mode)
      |
      +-- FOS remote server
      |   +-- VNC on loopback, accessed through SSH
      |
      +-- Network and SSH services (development image)
      +-- Wi-Fi (wpa_supplicant) and Bluetooth (BlueZ, BlueALSA)
```

The repository contains two image-building approaches.

- **Development boot image:** Uses the Raspberry Pi's Linux kernel and firmware with a custom BusyBox root filesystem, FOS, media libraries, and key-only SSH. The 0.4 device has passed physical boot, HDMI, keyboard, SSH, VNC, H.264 and HEVC decoder tests. The device received several runtime fixes remotely; rebuild the generic image before distribution.
- **Buildroot:** The source-built system going forward. A 385 MiB baseline image has been generated and its boot and root filesystems checked. The media-enabled configuration is also included.

## Build and run the shell

On Raspberry Pi OS Lite or Debian on ARM64:

```sh
sudo apt-get update
sudo apt-get install build-essential pkg-config \
  libsdl2-dev libsdl2-ttf-dev fonts-dejavu-core \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good \
  gstreamer1.0-plugins-bad gstreamer1.0-libav gstreamer1.0-alsa \
  glib-networking ca-certificates zlib1g-dev libvncserver-dev libdbus-1-dev libasound2-dev

make
make test
make fos-remote-server
```

Use `make -B WITH_MEDIA=0` to build the shell without GStreamer.

With a supported Linux display available, run `./fos-shell`. The development build also supports a headless display, so an HDMI cable is optional.

### Headless development

Create a private VNC password file using a compatible password utility. For example, install the optional `x11vnc` package and run `x11vnc -storepasswd` to create one interactively. The native FOS display does not require an X11 server or the x11vnc process at runtime.

On the Pi:

```sh
FOS_VNC_PASSWORD_FILE="$HOME/.vnc/passwd" \
  ./platform/rpi4/native-preview.sh
```

On a Mac with key-based SSH access to the Pi:

```sh
./tools/connect-mac.sh your-user@your-pi-address
```

The script opens macOS Screen Sharing through an SSH tunnel. The native VNC server listens on the Pi's loopback interface, and accepts keyboard input over the tunnel. An explicitly provisioned administrator key allows the device to receive runtime updates using `tools/update-pi.sh`. Wi-Fi is set up on the screen, or over the same authenticated connection using `tools/configure-wifi.py`.

| Input | Action |
| --- | --- |
| Arrow keys | Navigate |
| Enter | Select or play/pause |
| Escape | Back |
| Home | Home screen |
| Left/right during playback | Seek by 10 seconds |
| Up/down during playback | Subtitles, sound language and volume |
| Hold OK, or Menu, on a home tile | Move, open or remove it |
| Menu or Info during playback | Subtitles, sound language and volume |
| Fast forward/rewind | Seek by 30 seconds |
| Next | Next episode |
| Power | Turn off, after a question |
| M | Mute/unmute |
| Up/down or Page Up/Page Down on a live channel | Next/previous channel |
| Left/right on a live channel | 10 seconds back/on |
| Volume keys | Volume |
| Digits on a live channel | Channel number |
| Enter on a live channel | Programme information, pause and record |
| Right on a channel in the list | Favourite and programme guide |

Put local videos or music in `~/fos-media`, or set `FOS_MEDIA_DIR` to use a different directory.

### Film archive

FOS reads the title, year, season and episode from file names such as `Sintel (2010).mkv` or `Series Name S01E02.mkv`. It then looks up a poster and a summary, first in Turkish and then in English. Films come from Wikipedia and series from TVmaze, and neither needs an account or a key. **This sends the titles found in your file names to those sites.** Switch it off under *Ayarlar > Genel > Film Bilgilerini İnternetten Al*. A wrong match can be corrected on the film's page with *Adı Düzelt*.

The result is kept in a hidden `.nfo` file and picture beside the video, so it is looked up only once. If the folder cannot be written, as with USB drives and network folders, which are mounted read-only, the result stays in the cache of the device. Your own `.nfo` files and `-poster.jpg` pictures are never changed and always win.

Subtitles inside the video (SRT, ASS) and files beside it (`Film.tr.srt`) are supported, including older Turkish encodings. So are the picture subtitles of Blu-ray discs (PGS). Those of DVDs (VobSub) are not shown.

Shared folders are added under *Settings > Storage > Add Network Folder*, with the address of the computer, the folder and, if needed, a user name and password. The password is stored on the data partition, readable by the system only. SMB 2 or later is required.

### Profiles and the child lock

Profiles are added under *Settings > Profiles*. With more than one, FOS TV asks who is watching when it starts, and the round sign in the bar at the top switches later. What was watched before belongs to the first profile. Films, network folders, apps and their keys, and the data of the browser are shared by all.

A child profile starts empty. In your own profile, hold OK on a film or series in the library (or press Menu), or use the button on its page; in live TV press right on a channel. Photos, music and each app are allowed in the settings. An app is not filtered inside, so allowing the browser opens the whole internet. All child profiles share one list. There are no settings, files or store in a child profile, and phones can still show their screen with FOS Cast.

The PIN has four digits and is stored as a salted hash. It is asked for when going from a child to an adult, at the start and after the screen saver. If it is forgotten, put an empty file named `fos-pin-reset.txt` on a USB drive, plug it in and choose an adult profile. The lock keeps children out, not somebody who can take out the card.

### Apps

*Uygulamalar* on the home screen opens the store. Nothing is built in: each app is a small program with a repository and releases of its own, and is only on the device after you install it. Installed apps appear as tiles on the home screen. Hold OK on a tile, or press Menu, to move, open or remove it. [docs/apps.md](docs/apps.md) explains how they work and how to write one.

- **Browser** opens web pages with the arrow keys and OK. A film on a page fills the screen when it starts, and the remote pauses and seeks it. Hold OK for the menu with the address, a pointer, favourites and text size. It uses WPE WebKit in a system of its own, apart from the files of the device. Services with copy protection, such as Netflix or Disney+, do not play in it.
- **Radio** plays internet stations from the free directory at [radio-browser.info](https://www.radio-browser.info), by country, genre or name. The menu key adds a favourite.
- **[FOS Cast](https://github.com/ferdisahin/fos-app-cast)** shows the screen of an iPhone, iPad or Mac (AirPlay, received by [UxPlay](https://github.com/FDH2/UxPlay)) and of Android and Windows devices (Miracast). The TV can be found at all times, which can be switched off under *Settings > General*. It has been tested with made-up clips and a simulated phone, not yet with real devices.
- **TMDB** gives posters, wide pictures, summaries, ratings, casts and episode names, and is asked before Wikipedia and TVmaze. It needs your own free API key from your themoviedb.org account (*Settings > API*), which is stored on the device only. Details are renewed after five months, because TMDB does not allow keeping them longer than six. This product uses the TMDB API but is not endorsed or certified by TMDB.
- **OpenSubtitles** finds subtitles for a film or episode with *Altyazı Bul* on its page, or from the subtitle panel while it plays. A few downloads a day work without an account, and more after signing in with your own OpenSubtitles.com account. Searching sends the title, year and a checksum of the video file. Subtitles provided by [OpenSubtitles.com](https://opensubtitles.com). The service requires one key per application, which whoever builds the app puts into `private/key`. Without one, the app says that it is not active.
- **Trakt** records films and episodes of the library in your Trakt account once they have played to the end. Connect the account with a code on your phone; each profile has its own. Without a connection the list waits on the device. Live TV, the browser and casting are not recorded. FOS TV uses Trakt but is not endorsed or certified by Trakt.

### Video formats

Measured on a Raspberry Pi 4 with its picture on a TV:

| Video | Decoded by | Result |
| --- | --- | --- |
| H.264 up to 1080p, 8 bit | Hardware | Smooth |
| HEVC up to 4K, 8 and 10 bit, HDR10 | Hardware | Smooth |
| H.264 1080p, 10 bit | Processor | Smooth, high load |
| H.264 4K | Processor | Plays at 24 pictures a second with almost no reserve |

The picture leaves the Pi at 1080 lines, so a 4K film is scaled down. Turn on *Settings > Display > Match TV to Film Rate* to run the TV at the frame rate of the film. The screen goes dark for a moment when a film starts and ends.

### Live TV

FOS starts with *Dünya Kanalları*: about 1,800 free channels from 132 countries, with those of your own country first. The country follows the time zone and can be changed under *Canlı TV > Kanal Listeleri*, where the whole list can also be removed. Add your own M3U lists there, by address or from a USB drive, and use only lists that you have the right to watch.

The world list is made by `tools/channels.py` from the collection of [iptv-org](https://github.com/iptv-org/iptv) (Unlicense). It keeps a channel only when the address belongs to the broadcaster or to a known delivery service, leaves out pay channels, blocked entries and adult content, and tests that a picture really arrives. FOS hosts no channels; some broadcasters without a reliable public address are missing.

A programme guide in XMLTV format (plain or gzip) is loaded when the list names one, or from an address that you enter. Lists are refreshed every 12 hours, the guide every 6. Addresses are stored on the data partition, readable by the system only, because they often contain a password. Error messages never show them.

Enter on a channel shows *Durdur* and *Kaydet*. While a channel is paused, FOS copies it to the card and goes on from the same place; a few seconds may repeat. What came before the pause can only be reached when the station keeps it, as TRT 1 does. A recording lasts until the programme ends, for a chosen time or until you stop it (8 hours at most), and goes on while you watch something else. One channel at a time; you find the results under *Canlı TV > Kayıtlar*. FOS always leaves 1 GB of the card free. Encrypted channels cannot be recorded.

The picture is limited to 1080 lines on HDMI and 720 on the remote display, and gets smaller when a stream keeps stopping. Subtitles of live channels are not shown yet. HLS streams with separate sound in fragmented MP4 files can take long to start or not open at all, which is a limit of the GStreamer HLS reader in use. The newer reader opens them, but it can crash and leaks memory when channels are changed quickly.

### Artwork

The texts are in `shell/languages.h`, with the Turkish text as the key. `tools/check-languages.py` finds texts without a translation, and the self-test checks that every translation takes the same values.

The wallpaper and the fonts are embedded in the shell, so an update or rollback always includes them. The wallpaper is rendered by `tools/make-wallpaper.py` from procedural noise, and `tools/make-assets.py` packs it with a subset of [Inter](https://rsms.me/inter/) (SIL Open Font License, see `shell/assets/Inter-LICENSE.txt`). Chinese characters come from [Noto Sans SC](https://github.com/notofonts/noto-cjk) Medium (SIL Open Font License, see `shell/assets/Noto-LICENSE.txt`), embedded unchanged.

## Install the image

A ready image for the Raspberry Pi 4 is on the [releases page](https://github.com/ferdisahin/fos-tv/releases). Write `fos-tv-<version>-rpi4.img.xz` to a microSD card of 2 GB or more, for example with Raspberry Pi Imager (*Use custom*, no customisation). **This erases the card.** Connect the TV and switch on. From version 0.9.6 the first screen pairs a Bluetooth remote; a keyboard or USB remote works too. From version 0.9.6 the data partition grows to the size of the card on the first start. The first setup asks for the language, Wi-Fi and time zone (from version 0.9.2; older images set up Wi-Fi under *Ayarlar > Ağ*).

The image contains no accounts with passwords, networks or keys. SSH and the remote display stay off until you supply your own key, as described in `fos/README.txt` on the boot partition.

## Update

From version 0.9.4 on, *Ayarlar > Sistem > Güncellemeleri Denetle* looks for a newer [release](https://github.com/ferdisahin/fos-tv/releases) and installs it. FOS looks at the list of releases once a day and tells you when there is a new one. It is only downloaded and installed when you say so, and *Yeni Sürümü Haber Ver* switches the daily look off. The download comes from GitHub over HTTPS and must match the SHA-256 that GitHub lists for it. From version 0.9.8 on, a device also wants the signature of the project beside the package (Ed25519), so that a stolen GitHub account is not enough to send out an update. Apps from the store are checked by their SHA-256 only. If the new version ends three times in a row soon after it starts, the last one returns by itself. *Önceki Sürüme Dön* does the same by hand. Settings and files are kept. Older versions need the image.

For a release `v<version>`, attach the package that `tools/make-update.sh` makes from a staging directory. It must contain every runtime file that changed since 0.9.4. From 0.9.6 on these are `usr/bin/fos-shell`, `usr/bin/fos-storage`, `usr/lib/fos/streaming/fos-grow`, `usr/lib/fos/streaming/fos-splash`, `usr/bin/fos-session`, `usr/bin/fos-network`, `usr/lib/fos/bluetooth/bluetoothd.conf`, `etc/init.d/rcS`, `usr/bin/fos-remote-server` and `usr/lib/fos/streaming/gstreamer/libgsticydemux.so`, and from 0.9.16 on also `usr/bin/fos-usb-media` and `usr/lib/fos/streaming/gstreamer/libgstdeinterlace.so`. Sign it with `tools/sign-update.sh` and attach the `.sig` file too. Keep the private key out of the repository.

## Build an image

The experimental boot image procedure is documented in [platform/boot-dev](platform/boot-dev/README.md). It requires your own developer public key and a private VNC password file. Generic releases will not contain these credentials.

For the source-built image, use the [Buildroot](https://buildroot.org/) 2026.02.3 source tree on an x86-64 Linux build host.

```sh
./platform/buildroot/build.sh /path/to/buildroot-2026.02.3 /path/to/output
```

The resulting image is `/path/to/output/images/sdcard.img`. A separate media-enabled defconfig is available as the third argument to the build script. It includes the Player app, whose source is expected in `fos-app-player` beside this folder. The package `fos-dvdread` builds libdvdread without libdvdcss, because the libdvdread of Buildroot always brings it along.

## Next on the list

- Check HDR colours and live TV by eye on a physical TV.
- Measure complete cold-boot time from power-on and validate physical HDMI audio and CEC key reception.
- Try Bluetooth speakers and more remotes. One real remote works; the pairing page of the first start has only been tested against a simulated service.
- Try the Player app with a real DVD and Blu-ray drive.
- Verify USB drives by hand on the Pi. Mounting and removal have only been tested with a disk image.
- Then add more apps, a music library and control from a phone.
- Refine storage, recovery and application isolation.

## Licence

FOS TV is under the [MIT licence](LICENSE): anyone may use, change and share it, also in their own products, as long as the copyright notice with the name *Ferdi Sahin* and the licence text stay with it. A link to this repository is welcome.

This covers the code of this repository. The fonts (OFL), the films in the pictures, the logos of other services, the data that FOS shows and the open-source programs in the image keep their own licences and owners; `COMPONENTS.txt` of each release lists the programs. The apps have repositories of their own, and FOS Cast and Player are under the GPL.

FOS is still in development. The focus right now is getting the fundamentals right on the Pi before expanding to more hardware.
