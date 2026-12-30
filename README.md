<h1 align="center">
  <img src="assets/banner.png" alt="Spotify Switch" width="424">
</h1>

<p align="center">
  Unofficial Spotify client for the Nintendo Switch
</p>

<p align="center">
  <a href="https://github.com/davidabejon/spotify-switch-remote/releases/latest"><img src="https://img.shields.io/github/v/release/davidabejon/spotify-switch-remote?label=Release&color=1DB954" alt="Release"></a>
  <a href="https://github.com/davidabejon/spotify-switch-remote/releases"><img src="https://img.shields.io/github/downloads/davidabejon/spotify-switch-remote/total?label=GitHub%20downloads&color=007EC6" alt="GitHub downloads"></a>
  <a href="https://hb-app.store/switch/SpotifySwitchRemote"><img src="https://img.shields.io/badge/dynamic/regex?url=https%3A%2F%2Fswitch.cdn.fortheusers.org%2Frepo.json&search=%22SpotifySwitchRemote%22%5B%5E%7B%7D%5D%2A%3F%22app_dls%22%3A%20%3F%28%5B0-9%5D%2B%29&replace=%241&color=E60012&label=HB%20App%20Store%20downloads" alt="Homebrew App Store"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/davidabejon/spotify-switch-remote?label=License&color=8A8A8A" alt="License"></a>
</p>

<p align="center">
  <a href="https://github.com/davidabejon/spotify-switch-remote/releases/latest"><b>Download</b></a> ·
  <a href="#installation"><b>Install</b></a> ·
  <a href="README_es.md"><b>Español</b></a>
</p>

<p align="center">
  <img src="assets/playing.png" alt="Now playing" width="420">
  <img src="assets/search.png" alt="Search results" width="420">
</p>

