# Using FOS TV

How the parts of FOS TV work, and what they send over the internet. Menu names are those of the English interface.

- [First start](#first-start)
- [Keys](#keys)
- [Home screen and search](#home-screen-and-search)
- [Films and series](#films-and-series)
- [Playback](#playback)
- [Discs](#discs)
- [Live TV](#live-tv)
- [Apps](#apps)
- [Music and photos](#music-and-photos)
- [Profiles and the child lock](#profiles-and-the-child-lock)
- [Remotes, phone and Bluetooth](#remotes-phone-and-bluetooth)
- [Picture and sound](#picture-and-sound)
- [System](#system)
- [Updates](#updates)

## First start

- A first setup on the screen: a Bluetooth remote, language, internet, time zone and a last page, all with a remote. It can be opened again from the settings.
- Wi-Fi setup on the screen: nearby networks, passwords typed on an on-screen keyboard (with a row of Turkish and other letters for names and searches), saved networks and region.
- From version 0.9.6 the data partition grows to the size of the card on the first start.

## Keys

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
| Power | Control panel: turn off, sleep timer, network, Bluetooth, theme and profiles |
| M | Mute/unmute |
| Up/down or Page Up/Page Down on a live channel | Next/previous channel |
| Left/right on a live channel | 10 seconds back/on |
| Volume keys | Volume |
| Digits on a live channel | Channel number |
| Enter on a live channel | Programme information, pause and record |
| Right on a channel in the list | Favourite and programme guide |

## Home screen and search

- A home screen with only the apps: the first row sits on a glass shelf, the others follow below, and the page bar only appears when the focus goes up to it. Films are in the library.
- An app opens out of its tile: the tile grows over the screen and fades into the app. Back stops it. Without animations the app opens at once.
- A screen keyboard that follows the language: Turkish Q and F, English, German, French and Spanish, chosen under Settings > General > Keyboard Layout. Hold OK on a letter with a dot for its other forms.
- One search for everything: films and series, live TV channels, apps, settings and photo albums, typed with the remote, a keyboard or a phone.
- The weather beside the clock and on the screen saver, from [Open-Meteo](https://open-meteo.com) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)). The town is estimated from the address of the internet connection with [GeoJS](https://www.geojs.io), or chosen under *Settings > General > Weather*. The place is rounded to about a kilometre before it is sent. Switched off, neither service is asked.

## Films and series

- A film archive built from local, USB and network videos, with posters, summaries, search, and series sorted into seasons and episodes.
- A page for each film with its director, cast and similar titles from your library.
- Films of one series, such as a trilogy, share one poster with their number. OK opens them in the order of their years. This needs the TMDB app from 1.1.0, or a `<set>` in your own `.nfo` file. A series with only one film in your library stays a normal film.
- A strip above the posters for series, films and the genres that your library has.
- The whole summary of an episode when the focus is on it.
- Film summaries in the language of the interface, where Wikipedia has them, and otherwise in English or Turkish.
- USB drives shown with their own names, a message when they come and go, and a safe way to remove them.

Put local videos or music in `~/fos-media`, or set `FOS_MEDIA_DIR` to use a different directory.

FOS reads the title, year, season and episode from file names such as `Sintel (2010).mkv` or `Series Name S01E02.mkv`. It then looks up a poster and a summary, first in Turkish and then in English. Films come from Wikipedia and series from TVmaze, and neither needs an account or a key. **This sends the titles found in your file names to those sites.** Switch it off under *Settings > General > Get Film Details Online*. A wrong match can be corrected on the film's page with *Correct Title*.

The result is kept in a hidden `.nfo` file and picture beside the video, so it is looked up only once. If the folder cannot be written, as with USB drives and network folders, which are mounted read-only, the result stays in the cache of the device. Your own `.nfo` files and `-poster.jpg` pictures are never changed and always win.

Subtitles inside the video (SRT, ASS) and files beside it (`Film.tr.srt`) are supported, including older Turkish encodings. So are the picture subtitles of Blu-ray discs (PGS) and, from version 0.9.17, of DVDs (VobSub).

Shared folders are added under *Settings > Storage > Add Network Folder*, with the address of the computer, the folder and, if needed, a user name and password. The password is stored on the data partition, readable by the system only. SMB 2 or later is required.

## Playback

- Playback that resumes where it stopped. The library shows the last unfinished film at the top.
- A button that skips the opening of an episode. While nothing plays, FOS listens to the first ten minutes of the episodes you are about to watch and finds the music that they share, all on the device. It also uses chapters named "Intro" or "Opening". An opening that changes with every episode is not found.
- Subtitles from the file or beside it, also the picture subtitles of discs, a choice of sound language, subtitle size and timing, and automatic start of the next episode.
- A film pauses while the TV drops the connection, for example when it changes its input, and continues after it.
- A local file browser and video playback with pause and seek controls.

### Video formats

Measured on a Raspberry Pi 4 with its picture on a TV:

| Video | Decoded by | Result |
| --- | --- | --- |
| H.264 up to 1080p, 8 bit | Hardware | Smooth |
| HEVC up to 4K, 8 and 10 bit, HDR10 | Hardware | Smooth |
| H.264 1080p, 10 bit | Processor | Smooth, high load |
| H.264 4K | Processor | Plays at 24 pictures a second with almost no reserve |

The picture leaves the Pi at 1080 lines, so a 4K film is scaled down. Turn on *Settings > Display > Match TV to Film Rate* to run the TV at the frame rate of the film. The screen goes dark for a moment when a film starts and ends.

## Discs

- DVDs, Blu-ray discs, audio CDs and disc images with the Player app. When a disc is inserted, FOS asks whether to play or copy it. Copies are MKV files without compressing anything again, FLAC files or an image of the whole disc, on the device, a USB drive or a network folder. Protected discs, which most films from a shop are, are recognised and refused: FOS does not remove any protection. Tested with discs made for the purpose as image files, not yet with a real drive.

## Live TV

- Live TV from M3U lists, with groups, search, favourites, logos, a programme guide and automatic reconnection. A channel can be paused, wound back and recorded.

FOS starts with *World Channels*: about 1,800 free channels from 132 countries, with those of your own country first. The country follows the time zone and can be changed under *Live TV > Channel Lists*, where the whole list can also be removed. Add your own M3U lists there, by address or from a USB drive, and use only lists that you have the right to watch.

The world list is made by `tools/channels.py` from the collection of [iptv-org](https://github.com/iptv-org/iptv) (Unlicense). It keeps a channel only when the address belongs to the broadcaster or to a known delivery service, leaves out pay channels, blocked entries and adult content, and tests that a picture really arrives. FOS hosts no channels; some broadcasters without a reliable public address are missing.

A programme guide in XMLTV format (plain or gzip) is loaded when the list names one, or from an address that you enter. Lists are refreshed every 12 hours, the guide every 6. Addresses are stored on the data partition, readable by the system only, because they often contain a password. Error messages never show them.

Enter on a channel shows *Pause* and *Record*. While a channel is paused, FOS copies it to the card and goes on from the same place; a few seconds may repeat. What came before the pause can only be reached when the station keeps it, as TRT 1 does. A recording lasts until the programme ends, for a chosen time or until you stop it (8 hours at most), and goes on while you watch something else. One channel at a time; you find the results under *Live TV > Recordings*. FOS always leaves 1 GB of the card free. Encrypted channels cannot be recorded.

The picture is limited to 1080 lines on HDMI and 720 on the remote display, and gets smaller when a stream keeps stopping. Subtitles of live channels are not shown yet. HLS streams with separate sound in fragmented MP4 files can take long to start or not open at all, which is a limit of the GStreamer HLS reader in use. The newer reader opens them, but it can crash and leaks memory when channels are changed quickly.

## Apps

- Apps from a store. They are separate programs that run without rights, and can be switched off, updated or removed. There are eight in the store: Browser, FOS Cast, Player, Game Center, Radio, TMDB, OpenSubtitles and Trakt. Player and the Game Center need FOS TV 0.9.17 or later.

*Apps* on the home screen opens the store. Nothing is built in: each app is a small program with a repository and releases of its own, and is only on the device after you install it. Installed apps appear as tiles on the home screen. Hold OK on a tile, or press Menu, to move, open or remove it. [apps.md](apps.md) explains how they work and how to write one.

- **Browser** opens web pages with the arrow keys and OK. A film on a page fills the screen when it starts, and the remote pauses and seeks it. Hold OK for the menu with the address, a pointer, favourites and text size. Pop-up windows stay closed. It uses WPE WebKit in a system of its own, apart from the files of the device. Services with copy protection, such as Netflix or Disney+, do not play in it.
- **Radio** plays internet stations from the free directory at [radio-browser.info](https://www.radio-browser.info), by country, genre or name. The menu key adds a favourite.
- **[FOS Cast](https://github.com/ferdisahin/fos-app-cast)** shows the screen of an iPhone, iPad or Mac (AirPlay, received by [UxPlay](https://github.com/FDH2/UxPlay)) and of Android and Windows devices (Miracast). The TV can be found at all times, which can be switched off under *Settings > General*. It has been tested with made-up clips and a simulated phone, not yet with real devices.
- **TMDB** gives posters, wide pictures, summaries, ratings, casts and episode names, and is asked before Wikipedia and TVmaze. It needs your own free API key from your themoviedb.org account (*Settings > API*), which is stored on the device only. Details are renewed after five months, because TMDB does not allow keeping them longer than six. This product uses the TMDB API but is not endorsed or certified by TMDB.
- **OpenSubtitles** finds subtitles for a film or episode with *Find Subtitles* on its page, or from the subtitle panel while it plays. A few downloads a day work without an account, and more after signing in with your own OpenSubtitles.com account. Searching sends the title, year and a checksum of the video file. Subtitles provided by [OpenSubtitles.com](https://opensubtitles.com). The service requires one key per application, which whoever builds the app puts into `private/key`. Without one, the app says that it is not active.
- **Trakt** records films and episodes of the library in your Trakt account once they have played to the end. Connect the account with a code on your phone; each profile has its own. Without a connection the list waits on the device. Live TV, the browser and casting are not recorded. FOS TV uses Trakt but is not endorsed or certified by Trakt.

## Music and photos

- Internet radio and music that keep playing while you move through the menus.
- Music as an app of its own over the full screen, with albums, artists, playlists, liked songs, repeat and shuffle. Each profile has its own lists.
- Names, covers, lyrics and photos of artists for music that lacks them. A copied audio CD is recognised by the lengths of its songs. *Find Album* searches with your own words and lets you choose from a list; nothing is saved before that. For this FOS asks [MusicBrainz](https://musicbrainz.org), the [Cover Art Archive](https://coverartarchive.org), [LRCLIB](https://lrclib.net), [Wikidata](https://www.wikidata.org) and [Wikimedia Commons](https://commons.wikimedia.org). It can be switched off in the settings of the Music app.
- Photos from USB drives and network folders as albums and as a slideshow. JPEG, PNG and the HEIC of iPhones are supported, WebP is not yet.
- A screen saver that moves slowly through your photos, or shows a clock, a sleep timer, time zones, a device name and a settings reset.

## Profiles and the child lock

- Up to six profiles, each with its own history, favourites and home screen. A child profile only shows the films, channels and apps that an adult allowed, and leaving it needs a PIN.

Profiles are added under *Settings > Profiles*. With more than one, FOS TV asks who is watching when it starts, and the round sign in the bar at the top or the panel of the power key switches later. What was watched before belongs to the first profile. Films, network folders, apps and their keys, and the data of the browser are shared by all.

A child profile starts empty. In your own profile, hold OK on a film or series in the library (or press Menu), or use the button on its page; in live TV press right on a channel. Photos, music and each app are allowed in the settings. An app is not filtered inside, so allowing the browser opens the whole internet. All child profiles share one list. There are no settings, files or store in a child profile, and phones can still show their screen with FOS Cast.

The PIN has four digits and is stored as a salted hash. It is asked for when going from a child to an adult, at the start and after the screen saver. If it is forgotten, put an empty file named `fos-pin-reset.txt` on a USB drive, plug it in and choose an adult profile. The lock keeps children out, not somebody who can take out the card.

## Remotes, phone and Bluetooth

- Bluetooth remotes, such as those of Google TV and Android TV: the first start asks for the two pairing keys and connects the remote by itself. Later ones are added under *Settings > Bluetooth > Add a Remote*. Tried with the remote of a realme TV stick.
- Bluetooth setup for speakers, headphones, keyboards and remotes, with a choice of audio output.
- A phone as remote control and keyboard: scan the code under *Settings > General > Phone Remote*, or the one beside the keyboard on the screen. It opens a page that the TV serves on the home network; there is no app and no account. Keys and text are encrypted with a key that is only in the code. The page itself comes without a certificate, so this protects against listening on the home network, not against somebody who can change its traffic.
- Support for USB remotes, including their media, channel, information and power keys.
- Support for the TV's own remote over HDMI-CEC. The one real TV tried so far answers FOS but does not pass on its keys. *Settings > Display* shows whether the TV answers.

## Picture and sound

- 4K, 10-bit and HDR10 films in HEVC, decoded by the Pi's video hardware and shown without copying the pictures. HDR reaches a TV that supports it, and is converted for others.
- Output at 1080 lines and 60 Hz on a TV, with pictures shown at the moment they are due. Optionally the TV switches to the frame rate of the film.
- A choice of display mode, and a free edge for TVs that cut off the picture.
- Dolby Digital, Dolby Digital Plus, DTS and TrueHD sound, mixed to stereo. For a sound system on the TV, *Settings > Sound > 5.1 Sound for Films* sends every film as Dolby Digital 5.1 instead. It is offered when the TV says that it takes this. The signal has been checked with a simulated output, not yet with a real sound system.
- Sounds for keys in the menus, which can be switched off.

## System

- A control panel on the power key, also over a film: turn off (Power, then OK), restart, sleep timer, network, Bluetooth, theme, screen saver, search, settings and the profiles.
- A complete settings section: network, Bluetooth, sound, display, general, storage, system and power.
- A dark and a light look, or both by the time of day. Films and their pages stay dark.
- Automatic, light, and standard performance modes with persistent settings.
- A logo instead of text while the system starts. On the Pi here the home screen appears about 6 seconds after Linux starts, with the films of the last time, and Wi-Fi is ready after about 7.
- An *About* page in the settings with the source code, the open-source software inside, and whose data is shown.
- Real system, memory, temperature, network, and storage information.
- Persistent volume, automatic network time synchronization, USB drives mounted read-only, except while a disc is copied to one, and authenticated remote runtime updates.

## Updates

- A message when a new version is out, and updates from the settings, with a checked download and an automatic return to the last version when the new one does not run.

From version 0.9.4 on, *Settings > System > Check for updates* looks for a newer [release](https://github.com/ferdisahin/fos-tv/releases) and installs it. FOS looks at the list of releases once a day and tells you when there is a new one. It is only downloaded and installed when you say so, and *Tell Me About New Versions* switches the daily look off. The download comes from GitHub over HTTPS and must match the SHA-256 that GitHub lists for it. From version 0.9.8 on, a device also wants the signature of the project beside the package (Ed25519), so that a stolen GitHub account is not enough to send out an update. Apps from the store are checked by their SHA-256 only. If the new version ends three times in a row soon after it starts, the last one returns by itself. *Return to the last version* does the same by hand. Settings and files are kept. Older versions need the image.
