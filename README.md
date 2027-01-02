# MusicFire Matchbox

A native Linux rebuild of MusicMatch Jukebox 6.0 for Wayland and X11. It uses no Wine and contains none of the original program. Skins, dialogs and help pages are taken at build time **from your own copy of the installer.**

**See the section named 'Original files' below on how to obtain the original files required for this project.**


Although some websites and services are no longer available, MFMB aims to recreate the original application as faithfully as possible, with a few additional quality-of-life improvements. See **"What's new compared to the original"** below.

![MusicFire Matchbox with the default skin](screenshots/mmjb.png)

## What works

MFMB uses the original MusicMatch Jukebox installer and preserves the original application's functionality wherever possible, with the exception of features that are no longer necessary or supported.

## What has been removed

Help Menu:

- Purchase Upgrades
- Registration
- Request Technical Support
- Online Satisfaction Survey

Options Menu:

- Add New Features
- Download Skins

Miscellaneous:

- Magnetic window snapping between windows while resizing (not currently supported under Wayland).

## What's new compared to the original

Note: Many of the original services and websites are gone, so I've had to replace them.

- Update the software from within MusicFire Matchbox to the latest version, from the working directory or the install.
- Radio station uses API from radio-browser.info.
- Added a new skin (Aqua) alongside the original. See below!
- Plays and records FLAC, Ogg Vorbis and Opus, besides MP3 and WAV.
- Plays more video file types than the original did.
- Super Tagging: fills in missing track details from MusicBrainz, showing every change before it is saved. (Feature from version 7)
- Album art and the ONLINE pages come from MusicBrainz.
- CD names come from a freedb-compatible server such as gnudb.
- Lyrics, from built-in and custom providers.
- Settings has new Hardware and Encoding pages (sound output, CD drive, recording input, new formats)
- Sound Enhancement with LV2 audio effects
- Album art as your desktop wallpaper
- Send playlists to older iPods
- The Aqua Glass Edition skin, plus support for the HP and Dell skins
- Visualizations up to 4k, 240FPS-Unlimited.
- Much more.

**E-mail needed for MusicBrainz and CD lookup:** enter your e-mail address under **Options ▸ Settings ▸ Encoding ▸ Your e-mail**. MusicBrainz and gnudb ask every program to give a contact address, so these lookups need one.

![MusicFire Matchbox with the Aqua Glass skin](screenshots/mfmb.png)

## Yet to be implemented

- Music Guide pages
- Send to Device for Rio and other non-iPod players

## System requirements

- A potato running Linux
- 64-96MB of RAM for the main application
- A Wayland compositor or an X11 window manager
- ALSA sound
- Optional: a CD/DVD drive for ripping and burning, CUPS for printing, a system tray for QuickPlay

## Packages

Arch Linux:

    sudo pacman -S --needed base-devel wayland wayland-protocols wlr-protocols libxkbcommon freetype2 fontconfig \
        libxcb libxkbcommon-x11 xcb-util-cursor \
        alsa-lib mpg123 libvorbis flac libcdio libcdio-paranoia lame ffmpeg libopusenc opus systemd-libs curl \
        libogg zlib libburn libisofs 7zip unshield icoutils unzip python-pefile

Ubuntu 24.04:

    sudo apt install build-essential pkgconf libwayland-dev wayland-protocols libxkbcommon-dev libfreetype-dev \
        libxcb1-dev libxcb-shm0-dev libxcb-shape0-dev libxcb-present-dev libxcb-render0-dev libxcb-xkb-dev \
        libxkbcommon-x11-dev libxcb-cursor-dev \
        libfontconfig-dev libasound2-dev libmpg123-dev libvorbis-dev libflac-dev libcdio-dev libcdio-cdda-dev \
        libcdio-paranoia-dev libmp3lame-dev libavformat-dev libavcodec-dev libavutil-dev libswresample-dev \
        libopusenc-dev libopus-dev libsystemd-dev libcurl4-openssl-dev libogg-dev zlib1g-dev libburn-dev \
        libisofs-dev 7zip unshield icoutils unzip python3-pefile

Optional: Wine's fonts for the original dialog font (`wine` / `fonts-wine`), `cups`, `xdg-desktop-portal`, `libsecret`, and `libgpod` (`libgpod-dev`) for Send to Device on older iPods. Send to Device has not been tested on real players, so back up your player first.

## Original files

The installer can be found in software archives such as the Internet Archive. Search for `mmatch60`

Put these in `original/`. They are recognised by SHA-256, so the file names don't matter.

| File | | SHA-256 |
|---|---|---|
| `mmatch60.exe` (MusicMatch Jukebox 6.00.4044) | required | `f4f400a76ae429840a44ab209741b6aeb9d6b32c2f3811cdd44af6162e632078` |
| `mmskins.mmz` (6.0 skin pack) | optional | `10227079d711ad161eb2936d397de6eb15a5ae44f14f3a34e3218425c4cc62d5` |
| `HP_Musicmatch_Skin.zip` | optional | `b49bb54726c05bda64ebc15c2b60804fe9514c81eeec9d22033506883367e888` |
| `Dell_Cobalt.mmz` | optional | `a42a786212df02a4dafe0995408cf702f81adc7e2985ac5ab995f4965dd1096d` |
| `Dell_Neon.mmz` | optional | `59739b9b6ff993bd06b83a470cf688855cc83d6e828d609c02d3b29db38cac39` |
| `Dell_Tungsten.mmz` | optional | `843ed551de425d08517a31cccb89e7ee94aa0a38ba88b3f23396495d1669e2d2` |
| `Dell_Neutronium.mmz` | optional | `18bec9e618c75d39a8cafeaef7c88d4acabe65e3f1b7aeb39e933b1dafb26ff9` |
| `Dell_Phaze_1.mmz` | optional | `3615c6a33a01da251cf8f7ee45b48d48d36d891af6a11a86a8fbb77fde18c860` |

## Configure, build and run

    ./configure              # or ./configure --prefix=/usr
    make -j$(nproc)
    ./mfmb                   # run it without installing
    sudo make install        # optional; sudo make uninstall removes it

`./configure` checks the packages and the original files, and ends with a summary of what this build includes. `mfmb` picks Wayland when it is available and X11 otherwise; `--backend=wayland` or `--backend=x11` forces one. Do not run it as root.

## Tested on

- Arch Linux: Labwc on Wayland, Openbox X11 window manager
- Ubuntu 24.04: build and automated tests (Wayland and X11)

## License

GNU General Public License v3.0 or later. See `LICENSE`.
