<p align="center"><img src="assets/rootspace-logo.svg" alt="Rootspace" width="96" height="96"></p>

<h1 align="center">Rootspace</h1>

Rootless **Arch Linux ARM** desktops (Xfce 4, KDE Plasma, Sway, Hyprland) on arm64 Android, inside an
ordinary app. No root, flashing or CPU emulation. It also runs unmodified Apple systems, whose
firmware the app downloads from Apple; no Apple software is included.

A fork of [tiann/iDroid](https://github.com/tiann/iDroid). See [TRADEMARKS.md](TRADEMARKS.md).

## Get started

Install the APK, then choose **Arch Linux ARM** on the welcome screen or in **Settings → Device**.
The first boot downloads the rootfs (about 790 MB) and installs the desktop with `pacman`.

## Documentation

- [Linux runtime](linux/README.md)
- [Building](docs/building.md)
- [Architecture](docs/architecture.md)
- [Known issues](KNOWN-ISSUES.md)
- [Contributing](CONTRIBUTING.md) and [agent guide](AGENTS.md)