> [!WARNING]
> **Spotify account compatibility**
>
> Some Premium accounts, apparently the newer ones, are refused the audio key:
> sign-in and search work, but every song fails with
> `Audio key refused (0x0001)`, even though the account plays normally in the
> official apps.
>
> This is a Spotify-side restriction that affects every librespot-based client
> ([librespot#1649](https://github.com/librespot-org/librespot/issues/1649)),
> not a problem with the app or your console. It only affects playback on the
> console: [remote control](#remote-control) works with every Premium account,
> including these.

## Overview

Spotify Switch plays music **on the console itself**: it pairs the account
on-console, searches for songs, artists, albums and playlists, and plays audio
locally with album artwork. It can also [control another device](#remote-control)
through Spotify Connect.

It is a port of [3DSpotify](https://github.com/davidabejon/3DSpotify) to the
Nintendo Switch.

## Requirements

- Spotify **Premium** account.
- A Nintendo Switch able to run homebrew (for example with Atmosphère) and Wi-Fi.
- To build from source: devkitPro with `switch-dev`, `switch-sdl2` and
  `switch-sdl2_ttf`, libnx 4.10.0 or newer, and Python 3.

## Installation

### Homebrew App Store

The app is listed as
[Spotify Switch Remote](https://hb-app.store/switch/SpotifySwitchRemote).

> [!IMPORTANT]
> The store still serves version 0.1.3, the old remote-control app, not this
> client. Until it is updated, install it manually.

### Manually

1. Download `spotify-switch.nro` from the
   [latest release](https://github.com/davidabejon/spotify-switch-remote/releases/latest).
2. Copy it to `SD:/switch/spotify-switch/`.
3. Open it from the Homebrew Menu.

Settings and downloads are kept in that folder.

## Using the app

### Signing in

On first launch, the console shows a code and a QR code. Open `spotify.com/pair`
on a phone or computer, sign in, enter the code and accept, or scan the QR code.
The credential is saved to the SD card, so later launches connect on their own.

### Tabs

| Tab | What it holds |
|---|---|
| **Home** | Liked Songs, your downloads and your recent playlists. |
| **Search** | Songs, artists, albums and playlists, plus your recent searches. |
| **Playing** | The current track, its controls, up next, queue and lyrics. |
| **Settings** | General, Playback, Downloads, Account and Updates options. |

Use **L/R** (or **ZL/ZR**), or tap a tab, to switch.

### Controls

| Button | Action |
|---|---|
| **A** | Open, play, pause |
| **B** | Back |
| **X** | Song detail; lyrics on the Playing tab |
| **Y** | Search, queue or shuffle, as the button bar says |
| **L / R**, **ZL / ZR** | Change tab |
| **D-pad / left stick** | Move; on the Playing tab, change track |
| **D-pad up / down** | Volume of the other device, while controlling one |
| **Right stick click** | Devices, on the Playing tab |
| **−** | Change language |
| **+** | Exit (press twice) |

The bar at the bottom shows what each button does on the current screen. In
handheld mode everything can also be used by touch.

### Remote control

On the **Playing** tab, the line saying where the music plays, above the title
(or a click of the right stick), lists your Spotify Connect devices. Pick one and
the Switch controls it: play, pause, skip, seek, shuffle, repeat, volume (when
the device allows it), its queue, and playing songs and lists from any tab. If
the Switch was playing, the same song goes on there; pick **This Switch** to
bring it back.

The Switch is only a controller: it does not show up as a device in other Spotify
apps. Tracks cannot be removed from another device's queue, and the sleep timer
is off while controlling one.

> [!NOTE]
> Remote control uses an undocumented Spotify API, which can change or stop
> working at any time.

### Lyrics

Press **X** on the **Playing** tab to show the lyrics. They are on by default;
**Settings → Playback → Lyrics** turns them off.

> [!IMPORTANT]
> Lyrics come from [LRCLIB](https://lrclib.net), a third party that is not
> Spotify. With the setting on, the app sends it the title, artist, album and
> length of each track you play. With it off, the app never contacts
> lrclib.net.

### Downloads and offline mode

Songs, albums and playlists (Liked Songs too) can be saved to the SD card. They
download in the background.

- Downloaded playlists can be synced by hand or on start.
- **Settings → Downloads → Download manager** lists every download by state, with
  the space used and free on the SD card.
- Downloads stay encrypted and only play on the console and account that made
  them.

Without a connection the app plays your downloads, and it reconnects by itself
when the connection is back.

### Settings

| Category | Options |
|---|---|
| **General** | Language (English or Spanish), tab on start, whether the console may sleep while music plays, clear recent searches. |
| **Playback** | Stereo or mono, streaming quality (96/160/320 kbps), lyrics, sleep timer. |
| **Downloads** | Download manager, sync playlists on start, download quality. |
| **Account** | Reconnect, pair another account. |
| **Updates** | Check for updates, release notes, check on start. |

The update check only sends GitHub the app's name and version, and installs
nothing: download the new `.nro` and replace the old one.

## Building

Install [devkitPro](https://devkitpro.org/) with `switch-dev`, plus the
`switch-sdl2` and `switch-sdl2_ttf` packages, and Python 3. From the repository
root:

```sh
python tools/fetch_deps.py   # mbedTLS 3.6.7, stb_vorbis, qrcodegen
make
```

This writes `spotify-switch.nro` at the root of the repository.

> [!IMPORTANT]
> **libnx must be 4.10.0 or newer**: builds against an older one crash on current
> firmware and Atmosphère.

### Layout

```
source/           app core: main loop, session, player, queue, audio
source/platform/  Spotify protocol, network, storage
source/ui/        screens and widgets
source/compat/    the parts of libctru and citro2d the code needs, over libnx and SDL2
source/lang/      English and Spanish strings
tests/            tests for the app's logic
tools/            dependency download and development scripts
docs/STYLES.md    visual style guide (Spanish)
```

## License and credits

- License: Apache License 2.0, see [LICENSE](LICENSE).
- Author: David Abejón.
- Based on [3DSpotify](https://github.com/davidabejon/3DSpotify). See [NOTICE](NOTICE).
- Unofficial project, not affiliated with or endorsed by Spotify AB. Spotify is a
  trademark of Spotify AB.
