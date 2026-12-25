<h1 align="center">DexCorral</h1>

![DexCorral: group your desktop icons into transparent, tabbed Corrals. A desktop with several Corrals holding system icons, programs, work files, a project folder and games.](docs/assets/banner.png)

[![Build and Release](https://github.com/guHe330/DexCorral/actions/workflows/build-release.yml/badge.svg)](https://github.com/guHe330/DexCorral/actions/workflows/build-release.yml)
[![License: GPL-3.0](https://img.shields.io/badge/License-GPL--3.0-blue.svg)](LICENSE)
[![Latest release](https://img.shields.io/github/v/release/guHe330/DexCorral?include_prereleases)](https://github.com/guHe330/DexCorral/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%2011-0078d4.svg)](#requirements)

## About

A lightweight native Windows desktop organizer. DexCorral groups desktop icons into customizable areas called Corrals, with tabs, real per-pixel transparency, virtual folders, and multi-monitor support.

It runs as a small DLL inside Explorer instead of faking a desktop window, so Corrals are drawn as part of the shell and stay transparent over animated wallpapers such as [Lively](https://github.com/rocksdanister/lively).

> **Private by design.** No ads, telemetry, or user tracking. Network access is limited to an optional update check, disabled by default. Details in the [Privacy notes](docs/PRIVACY.md).

## Features

### Quick-hide the whole desktop

Double-click an empty spot on the desktop and every icon and Corral fades out at once. Double-click again and everything comes back exactly as it was.

- Individual Corrals can be exempted with **Exclude from Quick-Hide**, so the ones you always want in view stay put.
- The tray menu's **Quick-Hide Everything** toggles the same state.
- It is temporary: restarting DexCorral always restores your normal desktop.

### Tabs

- Multiple tabs per Corral, each with its own icons and view settings.
- Virtual folders backed by real directories, including network shares and mapped drives.

### Opacity on hover

<img src="docs/assets/screenshots/opacity-on-hover.gif" alt="Corral fading in on hover" width="500">

- Per-pixel alpha over any wallpaper, animated ones included.
- Background, header, border, and icon opacity are adjustable separately.
- Hover reveal and roll-up keep the desktop clear until you need it.

### Plays nicely with animated desktops

<img src="docs/assets/screenshots/dexcorral-and-lively.gif" alt="Corrals over an animated Lively wallpaper" width="500">

Because the Corrals are drawn by Explorer itself rather than by a window floating above the desktop, an animated wallpaper keeps running behind them and shows through the transparency, frame for frame. [Lively Wallpaper](https://github.com/rocksdanister/lively) is what I use, and DexCorral needs no special setup to work with it.

Wallpaper above: **Matrix Rain Customizeable**, courtesy of Lively.

### Dialogs and menus, light or dark

<img src="docs/assets/screenshots/settings.png" alt="Settings window in light mode" width="270"> <img src="docs/assets/screenshots/appearance-icons-dark.png" alt="Appearance dialog in dark mode" width="255"> <img src="docs/assets/screenshots/menu-corral-dark.png" alt="Corral tab menu in dark mode" width="172">

- Dialogs and menus follow the light or dark mode of Windows, or the one you choose.
- Six ready-made looks, and a tab can follow the accent colour of Windows.
- A look can be saved as a preset, loaded for one Corral or all, exported and imported.

### More features

- Organize desktop icons into movable, resizable Corrals.
- Per-Corral position lock against accidental moves, and **Undo Last Move** for the ones that happen anyway.
- Small, medium, large, and details views.
- Catch-all Corral for new desktop items, and tabs that receive new files by extension (`pdf; docx`). A virtual tab can show only some extensions, for example just the PDFs in `Downloads`.
- Multi-monitor and resolution-aware layouts.
- Pause from the tray menu: all Corrals step aside and the plain desktop is back, without restarting Explorer.
- One settings window for language, update check, the Quick-Hide hotkey and debug logs.
- Native C++ / Win32, ~1.4 MB executable + DLL, no runtime dependencies.

## Requirements

- Windows 11 (build 22000 or newer)
- Windows 10 is unsupported
- Not alongside Stardock Fences: both take over the desktop icon view, so Setup declines to install while Fences is installed. See the [User Manual](docs/USER_MANUAL.md#stardock-fences).

## Installation

Download the latest version from [Releases](https://github.com/guHe330/DexCorral/releases).

### Installer

The installer registers the Explorer shell extension, configures startup, and starts DexCorral in the running Explorer. A first install needs no Explorer restart; an upgrade restarts Explorer once to unload the old version.

Its first page asks how to install:

- **All users**: `C:\Program Files\DexCorral`, registered in `HKLM`, needs Administrator rights. Every account on the PC gets DexCorral.
- **Just me**: `%LOCALAPPDATA%\Programs\DexCorral`, registered in `HKCU`, no Administrator rights and no UAC prompt. Only the installing account gets DexCorral.

The two modes register the same shell extension and cannot be installed side by side; Setup detects the other one and offers to resolve it before writing anything. See [Install for all users, or just me](docs/USER_MANUAL.md#install-for-all-users-or-just-me).

The binaries are currently unsigned, so Windows SmartScreen warns and reports the publisher as unknown. Every release publishes SHA-256 checksums and a GitHub build provenance attestation, so you can verify a download before running it.

### Portable

Extract the zip to any folder and register it once from a command prompt, either just for you or, as Administrator, for every account. The commands are in the [User Manual](docs/USER_MANUAL.md#portable-package).

The portable package is unsigned too, and the same checksums and attestation on the release page cover it.

Full installation and uninstall instructions are in the [User Manual](docs/USER_MANUAL.md#installation).

## Documentation

- [User Manual](docs/USER_MANUAL.md)
- [Changelog](docs/CHANGELOG.md)
- [Privacy](docs/PRIVACY.md)
- [Build Guide](docs/BUILD_GUIDE.md)
- [Technical Notes](docs/TECHNICAL_NOTES.md)
- [Windows APIs and Hooks](docs/WIN32_API_AND_HOOKS.md)
- [Contributing](docs/CONTRIBUTING.md)

## Issues

Bug reports are appreciated.

- [Open bugs](https://github.com/guHe330/DexCorral/issues?q=is%3Aissue+label%3Abug)
- [Feature requests](https://github.com/guHe330/DexCorral/issues?q=is%3Aissue+label%3Aenhancement)

## Project Scope

DexCorral is built primarily for my own desktop and workflow. Feature requests and pull requests are welcome, but changes that do not fit that direction may be declined.

Please open an issue before implementing larger changes.

Forks are welcome; that's what the GPL is for.

## License

DexCorral is licensed under the [GPLv3](LICENSE). It includes [nlohmann/json](https://github.com/nlohmann/json) under the MIT license; third-party components are listed in the [Build Guide](docs/BUILD_GUIDE.md#dependencies).
