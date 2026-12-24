# Freedom Linux

![the eagle](art/logo.png)

Debian 13 with KDE Plasma, our own installer, and an eagle. `apt` is the package manager, and everything comes straight from
Debian's repos, so Debian does the security updates.

**[Download it from Releases](https://github.com/clrealy/FreedomLinux/releases/latest)**

| ISO | Debian repos | Comes with |
|---|---|---|
| **Free** | `main` | Only free software. Most WiFi cards won't work without firmware |
| **Non-Free** | `main contrib non-free non-free-firmware` | Firmware for WiFi, graphics and sound, plus Flathub |

Flash an ISO with Etcher, `dd` or Ventoy, boot it (Secure Boot can stay on), and the installer opens by itself. It takes the whole drive.

## The `liberty` command

    liberty info      what you're running
    liberty boot      your last boot times
    liberty clean     clear out leftovers and old logs
    liberty update    update everything: system, flatpaks, GURT, firmware
    liberty salute    try it

## Build it

    sudo apt install mmdebstrap squashfs-tools xorriso mtools dosfstools debian-archive-keyring
    sudo ./build.sh both        # or free / nonfree. Needs about 15 GB, the ISOs land in out/

Or let GitHub do it: push a tag like `v1.1`, or go to **Actions**, **Build ISOs**, **Run workflow**. Both ISOs end up under Releases.

## What's where

- `packages.txt`, `packages-nonfree.txt`: what gets installed
- `installer/freedom-installer`: the window. `installer/freedom-install`: the part that does the work
- `overlay/`: files copied onto the system. `art/`: the eagle, and `eagle.py` that draws him out of ASCII

Freedom isn't made by or connected to the Debian project.
