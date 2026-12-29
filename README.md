# Spotify Switch

Unofficial Spotify client for the Nintendo Switch. It plays the music **on the
console itself**: it is a port of [3DSpotify](https://github.com/davidabejon/3DSpotify)
to the Switch. It can also [control another device](#remote-control).

[Español](README_es.md)

> [!WARNING]
> **Read this before using it**
>
> - This is an independent project, not affiliated with or endorsed by Spotify AB.
>   It does not use Spotify's official Web API to play: it speaks the protocol of
>   Spotify's own clients, downloads the encrypted audio and decrypts it. That is
>   very likely against Spotify's terms of use, and **your account could be
>   limited or closed**. Use it at your own risk.
> - It needs a **Premium** account.
> - Some Premium accounts, apparently the newer ones, are refused the audio key:
>   sign-in and search work, but every song fails with
>   `Audio key refused (0x0001)`
>   ([librespot#1649](https://github.com/librespot-org/librespot/issues/1649)).

> [!NOTE]
> **State of the port:** it builds and reaches the sign-in screen in an emulator.
> It has not been tried on a real console yet, and neither has playback.

## Requirements

- A Nintendo Switch able to run homebrew (for example with Atmosphère) and Wi-Fi.
- A Spotify Premium account.

## Installation

Copy `spotify-switch.nro` to `/switch/spotify-switch/` on the SD card and open it
from the Homebrew Menu. Settings and downloads are kept in that folder.

Releases up to 0.1.x are the old remote-control app, not this client.

## Signing in

On first launch the console shows a code and a QR code. Open
`spotify.com/pair` on a phone or computer, sign in, enter the code and accept,
or scan the QR. The credential is saved on the SD card.

## What it does

- **Home:** Liked Songs, your downloads and your recent playlists.
- **Search:** songs, artists, albums and playlists.
- **Playing:** controls, seeking, shuffle, repeat, up next, queue and lyrics.
- **Downloads and offline mode.** Without a connection the app plays your downloads, and it
  reconnects by itself when the connection is back. Downloads stay encrypted and only play on the
  console and account that made them.
- English and Spanish.

## Controls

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
| **+** | Exit |

The bar at the bottom shows what each button does on the current screen. In
handheld mode everything can also be used by touch.

## Remote control

On the Playing tab, the line saying where the music plays, above the title (or a
click of the right stick), lists your Spotify Connect devices. Pick one and the Switch controls it: play, pause,
skip, seek, shuffle, repeat, volume (when the device allows it), its queue, and
playing songs and lists from any tab. If the Switch was playing, the same song
goes on there; pick **This Switch** to bring it back. The Switch is only a
controller: it does not show up as a device in other Spotify apps.

This uses an undocumented Spotify API, which can change or stop working at any
time. Tracks cannot be removed from another device's queue, and the sleep timer
is off while controlling one.

## Lyrics

Lyrics come from [LRCLIB](https://lrclib.net), a third party that is not Spotify.
With the setting on (the default), the app sends it the title, artist, album and
length of each track you play. Turn it off in **Settings → Playback → Lyrics**.

## Building

Install [devkitPro](https://devkitpro.org/) with `switch-dev`, plus the
`switch-sdl2` and `switch-sdl2_ttf` packages, and Python 3. **libnx must be 4.10.0 or
newer**: builds against an older one crash on current firmware and Atmosphère.

```sh
python tools/fetch_deps.py   # mbedTLS 3.6.7, stb_vorbis, qrcodegen
make
```

This writes `spotify-switch.nro` at the root of the repository.

## Layout

```
source/           app core: main loop, session, player, queue, audio
source/platform/  Spotify protocol, network, storage
source/ui/        screens and widgets
source/compat/    the parts of libctru and citro2d the code needs, over libnx and SDL2
source/lang/      English and Spanish strings
docs/STYLES.md    visual style guide (Spanish)
```

## License and credits

- Apache License 2.0, see [LICENSE](LICENSE). Author: David Abejón.
- Based on [3DSpotify](https://github.com/davidabejon/3DSpotify). See [NOTICE](NOTICE).
